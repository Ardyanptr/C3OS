#include "PhoneLink.h"
#include "app/Essential/Settings.h"
#include <Preferences.h>
#include "config/config.h"
#include "component/liveness.h"
#include "component/PhoneService.h"

namespace PhoneLinkUI {
namespace {
const char* const labels[] = {
    "Pairing & guide", "Notifications", "Phone & battery", "Now playing",
    "Max notifications", "Toast", "Test toast", "Find phone", "Forget phone"
};
constexpr int rows = sizeof(labels) / sizeof(labels[0]);
bool saveValue(const char* name, uint8_t value) {
    Preferences prefs;
    if (!prefs.begin("phonelink", false)) return false;
    bool ok = prefs.putUChar(name, value) == 1;
    prefs.end();
    return ok;
}

void line(int y, const char* text, bool scroll = false) {
    char part[26]{};
    size_t n = strlen(text);
    unsigned pos = 0;
    if (scroll && n > 25) {
        int t = (millis()/300) % (n-25+10);
        pos = constrain(t-5, 0, int(n)-25);
    }
    strncpy(part, text+pos, 25);
    display.drawStr(1, y, part);
}
}

void Panel::begin() {
    *this = Panel{};
    Preferences prefs;
    if (prefs.begin("phonelink", true)) {
        limit = constrain(prefs.getUChar("limit", 12), 1, 12);
        toast = prefs.getUChar("toast", 1) != 0;
        prefs.end();
    }
    PhoneLink::preferences(limit,toast);
}

void Panel::startPairing() {
    const auto& cfg = Settings::instance->get();
    if (!cfg.bluetooth || cfg.superSaver) return;
    // The setting can still be ON after power saving suspended the host.
    if (!PhoneLink::enabled()) PhoneLink::enable(true);
    if (PhoneLink::openPairing()) pairUntil = millis()+90000;
}

void Panel::end() {
    if (pairUntil) PhoneLink::closePairing();
    pairUntil = 0;
}

void Panel::notify(const char* text) {
    Liveness::Notifications::show(text);
    animateUntil = millis() + 3000;
}

bool Panel::tick(Key key) {
    if (pairUntil && (PhoneLink::paired() || int32_t(millis()-pairUntil)>=0)) end();
    if (PhoneLink::takeToast()) notify("Phone: new message");
    if (key == Key::None && int32_t(millis()-nextFrame)<0) return true;
    const int move = key == Key::Up ? -1 : key == Key::Down ? 1 : 0;
    if (key == Key::Back) {
        if (page == Page::Guide && PhoneLink::comparisonPending())
            PhoneLink::confirmComparison(false);
        if (page == Page::Home) return false;
        end();
        page = page == Page::Detail ? Page::Inbox : Page::Home;
    } else if (page == Page::Home) {
        row = (row + move + rows) % rows;
        if (key == Key::OK) {
            step = 0;
            switch (row) {
                case 0:
                    page = Page::Guide;
                    startPairing();
                    break;
                case 1: page = Page::Inbox; break;
                case 2: page = Page::Phone; break;
                case 3: page = Page::Media; break;
                case 4: draft = limit; page = Page::Limit; break;
                case 5:
                    if (saveValue("toast", !toast)) {
                        toast = !toast;
                        PhoneLink::preferences(limit,toast);
                        notify(toast ? "Phone toast ON" : "Phone toast OFF");
                    } else notify("Save failed");
                    break;
                case 6: notify(toast ? "Phone Link test" : "Enable toast first"); break;
                case 7: notify(PhoneLink::command(5) ? "Find request sent" : "Phone offline"); break;
                case 8:
                    if (PhoneLink::paired()) page = Page::Forget;
                    else notify("No paired phone");
                    break;
            }
        }
    } else if (page == Page::Guide) {
        if (key == Key::OK) {
            if (PhoneLink::comparisonPending()) {
                if (!PhoneLink::confirmComparison(true)) notify("Confirm failed");
            } else if (!pairUntil && (!PhoneLink::paired() || PhoneLink::lastError())) startPairing();
            else { end(); page = Page::Home; }
        }
    } else if (page == Page::Inbox || page == Page::Media) {
        PhoneLink::View v;
        PhoneLink::snapshot(v,0);
        int count = page == Page::Inbox ? v.count : 4;
        if (count) step = (step+move+count)%count;
        if (key == Key::OK && count) {
            if (page == Page::Inbox) page = Page::Detail;
            else if (!(v.supported & (1<<step))) notify("Not available");
            else if (!PhoneLink::command(step+1)) notify("Phone offline");
        }
    } else if (page == Page::Forget && key == Key::OK) {
        PhoneLink::forget();
        page = Page::Home;
        notify("Unpair on phone too");
    } else if (page == Page::Limit) {
        draft = constrain(draft - move, 1, 12);
        if (key == Key::OK) {
            if (draft == limit || saveValue("limit", draft)) {
                limit = draft;
                PhoneLink::preferences(limit,toast);
                page = Page::Home;
                notify("Limit saved");
            } else notify("Save failed");
        }
    }
    if (int32_t(millis()-animateUntil)>=0) animateUntil = 0;
    nextFrame = millis() + (animateUntil ? 30 : 200);
    draw();
    return true;
}

void Panel::draw() {
    PhoneLink::View v;
    PhoneLink::snapshot(v,step);
    display.clearBuffer();
    display.setDrawColor(1);
    display.setFont(u8g2_font_5x7_tr);
    char text[52];
    snprintf(text,sizeof text,"Phone Link   %s", v.connected ? "Connected" :
             !Settings::instance->get().bluetooth ? "BT off" :
             Settings::instance->isSuperSaver() ? "Saver" :
             !PhoneLink::enabled() ? "BLE idle" : PhoneLink::paired() ? "Paired" : "Offline");
    line(8,text);
    display.drawHLine(0, 10, 128);
    const char* footer = "ACT Back";
    switch (page) {
        case Page::Home: {
            footer = "OK Open     ACT Back";
            const int top = row < 4 ? 0 : row-3;
            for (int i = top; i < top+4; ++i) {
                int y = 21 + (i-top)*10;
                display.drawStr(1, y, row == i ? ">" : " ");
                display.drawStr(9, y, labels[i]);
                if (i == 4 || i == 1) {
                    snprintf(text, sizeof text, "%u", i == 4 ? limit : v.count);
                    display.drawStr(108, y, text);
                }
                if (i == 5) display.drawStr(104, y, toast ? "ON" : "OFF");
            }
            break;
        }
        case Page::Guide: {
            int pin = PhoneLink::passkey();
            const auto& cfg = Settings::instance->get();
            const char* problem = PhoneLink::lastError();
            if (cfg.superSaver) {
                line(22,"Super Saver is ON");
                line(35,"Settings > Super Saver");
                line(47,"Set to OFF.");
            } else if (!cfg.bluetooth) {
                line(22,"Bluetooth is OFF");
                line(35,"Settings > Bluetooth");
                line(47,"Set to ON.");
            } else if (problem || !PhoneLink::enabled()) {
                line(22,problem ? problem : "BLE stopped");
                snprintf(text,sizeof text,"Free %uK / block %uK",ESP.getFreeHeap()/1024,
                         ESP.getMaxAllocHeap()/1024);
                line(35,text);
                line(47,"See serial: [PhoneLink]");
                footer = "OK Retry    ACT Back";
            } else if (PhoneLink::paired()) {
                line(22,"Open C3Link on Android.");
                line(35,"Tap Sambungkan.");
                line(47,"Choose C3OS-Link.");
            } else if (PhoneLink::comparisonPending()) {
                line(21,"Compare with Android");
                snprintf(text,sizeof text,"Code: %06d",pin);
                line(34,text);
                line(48,"OK same   ACT reject");
                footer = "Confirm only if codes match";
            } else if (pairUntil) {
                line(22,"Android > Bluetooth");
                line(34,"Pair with C3OS-Link");
                if (pin>=0) snprintf(text,sizeof text,"Confirming %06d",pin);
                else snprintf(text,sizeof text,"Waiting... %lus",(unsigned long)((pairUntil-millis())/1000));
                line(48,text);
            } else line(32,"OK to start pairing");
            break;
        }
        case Page::Limit:
            snprintf(text, sizeof text, "Max shown: %u / 12", draft);
            line(28,text); line(43,"UP +       DOWN -");
            footer = "OK Save   ACT Cancel";
            break;
        case Page::Phone:
            if (v.connected) {
                line(25,v.model,true);
                snprintf(text,sizeof text,"Battery %d%%  %s",v.battery,v.charging?"Charging":"");
                line(40,text);
            } else line(32,"Connect via C3Link");
            break;
        case Page::Inbox:
        case Page::Detail:
            if (!v.count) { line(32,"No notifications"); break; }
            if (page == Page::Inbox) {
                snprintf(text,sizeof text,"%u/%u  %s",step+1,v.count,v.app);
                line(24,text); line(40,v.sender,true);
                footer = "UP/DN  OK Read  ACT Back";
            } else {
                line(21,v.sender[0]?v.sender:v.app,true);
                for (int i=0;i<3 && i*25<int(strlen(v.message));++i)
                    line(31+i*10,v.message+i*25,i==2);
                if (!v.message[0]) line(36,"Preview hidden");
            }
            break;
        case Page::Media: {
            if (!v.player[0]) { line(32,"No media session"); break; }
            line(21,v.player); line(31,v.title,true); line(41,v.artist,true);
            const char* controls[] = {"Previous",v.playing?"Pause":"Play","Next","Stop"};
            snprintf(text,sizeof text,"< %s > %s",controls[step],v.supported&(1<<step)?"":"N/A");
            line(52,text); footer = "UP/DN  OK Send  ACT Back";
            break;
        }
        case Page::Forget:
            line(25,"Remove paired phone?");
            line(40,"Also unpair on Android.");
            footer = "OK Forget    ACT Cancel";
            break;
    }
    line(63,footer);
    if (animateUntil) Liveness::Notifications::draw(display);
    display.sendChangedBuffer();
}
}
