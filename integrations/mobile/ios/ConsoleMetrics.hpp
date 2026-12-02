#pragma once

#include <cstdio>
#include <cstring>

inline void caseWriteMetrics(std::FILE* output, const char* message) {
    constexpr char whole[] = "CASE metrics ";
    constexpr char part[] = "CASE metrics-part ";
    if (message && (std::strncmp(message, whole, sizeof(whole) - 1) == 0 ||
                    std::strncmp(message, part, sizeof(part) - 1) == 0))
        std::fprintf(output, "%s\n", message);
}
