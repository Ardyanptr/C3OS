#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

namespace rcpm {
enum class Group { shell, hardware, system, storage, network, subsystem };
struct Command {
    const char* name;
    Group group;
    const char* options;  // !required, ?optional, +switch. First value may be positional.
    const char* help;
    bool confirm;
};
#define CMD(group, name, args, help, confirm) {name, Group::group, args, help, confirm},
inline constexpr Command commands[] = {
#include "Commands.inc"
};
#undef CMD
constexpr size_t MaxLine = 256;
constexpr unsigned MaxTokens = 32;
constexpr const char* globals = "+help +verbose +quiet +json +dry-run ?timeout";
inline bool number(const char* s, unsigned low, unsigned high, unsigned& out) {
    if (!s || !*s) return false;
    uint64_t v = 0;
    for (; *s; s++) {
        if (*s < '0' || *s > '9') return false;
        v = v * 10 + (*s - '0');
        if (v > high) return false;
    }
    if (v < low) return false;
    out = unsigned(v);
    return true;
}
inline char option(const char* spec, const char* key) {
    while (*spec) {
        char kind = *spec++;
        size_t n = strcspn(spec, " ");
        if (strlen(key) == n && !strncmp(spec, key, n)) return kind;
        spec += n;
        if (*spec) ++spec;
    }
    return 0;
}
struct Args {
    const Command* cmd = nullptr;
    const char* keys[18] = {};
    const char* values[18] = {};
    unsigned count = 0, timeout = 10000;
    bool is(const char* name) const { return cmd && !strcmp(name, cmd->name); }
    const char* get(const char* key, const char* fallback = nullptr) const {
        for (unsigned i = 0; i < count; i++)
            if (!strcmp(key, keys[i])) return values[i];
        return fallback;
    }
    bool has(const char* key) const { return get(key) != nullptr; }
    bool integer(const char* key, unsigned low, unsigned high, unsigned& value) const {
        return !has(key) || number(get(key), low, high, value);
    }
    char first[20] = {};
    const char* parse(char* line) {
        *this = Args{};
        char* words[MaxTokens];
        unsigned n = 0;
        char* w = line;
        for (char* r = line; *r;) {
            if (*r == ' ' || *r == '\t') {
                ++r;
                continue;
            }
            if (n == MaxTokens) return "too many arguments";
            words[n++] = w;
            char quote = 0;
            while (*r) {
                char c = *r++;
                if (!quote && (c == ' ' || c == '\t')) break;
                if (c == '\\' && quote != '\'') {
                    if (!*r) return "unfinished escape";
                    *w++ = *r++;
                } else if (quote && c == quote)
                    quote = 0;
                else if (!quote && (c == '\'' || c == '"'))
                    quote = c;
                else
                    *w++ = c;
            }
            if (quote) return "unterminated quote";
            *w++ = 0;
        }
        if (!n) return "empty command";
        if (n == 1 && (!strcmp(words[0], "--help") || !strcmp(words[0], "-h"))) {
            for (const auto& c : commands)
                if (!strcmp(c.name, "help")) cmd = &c;
            return cmd ? nullptr : "missing help command";
        }
        unsigned consumed = 0;
        for (const auto& c : commands) {
            const char* p = c.name;
            unsigned i = 0;
            while (*p && i < n) {
                size_t width = strcspn(p, " ");
                if (strlen(words[i]) != width || strncasecmp(p, words[i], width)) break;
                ++i;
                p += width;
                if (*p) ++p;
            }
            if (!*p && i > consumed) {
                cmd = &c;
                consumed = i;
            }
        }
        if (!cmd) return "unknown command; try help";
        const char* spec = cmd->options;
        if (*spec == '!' || *spec == '?') {
            size_t len = strcspn(spec + 1, " ");
            if (len >= sizeof(first)) return "bad schema";
            memcpy(first, spec + 1, len);
        }
        bool literal = false;
        for (unsigned i = consumed; i < n; i++) {
            char* token = words[i];
            const char* key = nullptr;
            const char* value = nullptr;
            if (!literal && !strcmp(token, "--")) {
                literal = true;
                continue;
            }
            if (!literal && token[0] == '-') {
                if (token[1] == '-') {
                    key = token + 2;
                    char* equals = strchr(token + 2, '=');
                    if (equals) {
                        *equals = 0;
                        value = equals + 1;
                    }
                } else {
                    static const char* aliases[] = {"-h", "help",  "-v", "verbose",
                                                    "-q", "quiet", "-t", "timeout",
                                                    "-j", "json",  "-n", "dry-run"};
                    for (unsigned k = 0; k < 12; k += 2)
                        if (!strcmp(token, aliases[k])) key = aliases[k + 1];
                }
                if (!key || !*key) return "invalid option";
                char kind = option(spec, key);
                if (!kind) kind = option(globals, key);
                if (!kind) return "unknown option";
                if (kind == '+') {
                    if (value) return "flag takes no value";
                    value = "1";
                } else if (!value) {
                    if (++i >= n || words[i][0] == '-') return "missing option value";
                    value = words[i];
                }
            } else {
                if (!*first) return "unexpected positional argument";
                key = first;
                value = token;
            }
            if (!*value || has(key) || count >= 18) return "empty, repeated or excess argument";
            keys[count] = key;
            values[count++] = value;
        }
        if (has("help")) return nullptr;
        if (has("quiet") && has("verbose")) return "choose quiet or verbose";
        if (!integer("timeout", 100, 120000, timeout)) return "timeout range 100..120000 ms";
        while (*spec) {
            char kind = *spec++;
            size_t len = strcspn(spec, " ");
            bool found = false;
            for (unsigned i = 0; i < count; i++)
                if (strlen(keys[i]) == len && !strncmp(keys[i], spec, len)) found = true;
            if (!found && kind == '!') return "missing required argument";
            spec += len;
            if (*spec) ++spec;
        }
        return nullptr;
    }
};
}  // namespace rcpm
