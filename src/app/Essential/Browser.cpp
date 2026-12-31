#include "Browser.h"
#include "BrowserPage.h"
#include "Settings.h"
#include "component/process_manager.h"
#include "component/regis.h"
#include "component/vkeyboard.h"
#include "config/config.h"
#include "system16/Desk.h"

#include <WiFi.h>
#include <esp_http_client.h>
#include <esp_task_wdt.h>
#include <atomic>
#include <ctime>
#include <memory>
#include <new>

extern "C" esp_err_t esp_crt_bundle_attach(void*);
extern void appHeartBeat();

namespace {
using namespace C3Web;
constexpr int VisibleRows = 4;
constexpr size_t BodyLimit = 256 * 1024;
constexpr unsigned RedirectLimit = 5;
constexpr unsigned long RequestTimeout = 18000;
constexpr size_t HistoryLimit = 8;

enum class Key { None, Up, Down, OK, Action };
enum class Phase { Idle, Loading, Ready };
enum class Navigation { Open, Back, Reload };

struct Status {
    const char* title = "";
    char detail[26]{};

    void set(const char* message, const char* extra = "") {
        title = message;
        snprintf(detail, sizeof(detail), "%s", extra);
    }
};

struct LoadJob {
    // The loader owns these values while Loading. It publishes them with Ready.
    std::atomic<Phase> phase{Phase::Idle};
    std::atomic<bool> cancel{false};
    std::string url;
    std::unique_ptr<Page> result;
    Status status;
};

struct Session {
    std::unique_ptr<Page> page;
    std::vector<std::string> history;
    int row = 0;
    int top = 0;
};

// These outlive the app task if it is force-closed during a network request.
LoadJob job;
Session session;

Key pressed() {
    constexpr uint8_t pins[] = {BUTTON_UP, BUTTON_DOWN, BUTTON_OK, BUTTON_ACTION};
    for (int i = 3; i >= 0; --i) {
        if (!digitalRead(pins[i]) || deskPressed(pins[i])) return static_cast<Key>(i + 1);
    }
    return Key::None;
}

struct Keys {
    Key last = Key::None;
    unsigned long next = 0;

    void ignoreHeld() {
        last = pressed();
        next = millis() + 60000;
    }

    Key read() {
        const Key key = pressed();
        const unsigned long now = millis();
        if (key != last) {
            last = key;
            next = now + 320;
            return key;
        }
        if ((key == Key::Up || key == Key::Down) && static_cast<int32_t>(now - next) >= 0) {
            next = now + 100;
            return key;
        }
        return Key::None;
    }
};

bool closing() {
    esp_task_wdt_reset();
    return appShouldClose([] {});
}

void boxText(int x, int y, View text) {
    char line[Columns + 1]{};
    const size_t count = std::min(text.size(), Columns);
    if (count) memcpy(line, text.data(), count);
    display.drawStr(x, y, line);
}

void frame(View title, const char* footer) {
    display.clearBuffer();
    display.setMaxClipWindow();
    display.setFontMode(1);
    display.setFont(u8g2_font_5x7_tr);
    display.setDrawColor(1);
    display.drawBox(0, 0, 128, 11);
    display.setDrawColor(0);
    boxText(2, 8, title);
    display.setDrawColor(1);
    display.drawHLine(0, 55, 128);
    display.drawStr(2, 63, footer);
}

void notice(const char* message, const char* detail, const char* footer) {
    frame("C3 Web", footer);
    boxText(2, 28, message);
    boxText(2, 42, detail);
    display.sendChangedBuffer();
}

Key waitKey(Keys& keys) {
    while (!closing()) {
        const Key key = keys.read();
        if (key != Key::None) return key;
        delay(12);
    }
    return Key::None;
}

void showStatus(Keys& keys, const Status& status) {
    notice(status.title, status.detail, "OK / ACT Back");
    Key key;
    do { key = waitKey(keys); } while (key == Key::Up || key == Key::Down);
}

struct Headers {
    std::string location, type, encoding;
};

esp_err_t receiveHeader(esp_http_client_event_t* event) {
    if (event->event_id != HTTP_EVENT_ON_HEADER) return ESP_OK;
    auto& headers = *static_cast<Headers*>(event->user_data);
    const View value = trim(event->header_value);
    if (!strcasecmp(event->header_key, "Location")) headers.location = value.substr(0, UrlLimit + 1);
    if (!strcasecmp(event->header_key, "Content-Type")) headers.type = lower(value.substr(0, 64));
    if (!strcasecmp(event->header_key, "Content-Encoding")) headers.encoding = lower(value.substr(0, 24));
    return ESP_OK;
}

struct Http {
    esp_http_client_handle_t handle;
    ~Http() { if (handle) esp_http_client_cleanup(handle); }
};

bool syncClock() {
    constexpr std::time_t earliest = 1704067200;
    if (time(nullptr) >= earliest) return true;
    configTime(0, 0, "pool.ntp.org", "time.google.com");
    const unsigned long started = millis();
    while (time(nullptr) < earliest && millis() - started < 8000 && !job.cancel) delay(40);
    return time(nullptr) >= earliest;
}

bool redirect(int code) {
    return code == 301 || code == 302 || code == 303 || code == 307 || code == 308;
}

bool readPage(esp_http_client_handle_t http, int length, const Headers& headers,
              Page& page, unsigned long started) {
    const bool html = headers.type.empty() || starts(headers.type, "text/html") ||
                      starts(headers.type, "application/xhtml+xml");
    if (!html && !starts(headers.type, "text/plain")) {
        job.status.set("Text or HTML only", headers.type.c_str());
        return false;
    }
    if (!headers.encoding.empty() && headers.encoding != "identity") {
        job.status.set("Unsupported encoding", headers.encoding.c_str());
        return false;
    }

    Reader reader(page, html);
    size_t received = 0;
    char buffer[512];
    const bool chunked = esp_http_client_is_chunked_response(http);
    while (!job.cancel && millis() - started < RequestTimeout) {
        const int available = length > 0 ? length - static_cast<int>(received) : sizeof(buffer);
        if (length > 0 && !available) break;
        const int count = esp_http_client_read(http, buffer, std::min<int>(available, sizeof(buffer)));
        if (count <= 0) {
            if (count == 0 && length <= 0 &&
                (!chunked || esp_http_client_is_complete_data_received(http))) break;
            job.status.set("Page interrupted", "Try opening it again");
            return false;
        }
        received += count;
        for (int i = 0; i < count && !reader.full(); ++i) reader.put(buffer[i]);
        if (received >= BodyLimit || reader.full()) {
            page.clipped = true;
            break;
        }
    }
    if (job.cancel) return false;
    if (millis() - started >= RequestTimeout && !page.clipped) {
        job.status.set("Page timed out");
        return false;
    }
    reader.finish();
    if (page.lines.empty()) {
        job.status.set("No readable text", "Try another address");
        return false;
    }
    return true;
}

std::unique_ptr<Page> fetch(std::string url) {
    if (WiFi.status() != WL_CONNECTED) {
        job.status.set("Wi-Fi disconnected", "Choose Join Wi-Fi");
        return {};
    }

    const unsigned long started = millis();
    for (unsigned hop = 0; hop <= RedirectLimit && !job.cancel; ++hop) {
        const bool https = starts(url, "https://");
        if (https && !syncClock()) {
            job.status.set("Clock sync failed", "HTTPS needs the time");
            return {};
        }
        if (job.cancel) return {};
        if (millis() - started >= RequestTimeout) {
            job.status.set("Request timed out");
            return {};
        }

        Headers headers;
        esp_http_client_config_t cfg{};
        cfg.url = url.c_str();
        cfg.user_agent = "C3Web/1.0";
        cfg.timeout_ms = 3500;
        cfg.disable_auto_redirect = true;
        cfg.crt_bundle_attach = https ? esp_crt_bundle_attach : nullptr;
        cfg.event_handler = receiveHeader;
        cfg.user_data = &headers;
        Http http{esp_http_client_init(&cfg)};
        if (!http.handle) {
            job.status.set("Connection setup failed");
            return {};
        }

        esp_http_client_set_header(http.handle, "Accept", "text/html, text/plain, application/xhtml+xml");
        esp_http_client_set_header(http.handle, "Accept-Encoding", "identity");
        esp_http_client_set_header(http.handle, "Connection", "close");
        const esp_err_t error = esp_http_client_open(http.handle, 0);
        if (error != ESP_OK) {
            Serial.printf("[C3Web] %s open failed: %s\n", https ? "HTTPS" : "HTTP", esp_err_to_name(error));
            job.status.set(https ? "HTTPS connect failed" : "HTTP connect failed", esp_err_to_name(error));
            return {};
        }

        const int length = esp_http_client_fetch_headers(http.handle);
        const int code = esp_http_client_get_status_code(http.handle);
        Serial.printf("[C3Web] HTTP %d\n", code);
        if (redirect(code)) {
            auto target = resolve(url, headers.location);
            if (target.empty() || target == url || hop == RedirectLimit) {
                job.status.set("Redirect failed");
                return {};
            }
            if (https && starts(target, "http://")) {
                job.status.set("Redirect to HTTP blocked");
                return {};
            }
            url = std::move(target);
            continue;
        }
        if (code < 200 || code >= 300) {
            if (code <= 0) job.status.set("No HTTP response");
            else {
                char detail[26];
                snprintf(detail, sizeof(detail), "HTTP %d", code);
                job.status.set("Site returned an error", detail);
            }
            return {};
        }
        if (code == 204 || code == 205) {
            job.status.set("No readable text", "Page has no body");
            return {};
        }

        std::unique_ptr<Page> page(new (std::nothrow) Page);
        if (!page) {
            job.status.set("Not enough memory");
            return {};
        }
        page->url = url;
        if (!readPage(http.handle, length, headers, *page, started)) return {};
        return page;
    }
    return {};
}

void loadTask(void*) {
    try {
        job.result = fetch(std::move(job.url));
    } catch (const std::bad_alloc&) {
        job.status.set("Not enough memory");
    }
    if (job.cancel) job.result.reset();
    job.phase = Phase::Ready;
    vTaskDelete(nullptr);
}

bool openPage(Keys& keys, std::string url, Navigation navigation) {
    if (url.empty()) return false;
    if (job.phase == Phase::Loading) {
        Status busy;
        busy.set("Previous request active", "Try again in a moment");
        showStatus(keys, busy);
        return false;
    }
    job.result.reset();
    job.status = {};
    job.url = std::move(url);
    job.cancel = false;
    job.phase = Phase::Loading;
    if (xTaskCreate(loadTask, "C3Web", 8192, nullptr, 1, nullptr) != pdPASS) {
        std::string{}.swap(job.url);
        job.phase = Phase::Idle;
        Status memory;
        memory.set("Not enough memory");
        showStatus(keys, memory);
        return false;
    }
    notice("Loading page...", "HTTP / HTTPS", "ACT Cancel");
    while (job.phase == Phase::Loading) {
        if (closing() || keys.read() == Key::Action) {
            job.cancel = true;
            return false;
        }
        delay(12);
    }
    job.phase = Phase::Idle;
    if (!job.result) {
        if (*job.status.title) showStatus(keys, job.status);
        return false;
    }
    if (navigation == Navigation::Back) session.history.pop_back();
    if (navigation == Navigation::Open && session.page && session.page->url != job.result->url) {
        if (session.history.size() == HistoryLimit) session.history.erase(session.history.begin());
        session.history.push_back(std::move(session.page->url));
    }
    session.page = std::move(job.result);
    session.row = session.top = 0;
    return true;
}

void drawPage() {
    const auto& page = *session.page;
    const bool link = page.lines[session.row].link != 0;
    const bool atEnd = session.row == static_cast<int>(page.lines.size()) - 1;
    View url(page.url);
    url.remove_prefix(url.find("://") + 3);
    frame(url, link ? "OK Link      ACT Menu" :
               atEnd && page.clipped ? "Page limit   ACT Menu" : "UP/DN Move   ACT Menu");
    const int count = page.lines.size();
    for (int index = session.top; index < count && index < session.top + VisibleRows; ++index) {
        const int y = 12 + (index - session.top) * 10;
        const bool selected = index == session.row;
        if (selected) display.drawBox(0, y, 124, 10);
        display.setDrawColor(selected ? 0 : 1);
        display.drawStr(2, y + 8, page.lines[index].text.data());
        display.setDrawColor(1);
    }
    if (count > VisibleRows) {
        constexpr int Track = 41;
        const int height = std::max(3, Track * VisibleRows / count);
        const int y = 12 + session.top * (Track - height) / (count - VisibleRows);
        display.drawVLine(127, y, height);
    }
    display.sendChangedBuffer();
}

void joinWiFi(Keys& keys, VirtualKeyboard& keyboard) {
    Status status;
    if (!Settings::instance->get().wifi) {
        status.set("Wi-Fi is disabled", "Enable it in Settings");
        showStatus(keys, status);
        return;
    }
    notice("Enter Wi-Fi name", "Then hold OK", "");
    delay(500);
    const String ssid = keyboard.runTransient(appHeartBeat);
    if (ssid.isEmpty()) return;
    if (ssid.length() > 32) {
        status.set("Wi-Fi name too long");
        showStatus(keys, status);
        return;
    }

    notice("Enter Wi-Fi password", "Blank for open Wi-Fi", "");
    delay(650);
    String password = keyboard.runSensitive(appHeartBeat);
    keys.ignoreHeld();
    WiFi.enableSTA(true);
    WiFi.config(IPAddress(), IPAddress(), IPAddress());
    WiFi.begin(ssid.c_str(), password.c_str());
    notice("Joining Wi-Fi...", ssid.c_str(), "ACT Cancel");
    const unsigned long started = millis();
    const auto connected = [&] { return WiFi.status() == WL_CONNECTED && WiFi.SSID() == ssid; };
    while (!connected() && millis() - started < 12000) {
        if (closing() || keys.read() == Key::Action) {
            WiFi.disconnect();
            return;
        }
        delay(35);
    }

    if (connected()) {
        saveWiFi(ssid.c_str(), password.c_str());
        status.set("Wi-Fi connected", ssid.c_str());
    } else {
        WiFi.disconnect();
        status.set("Wi-Fi join failed", "Check name and password");
    }
    showStatus(keys, status);
}

enum class Item { Address, Google, Back, Reload, Connect, Exit };
struct Choice { Item item; const char* label; };

void drawMenuPage(const Choice* choices, int count, int selected) {
    frame("C3 Web", session.page ? "OK Select    ACT Page" : "OK Select    ACT Exit");
    const int first = std::max(0, selected - VisibleRows + 1);
    for (int row = first; row < count && row < first + VisibleRows; ++row) {
        const int y = 12 + (row - first) * 10;
        if (row == selected) display.drawBox(0, y, 128, 10);
        display.setDrawColor(row == selected ? 0 : 1);
        display.drawStr(4, y + 8, choices[row].label);
        display.setDrawColor(1);
    }
    display.sendChangedBuffer();
}
}  // namespace

void runBrowser() {
    session = {};
    if (job.phase == Phase::Ready) {
        job.result.reset();
        job.phase = Phase::Idle;
    }

    Keys keys;
    keys.ignoreHeld();
    VirtualKeyboard keyboard(&display, &btnUp, &btnDown, &btnOK);
    bool menu = true;
    int selected = 0;

    while (!closing()) {
        if (menu) {
            Choice choices[6] = {{Item::Address, "Open URL or search"}, {Item::Google, "Search Google"}};
            int count = 2;
            if (!session.history.empty()) choices[count++] = {Item::Back, "Back in history"};
            if (session.page) choices[count++] = {Item::Reload, "Reload page"};
            choices[count++] = {Item::Connect, "Join Wi-Fi"};
            choices[count++] = {Item::Exit, "Exit browser"};
            selected = std::min(selected, count - 1);
            drawMenuPage(choices, count, selected);

            const Key key = waitKey(keys);
            if (key == Key::None) break;
            if (key == Key::Action) {
                if (!session.page) break;
                menu = false;
            } else if (key == Key::Up || key == Key::Down) {
                selected = (selected + (key == Key::Up ? count - 1 : 1)) % count;
            } else if (key == Key::OK) {
                const Item item = choices[selected].item;
                if (item == Item::Exit) break;
                if (item == Item::Connect) joinWiFi(keys, keyboard);
                else if (item == Item::Back) menu = !openPage(keys, session.history.back(), Navigation::Back);
                else if (item == Item::Reload) menu = !openPage(keys, session.page->url, Navigation::Reload);
                else {
                    const String input = keyboard.runTransient(appHeartBeat);
                    keys.ignoreHeld();
                    const auto query = trim(input.c_str());
                    if (query.empty()) continue;
                    auto url = address(query, item == Item::Google);
                    if (url.empty()) {
                        Status invalid;
                        invalid.set("Invalid address", "Use HTTP or HTTPS");
                        showStatus(keys, invalid);
                    } else menu = !openPage(keys, std::move(url), Navigation::Open);
                }
            }
        } else {
            drawPage();
            const Key key = waitKey(keys);
            if (key == Key::None) break;
            if (key == Key::Action) {
                selected = 0;
                menu = true;
            } else if (key == Key::Up || key == Key::Down) {
                session.row = std::clamp(session.row + (key == Key::Up ? -1 : 1), 0,
                                         static_cast<int>(session.page->lines.size()) - 1);
                session.top = std::clamp(session.top, std::max(0, session.row - VisibleRows + 1), session.row);
            } else if (key == Key::OK) {
                const auto& page = *session.page;
                const auto link = page.lines[session.row].link;
                if (link) openPage(keys, resolve(page.base.empty() ? page.url : page.base, page.links[link - 1]),
                                   Navigation::Open);
            }
        }
    }

    session = {};
}
