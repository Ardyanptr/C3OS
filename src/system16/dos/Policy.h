#pragma once
#include "Registry.h"

namespace rcpm {
// No probing during parsing, help, or completion. Ask the adapter only for
// resources actually used by this command, including on degraded boots.
template <class Platform>
const char* unavailable(const Args& a, Platform& p) {
    if (a.cmd->group == Group::storage && !a.is("fs mount") && !p.mounted())
        return "storage unavailable; try fs mount --readonly";
    if ((!strncmp(a.cmd->name, "vm ", 3) || a.is("ec status")) && !p.online())
        return "C3EC offline";
    if (!strncmp(a.cmd->name, "service ", 8)) {
        if (a.cmd->confirm && strcmp(a.get("name"), "WiFiMonitor"))
            return "service protected or unmanaged";
        if (!p.services()) return "no registered services in preboot";
    }
    if (!a.has("dry-run") &&
        (a.is("wifi rssi") || a.is("ip route") || a.is("arp list") || a.is("ping") ||
         a.is("dns lookup") || a.is("nslookup") || a.is("tls info") || a.is("http head")) &&
        !p.connected())
        return "station disconnected";
    return nullptr;
}

template <class FS>
bool mount(FS& fs) {
    return fs.begin(false);
}

inline bool remember(const Args& a) {
    return !a.is("wifi connect") && !a.is("history") && !a.has("pass") && !a.has("ask-pass");
}
}  // namespace rcpm
