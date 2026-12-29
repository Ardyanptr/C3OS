#pragma once
#include <stdio.h>
#include <string.h>
namespace rcpm {
constexpr const char* area = "/recovery-data";
inline bool inside(const char* path) {
    return !strncmp(path, area, strlen(area)) && path[strlen(area)] == '/' &&
           path[strlen(area) + 1];
}
inline bool pathFor(const char* cwd, const char* input, char (&path)[96]) {
    if (!input || !*input) return false;
    if (!strcmp(input, ".")) input = cwd;
    int n = *input == '/' ? snprintf(path, 96, "%s", input)
                          : snprintf(path, 96, "%s%s%s", cwd, strcmp(cwd, "/") ? "/" : "", input);
    if (n <= 0 || n >= 96) return false;
    if (n > 1 && path[n - 1] == '/') path[--n] = 0;
    for (const char* p = path; *p; p++) {
        if (*p == '/' && (p[1] == '.' || p[1] == '/')) return false;
        if ((unsigned char)*p < 32 || (unsigned char)*p >= 127 || *p == '\\' || *p == ':')
            return false;
    }
    return true;
}
}  // namespace rcpm
