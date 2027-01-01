#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace C3Web {
constexpr size_t UrlLimit = 768;
constexpr size_t Columns = 24;
constexpr size_t LineLimit = 120;
constexpr size_t LinkLimit = 48;
using View = std::string_view;

inline bool starts(View text, View prefix) {
    return text.substr(0, prefix.size()) == prefix;
}

inline View trim(View text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
    return text;
}

inline std::string lower(View text) {
    std::string result(text);
    for (char& c : result) c = std::tolower(static_cast<unsigned char>(c));
    return result;
}

inline std::string escape(View input, bool query) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string text;
    for (unsigned char c : input) {
        const bool unreserved = std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~';
        const bool urlSymbol = c >= 0x21 && c <= 0x7e && c != '"' && c != '<' && c != '>';
        if (unreserved || (!query && urlSymbol)) text += c;
        else {
            text += '%';
            text += hex[c >> 4];
            text += hex[c & 15];
        }
    }
    return text;
}

inline View withoutFragment(View url) { return url.substr(0, url.find('#')); }

inline size_t authorityEnd(View url, size_t start) {
    const size_t end = url.find_first_of("/?#", start);
    return end == View::npos ? url.size() : end;
}

inline std::string resolve(View base, View reference) {
    reference = withoutFragment(trim(reference));
    if (reference.empty() || reference.size() > UrlLimit ||
        reference.find_first_of("\r\n\\") != View::npos) return {};

    std::string absolute;
    const auto delimiter = reference.find_first_of(":/?");
    if (delimiter != View::npos && reference[delimiter] == ':') {
        const std::string scheme = lower(reference.substr(0, delimiter));
        if ((scheme != "http" && scheme != "https") || reference.substr(delimiter, 3) != "://") return {};
        absolute = scheme + std::string(reference.substr(delimiter));
    } else {
        const size_t scheme = base.find("://");
        if (scheme == View::npos) return {};
        const size_t end = authorityEnd(base, scheme + 3);
        const View origin = base.substr(0, end);
        const View basePath = base.substr(end);
        const View path = basePath.substr(0, basePath.find_first_of("?#"));
        if (starts(reference, "//")) absolute = std::string(base.substr(0, scheme + 1)) + std::string(reference);
        else if (reference.front() == '/') absolute = std::string(origin) + std::string(reference);
        else if (reference.front() == '?') absolute = std::string(origin) + std::string(path) + std::string(reference);
        else {
            const auto slash = path.rfind('/');
            absolute = std::string(origin) + (slash == View::npos ? "/" : std::string(path.substr(0, slash + 1)));
            absolute += reference;
        }
    }

    const size_t start = absolute.find("://") + 3;
    const size_t end = authorityEnd(absolute, start);
    const View host(absolute.data() + start, end - start);
    if (host.empty() || host.find_first_of(" @\t") != View::npos) return {};

    View suffix(absolute.data() + end, absolute.size() - end);
    const auto query = suffix.find('?');
    View path = suffix.substr(0, query);
    if (!path.empty()) path.remove_prefix(1);
    // Resolve dot segments while keeping the case, query and repeated slashes.
    std::string normalized = absolute.substr(0, end);
    const size_t originSize = normalized.size();
    for (;;) {
        const size_t slash = path.find('/');
        const View segment = path.substr(0, slash);
        if (segment == ".." && normalized.size() > originSize) normalized.resize(normalized.rfind('/'));
        if (segment != "." && segment != "..") {
            normalized += '/';
            normalized += segment;
        } else if (slash == View::npos) normalized += '/';
        if (slash == View::npos) break;
        path.remove_prefix(slash + 1);
    }
    if (query != View::npos) normalized += suffix.substr(query);
    normalized = escape(normalized, false);
    return normalized.size() <= UrlLimit ? normalized : std::string{};
}

inline std::string address(View input, bool google = false) {
    input = trim(input);
    if (input.empty() || input.size() > UrlLimit) return {};
    if (!google) {
        const size_t scheme = input.find("://");
        if (scheme != View::npos && scheme < input.find_first_of(" \t")) return resolve({}, input);
        const View host = input.substr(0, input.find_first_of("/?#"));
        if (host.find_first_of(" \t") == View::npos &&
            (host.find('.') != View::npos || host.find(':') != View::npos || host == "localhost")) {
            return resolve({}, "https://" + std::string(input));
        }
    }
    std::string url = google ? "https://www.google.com/search?q=" : "https://lite.duckduckgo.com/lite/?q=";
    url += escape(input, true);
    return url.size() <= UrlLimit ? url : std::string{};
}

inline unsigned entity(View text) {
    if (text == "amp") return '&';
    if (text == "lt") return '<';
    if (text == "gt") return '>';
    if (text == "quot") return '"';
    if (text == "apos") return '\'';
    if (text == "nbsp") return ' ';
    if (!starts(text, "#")) return 0;
    text.remove_prefix(1);
    const bool hex = starts(text, "x") || starts(text, "X");
    if (hex) text.remove_prefix(1);
    if (text.empty() || text.size() > 7) return 0;
    unsigned code = 0;
    for (unsigned char c : text) {
        c = std::tolower(c);
        if (c >= '0' && c <= '9') code = code * (hex ? 16 : 10) + c - '0';
        else if (hex && c >= 'a' && c <= 'f') code = code * 16 + c - 'a' + 10;
        else return 0;
    }
    return code <= 0x10ffff ? code : 0;
}

inline char glyph(unsigned code) {
    if (code == 0xa0 || code == '\t' || code == '\n' || code == '\r') return ' ';
    if (code >= 0x2018 && code <= 0x2019) return '\'';
    if (code >= 0x201c && code <= 0x201d) return '"';
    if (code >= 0x2013 && code <= 0x2014) return '-';
    return code >= 32 && code <= 126 ? static_cast<char>(code) : '?';
}

inline std::string attribute(View rest, View key) {
    while (!(rest = trim(rest)).empty()) {
        const size_t nameEnd = rest.find_first_of("= \r\n\t");
        const View name = rest.substr(0, nameEnd);
        if (nameEnd == View::npos) break;
        rest = trim(rest.substr(nameEnd));
        if (!starts(rest, "=")) continue;
        rest = trim(rest.substr(1));
        if (rest.empty()) break;
        const bool quoted = rest.front() == '"' || rest.front() == '\'';
        const char quote = rest.front();
        if (quoted) rest.remove_prefix(1);
        const size_t end = quoted ? rest.find(quote) : rest.find_first_of(" \r\n\t");
        const View value = rest.substr(0, end);
        if (lower(name) == key) {
            std::string result;
            for (size_t i = 0; i < value.size(); ++i) {
                if (value[i] == '&') {
                    const auto semi = value.find(';', i + 1);
                    if (semi != View::npos && semi - i <= 10) {
                        const unsigned code = entity(value.substr(i + 1, semi - i - 1));
                        if (code >= 32 && code <= 126) {
                            result += static_cast<char>(code);
                            i = semi;
                            continue;
                        }
                    }
                }
                result += value[i];
            }
            return result;
        }
        if (end == View::npos) break;
        rest.remove_prefix(end + quoted);
    }
    return {};
}

struct Line {
    std::array<char, Columns + 1> text{};
    uint8_t link = 0;
};

struct Page {
    std::string url, base;
    std::vector<std::string> links;
    std::vector<Line> lines;
    bool clipped = false;
};

class Reader {
public:
    Reader(Page& page, bool html) : page(page), html(html) {}

    void put(char c) {
        if (full()) return;
        if (!html) {
            if (c == '\n') flush();
            else if (c != '\r') character(c);
        } else if (comment) {
            if (c == '>' && dashes >= 2) comment = false;
            dashes = c == '-' ? std::min(dashes + 1, 2) : 0;
        } else if (inTag) {
            if (tag == "!--") {
                comment = true;
                dashes = 0;
                inTag = false;
                put(c);
                return;
            }
            // A literal '<' in script/style text must not swallow the closing tag.
            if (c == '<' && !skip.empty() && !quote) tag.clear();
            else if (c == '>' && !quote) {
                if (tag.size() <= UrlLimit) handleTag();
                inTag = false;
            } else {
                if (c == quote) quote = 0;
                else if (!quote && (c == '\'' || c == '"') && skip.empty()) quote = c;
                if (tag.size() <= UrlLimit) tag += c;
            }
        } else if (c == '<') {
            emitEntity();
            tag.clear();
            quote = 0;
            inTag = true;
        } else if (skip.empty() && !inHead) {
            if (inEntity) {
                if (c == ';') {
                    const unsigned code = entity(entityText);
                    if (code) append(glyph(code));
                    else { emitEntity(); append(';'); }
                    inEntity = false;
                    return;
                }
                if (entityText.size() < 10 && (std::isalnum(static_cast<unsigned char>(c)) || c == '#')) {
                    entityText += c;
                    return;
                }
                emitEntity();
            }
            if (c == '&') {
                inEntity = true;
                entityText.clear();
            } else character(c);
        }
    }

    bool full() const { return page.lines.size() >= LineLimit; }
    void finish() { emitEntity(); flush(); }

private:
    Page& page;
    bool html;
    bool inTag = false, inEntity = false, comment = false, inHead = false;
    int dashes = 0;
    char quote = 0;
    std::string tag, skip, entityText, line;
    uint8_t activeLink = 0;

    void character(unsigned char c) {
        if ((c & 0xc0) != 0x80) append(glyph(c));
    }

    void append(char c) {
        if (full() || (c == ' ' && (line.empty() || line.back() == ' '))) return;
        const size_t width = activeLink ? Columns - 1 : Columns;
        if (line.size() == width) {
            const size_t space = line.rfind(' ');
            std::string tail;
            if (c != ' ' && space != std::string::npos && space >= width / 2) {
                tail = line.substr(space + 1);
                line.resize(space);
            }
            flush();
            line = std::move(tail);
            if (c == ' ' && line.empty()) return;
        }
        if (!full()) line += c;
    }

    void flush() {
        if (!line.empty() && !full()) {
            Line row;
            row.link = activeLink;
            if (activeLink) row.text[0] = '>';
            const auto text = trim(line);
            std::copy(text.begin(), text.end(), row.text.begin() + (activeLink != 0));
            page.lines.push_back(row);
        }
        line.clear();
    }

    void emitEntity() {
        if (!inEntity) return;
        inEntity = false;
        append('&');
        for (char c : entityText) append(c);
    }

    void handleTag() {
        View body = trim(tag);
        const bool closing = starts(body, "/");
        if (closing) body.remove_prefix(1);
        const size_t end = body.find_first_of(" \t\n\r/");
        const std::string name = lower(body.substr(0, end));
        if (closing && name == skip) { skip.clear(); return; }
        if (!skip.empty()) return;
        if (name == "head") { inHead = !closing; return; }
        if (!closing &&
            (name == "script" || name == "style" || name == "template" || name == "svg")) {
            flush();
            skip = name;
            return;
        }
        if (inHead) {
            if (name == "base" && !closing && page.base.empty() && end != View::npos)
                page.base = resolve(page.url, attribute(body.substr(end), "href"));
            return;
        }
        if (name == "a") {
            flush();
            activeLink = 0;
            if (!closing && end != View::npos && page.links.size() < LinkLimit) {
                auto href = attribute(body.substr(end), "href");
                if (!resolve(page.base.empty() ? page.url : page.base, href).empty()) {
                    page.links.push_back(std::move(href));
                    activeLink = page.links.size();
                }
            }
        } else if (name == "br" || name == "p" || name == "div" || name == "li" ||
                   name == "tr" || name == "hr" || name == "section" || name == "pre" ||
                   (name.size() == 2 && name[0] == 'h' && name[1] >= '1' && name[1] <= '6')) flush();
        else if (name == "td" || name == "th") append(' ');
    }
};
}  // namespace C3Web
