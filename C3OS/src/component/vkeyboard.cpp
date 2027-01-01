#include "vkeyboard.h"
#include "TextInput.h"
#include "config/config.h"
#include "system16/Desk.h"
#include <esp_task_wdt.h>

namespace {
constexpr unsigned MaxInput = 1024;
constexpr uint8_t pins[] = {BUTTON_UP, BUTTON_DOWN, BUTTON_OK, BUTTON_ACTION};
enum Key { Up, Down, OK, Action };
enum Mode { Lower, Upper, Symbol };
constexpr const char* layouts[][4] = {
    {"1234567890", "qwertyuiop", "asdfghjkl;", "zxcvbnm,.?"},
    {"1234567890", "QWERTYUIOP", "ASDFGHJKL;", "ZXCVBNM,.?"},
    {"!@#$%^&*()", "-_=+[]{}\\|", ":;'\"<>,./:", "~`@#!?+-=_"}
};
constexpr const char* modes[] = {"abc", "ABC", "SYM"};
constexpr int suggestionEdges[] = {1, 43, 85, 127};
constexpr int toolEdges[] = {1, 25, 62, 93, 127};

int stepToward(int from, int to) {
    if (from == to) return from;
    int gap = to - from;
    return from + (abs(gap) < 3 ? gap : gap / 3);
}

struct Button {
    bool raw = false, held = false, down = false, up = false, ignored = false;
    uint32_t changed = 0;
    void sample(bool pressed, uint32_t now) {
        down = up = false;
        if (pressed != raw) {
            raw = pressed;
            changed = now;
        }
        if (held == raw || now - changed < 18) return;
        held = raw;
        if (!held && ignored) {
            ignored = false;
            return;
        }
        down = held && !ignored;
        up = !held;
    }
};

struct Editor {
    U8G2& lcd;
    bool secret;
    bool transient;
    char text[MaxInput + 1]{};
    unsigned length = 0;
    TextInput::Suggestions suggestions{};
    Button buttons[4];
    int row = 2, column = 4;
    int x = 49, y = 30, w = 12;
    unsigned historyIndex = 0, tokenStart = 0;
    Mode mode = Lower;
    uint32_t repeatAt = 0, repeatFrom = 0, okAt = 0, blinkAt = 0;
    uint32_t frameAt = 0, predictAt = 0;
    int repeatKey = -1;
    bool repeatVertical = false, actionUsed = false, okShortcut = false;
    bool caret = true, dirty = true, done = false, predictQueued = false;

    void edited(uint32_t now) {
        suggestions = {};
        caret = dirty = true;
        blinkAt = now + 480;
        predictQueued = !secret && !transient;
        predictAt = now + 110;
    }

    void predict(uint32_t now) {
        if (secret) return;
        if (predictQueued) {
            if (int32_t(now - predictAt) < 0) return;
            predictQueued = false;
            const char* data = text;
            unsigned end = length, start = end;
            auto wordByte = [](char c) { return C3Keys::wordByte(char(tolower(uint8_t(c)))); };
            while (start && wordByte(data[start - 1])) --start;
            tokenStart = start;
            unsigned prevEnd = start;
            while (prevEnd && !wordByte(data[prevEnd - 1])) --prevEnd;
            unsigned prevStart = prevEnd;
            while (prevStart && wordByte(data[prevStart - 1])) --prevStart;
            char prefix[C3Keys::Width]{}, previous[C3Keys::Width]{};
            if (end - start < sizeof prefix) {
                for (unsigned i = start; i < end; ++i) prefix[i-start] = char(tolower(uint8_t(data[i])));
                if (prevEnd - prevStart < sizeof previous)
                    for (unsigned i = prevStart; i < prevEnd; ++i)
                        previous[i-prevStart] = char(tolower(uint8_t(data[i])));
                TextInput::predict(prefix, previous);
                waiting = true;
            } else waiting = false;
        }
        if (waiting && TextInput::result(suggestions)) {
            waiting = false;
            dirty = true;
        }
    }
    bool waiting = false;

    int tool() const { return column < 2 ? 0 : column < 5 ? 1 : column < 7 ? 2 : 3; }
    int suggestion() const { return column < 3 ? 0 : column < 7 ? 1 : 2; }

    void move(int direction, bool vertical) {
        if (vertical) {
            int first = secret || transient ? 1 : 0;
            row += direction;
            if (row < first) row = 5;
            if (row > 5) row = first;
        } else if (row == 0) {
            constexpr int positions[] = {1, 4, 8};
            column = positions[(suggestion() + direction + 3) % 3];
        } else if (row == 5) {
            constexpr int positions[] = {0, 3, 5, 8};
            column = positions[(tool() + direction + 4) % 4];
        } else column = (column + direction + 10) % 10;
        dirty = true;
    }

    void append(char c, uint32_t now) {
        if (length >= MaxInput) return;
        text[length++] = c;
        text[length] = 0;
        historyIndex = 0;
        edited(now);
    }

    void erase(uint32_t now) {
        if (!length) return;
        text[--length] = 0;
        historyIndex = 0;
        edited(now);
    }

    void choose(uint32_t now) {
        if (row == 0) {
            const char* word = suggestions.words[suggestion()];
            unsigned size = strlen(word);
            if (!size || tokenStart + size >= MaxInput) return;
            const bool capital = tokenStart < length && isupper(uint8_t(text[tokenStart]));
            memcpy(text + tokenStart, word, size);
            if (capital) text[tokenStart] = char(toupper(uint8_t(*word)));
            length = tokenStart + size;
            append(' ', now);
            row = 2;
        } else if (row < 5) {
            append(layouts[mode][row - 1][column], now);
        } else {
            switch (tool()) {
                case 0: erase(now); break;
                case 1: append(' ', now); break;
                case 2: mode = Mode((mode + 1) % 3); dirty = true; break;
                case 3:
                    if (secret || transient) done = true;
                    else if (*TextInput::history(0)) {
                        if (!*TextInput::history(historyIndex)) historyIndex = 0;
                        const char* recalled = TextInput::history(historyIndex++);
                        length = strlen(recalled);
                        memcpy(text, recalled, length + 1);
                        edited(now);
                    }
                    break;
            }
        }
    }

    void keys(uint32_t now) {
        for (unsigned i = 0; i < 4; ++i)
            buttons[i].sample(!digitalRead(pins[i]) || (!secret && deskPressed(pins[i])), now);
        auto& action = buttons[Action];
        if (action.down) { actionUsed = false; dirty = true; }
        if (action.up) {
            if (!actionUsed) erase(now);
            dirty = true;
        }
        for (int key : {Up, Down}) {
            if (!buttons[key].down) continue;
            repeatKey = key;
            repeatVertical = action.held && !action.ignored;
            actionUsed |= repeatVertical;
            move(key == Up ? -1 : 1, repeatVertical);
            repeatFrom = now;
            repeatAt = now + 280;
        }
        if (repeatKey >= 0 && !buttons[repeatKey].held) repeatKey = -1;
        if (repeatKey >= 0 && int32_t(now - repeatAt) >= 0) {
            move(repeatKey == Up ? -1 : 1, repeatVertical);
            unsigned elapsed = now - repeatFrom;
            repeatAt = now + (elapsed < 600 ? 130 : elapsed < 1200 ? 85 : 50);
        }
        const auto& ok = buttons[OK];
        if (ok.down) {
            okAt = now;
            okShortcut = action.held && !action.ignored;
            if (okShortcut) {
                actionUsed = true;
                append(' ', now);
            }
        }
        if (ok.up && !okShortcut) {
            if (now - okAt >= 650) done = true;
            else choose(now);
        }
    }

    void target(int& tx, int& ty, int& tw) const {
        static constexpr int rows[] = {12, 21, 30, 38, 46, 54};
        ty = rows[row];
        if (row == 0 || row == 5) {
            const auto* edges = row == 0 ? suggestionEdges : toolEdges;
            int index = row == 0 ? suggestion() : tool();
            tx = edges[index];
            tw = edges[index + 1] - tx - 1;
        } else {
            tx = 4 + column * 12;
            tw = 12;
        }
    }

    void render(uint32_t now) {
        if (int32_t(now - blinkAt) >= 0) {
            caret = !caret;
            blinkAt = now + 480;
            dirty = true;
        }
        if (int32_t(now - frameAt) < 0) return;
        int tx, ty, tw;
        target(tx, ty, tw);
        if (!dirty && x == tx && y == ty && w == tw) return;
        x = stepToward(x, tx);
        y = stepToward(y, ty);
        w = stepToward(w, tw);
        frameAt = now + 24;
        dirty = false;
        lcd.clearBuffer();
        lcd.setFontMode(1);
        lcd.setDrawColor(1);
        lcd.setFont(u8g2_font_5x7_tr);
        const unsigned visible = min(19u, length);
        char tail[20]{};
        if (secret) memset(tail, '*', visible);
        else memcpy(tail, text + length - visible, visible);
        lcd.drawStr(2, 8, tail);
        if (caret) lcd.drawVLine(2 + visible * 5, 1, 8);
        lcd.drawStr(102, 8, secret ? "LOCK" : buttons[Action].held ? "ROW" : modes[mode]);
        lcd.drawHLine(0, 10, 128);
        if (secret) lcd.drawStr(2, 19, "Local input");
        else if (transient) lcd.drawStr(2, 19, "Hold OK or select DONE");
        else for (unsigned i = 0; i < C3Keys::Count; ++i) {
            char label[9]{};
            strncpy(label, suggestions.words[i], 8);
            if (strlen(suggestions.words[i]) > 8) label[7] = '~';
            lcd.drawStr(suggestionEdges[i] + 2, 19, *label ? label : "-");
        }
        lcd.drawHLine(0, 20, 128);
        for (int r = 1; r < 5; ++r) {
            int baseline = r == 1 ? 28 : 29 + (r-1)*8;
            for (int c = 0; c < 10; ++c)
                lcd.drawGlyph(8 + c * 12, baseline, layouts[mode][r - 1][c]);
        }
        lcd.drawHLine(0, 53, 128);
        lcd.drawStr(5, 61, "DEL");
        lcd.drawStr(31, 61, "SPACE");
        lcd.drawStr(65, 61, "MODE");
        if (!secret && !transient) lcd.drawStr(98, 61, "HIST");
        else lcd.drawStr(98, 61, "DONE");
        lcd.drawRFrame(x, y, w, 9, 2);
        if (&lcd == &display) display.sendChangedBuffer();
        else lcd.sendBuffer();
    }
};
}

VirtualKeyboard::VirtualKeyboard(U8G2* display, OneButton*, OneButton*, OneButton*) : screen(display) {}
String VirtualKeyboard::run(void (*heartbeat)()) { return edit(false, heartbeat); }
String VirtualKeyboard::runSensitive(void (*heartbeat)()) { return edit(true, heartbeat); }
String VirtualKeyboard::runTransient(void (*heartbeat)()) { return edit(false, heartbeat, true); }

String VirtualKeyboard::edit(bool sensitive, void (*heartbeat)(), bool transient) {
    if (!TextInput::begin(sensitive)) return {};
    Editor editor{*screen, sensitive, transient};
    const uint32_t start = millis();
    editor.edited(start);
    for (unsigned i = 0; i < 4; ++i) {
        bool held = !digitalRead(pins[i]) || (!sensitive && deskPressed(pins[i]));
        editor.buttons[i].raw = editor.buttons[i].held = editor.buttons[i].ignored = held;
    }
    while (!editor.done) {
        if (heartbeat) heartbeat();
        esp_task_wdt_reset();
        const uint32_t now = millis();
        editor.keys(now);
        if (editor.done) break;
        if (!sensitive) {
            char remote[TextInput::RemoteMax + 1];
            size_t count = TextInput::take(remote);
            if (count && editor.length + count <= MaxInput) {
                memcpy(editor.text + editor.length, remote, count + 1);
                editor.length += count;
                editor.historyIndex = 0;
                editor.edited(now);
            }
            if (!transient) editor.predict(now);
        }
        editor.render(now);
        delay(5);
    }
    if (!sensitive && !transient) TextInput::remember(editor.text);
    String result(editor.text);
    if (sensitive) {
        volatile char* clear = editor.text;
        for (unsigned i = 0; i < sizeof editor.text; ++i) clear[i] = 0;
    }
    TextInput::end();
    return result;
}
