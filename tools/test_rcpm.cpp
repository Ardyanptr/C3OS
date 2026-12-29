// g++ -std=c++17 -Wall -Wextra -Isrc tools/test_rcpm.cpp -o test_rcpm
#include <cassert>
#include <cstdio>
#include <set>
#include <string>

#include "system16/dos/Paths.h"
#include "system16/dos/Policy.h"

using namespace rcpm;
struct Board {
    bool fs = false, ec = false, net = false, svc = false;
    unsigned attempts = 0;
    bool begin(bool format) {
        assert(!format);
        ++attempts;
        return fs;
    }
    bool mounted() { return fs; }
    bool online() { return ec; }
    bool connected() { return net; }
    bool services() { return svc; }
};
struct Fixture {
    Args a;
    char line[MaxLine];
    const char* parse(const char* input) {
        assert(strlen(input) < sizeof(line));
        strcpy(line, input);
        return a.parse(line);
    }
};
int main() {
    Fixture f;
    std::set<std::string> unique;
    for (const auto& cmd : commands) {
        assert(*cmd.help && unique.insert(cmd.name).second);
        std::string help = std::string(cmd.name) + " --help";
        assert(!f.parse(help.c_str()) && f.a.cmd == &cmd && f.a.has("help"));
        std::string full = cmd.name;
        auto p = cmd.options;
        while (*p) {
            char kind = *p++;
            assert(kind == '!' || kind == '+' || kind == '?');
            size_t len = strcspn(p, " ");
            assert(len && len < 20);
            std::string name(p, len);
            assert(!option(globals, name.c_str()));
            full += " --" + name;
            if (kind != '+') full += " x";
            p += len;
            if (*p) ++p;
        }
        assert(!f.parse(full.c_str()) && f.a.cmd == &cmd);
    }
    assert(!f.parse("wifi connect --ssid \"two words\" --ask-pass -v -t 5000"));
    assert(!strcmp(f.a.get("ssid"), "two words") && f.a.has("verbose") && f.a.timeout == 5000);
    assert(!remember(f.a));
    assert(!f.parse("wifi connect 'two words' --pass='dummy secret' --json") && !remember(f.a));
    assert(!f.parse("WIFI connect --ssid=\"left \\\" right\" --dry-run") &&
           !strcmp(f.a.get("ssid"), "left \" right"));
    assert(!f.parse("cd -- -sample") && !strcmp(f.a.get("path"), "-sample"));
    assert(!f.parse("help wifi") && !strcmp(f.a.get("command"), "wifi"));
    assert(!f.parse("net stack info -j") && f.a.is("net stack info") && remember(f.a));
    for (auto bad : {"",
                     "unknown",
                     "cpu set",
                     "cpu set --frequency",
                     "cpu set --frequency --verbose",
                     "wifi connect --ssid 'open",
                     "wifi connect --ssid x --ssid y",
                     "wifi connect --ssid=",
                     "hwinfo --unknown",
                     "ver -q -v",
                     "ps --json=1",
                     "dir /one /two",
                     "cpu set 80 --frequency 160",
                     "net stack",
                     "ver -t -1",
                     "ver -t 0",
                     "ver -t 100x",
                     "ver --timeout 120001",
                     "ver --timeout 9999999999999999999999999999",
                     "cd bad\\",
                     "rm --path / --bad",
                     "wifi status --pass dummy",
                     "wifi connect --pass dummy",
                     "wifi connect ''",
                     "dir a b c d e f g h i j k l m n o p q r s t u v w x y z a b c d e f g"})
        assert(f.parse(bad));
    unsigned n;
    assert(number("120000", 100, 120000, n) && n == 120000);
    assert(!number("4294967296", 0, UINT32_MAX, n));
    Board b;
    assert(!mount(b) && b.attempts == 1);
    for (auto line :
         {"vm status", "ec status", "wifi rssi", "ping --host 192.168.1.1", "dir", "fs info",
          "service status --name WiFiMonitor", "service start WiFiMonitor"}) {
        assert(!f.parse(line) && unavailable(f.a, b));
    }
    for (auto line : {"help", "ver", "mem info", "wifi status", "fs mount --readonly", "exit"})
        assert(!f.parse(line) && !unavailable(f.a, b));
    b.fs = b.net = b.ec = b.svc = true;
    assert(mount(b) && b.attempts == 2);
    for (auto line : {"dir", "ec status", "wifi rssi", "service restart WiFiMonitor"})
        assert(!f.parse(line) && !unavailable(f.a, b));
    assert(!f.parse("service stop watchdog") && unavailable(f.a, b));
    for (auto line : {"rm /tmp", "mv x --destination y", "boot safe", "shutdown", "reboot",
                      "vm stop", "wifi forget x", "socket close 1", "fs unmount", "restore backup"})
        assert(!f.parse(line) && f.a.cmd->confirm);
    char path[96];
    for (auto input :
         {"../cfg", "/recovery-data/../cfg", "/recovery-data//cfg", "/recovery-data/.copy",
          "/recovery-data/./cfg", "/recovery-data/..\\cfg", "/cfg", "/prism", "/recovery-data2/x",
          "/recovery-data", "/settings.bin", "/recovery-data/a\nb"})
        assert(!pathFor("/recovery-data", input, path) || !inside(path));
    assert(pathFor("/recovery-data", "file name", path) && inside(path));
    assert(!pathFor("/", std::string(128, 'x').c_str(), path));
    printf(
        "PASS: %zu command schemas, parser, degraded boot, storage boundaries, confirmation "
        "policy\n",
        unique.size());
}
