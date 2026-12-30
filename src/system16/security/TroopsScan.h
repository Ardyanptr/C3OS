#pragma once
#include "../UpdatePlan.h"

namespace Troops {
enum class Result { Waiting, Clean, Changed, Unreadable, Invalid, Limited, LowMemory, Stopped };
struct Report {
    Result result = Result::Waiting;
    unsigned checked = 0, issues = 0;
    char first[96]{};
    void issue(Result kind, const char* path) {
        if (!issues++) {
            result = kind;
            snprintf(first, sizeof(first), "%s", path);
        }
    }
};

// The reader supplies a bounded streaming digest and yields between files.
// A legacy manifest permits presence checks only, never an integrity pass.
template <class Reader>
Report scan(JsonVariantConst manifest, Reader& reader) {
    Report out;
    const bool verified = Publisher::valid(manifest);
    out.result = verified ? Result::Clean : Result::Limited;
    Publisher::Version version;
    if (!verified &&
        (!manifest["commit"].isNull() || !version.parse(Publisher::field(manifest["ver"])))) {
        out.issue(Result::Invalid, Publisher::config);
        return out;
    }
    auto check = [&](const char* path, const char* expected, unsigned size) {
        Result result = reader.check(path, expected, size);
        if (result == Result::Stopped || result == Result::LowMemory) {
            out.result = result;
            return false;
        }
        ++out.checked;
        if (result != Result::Clean) out.issue(result, path);
        return true;
    };
    if (!check("/cfg/user_prefs.lua", nullptr, 0)) return out;
    if (verified) {
        for (auto item : manifest["updates_file"].as<JsonArrayConst>()) {
            if (!check(Publisher::field(item["local_path"]), Publisher::field(item["sha256"]),
                       item["size"].as<unsigned>()))
                break;
        }
    } else {
        for (auto path : Publisher::required)
            if (!check(path, nullptr, 0)) break;
    }
    return out;
}
}  // namespace Troops
