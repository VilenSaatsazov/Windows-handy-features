// Parsing of the published release description: "<version> <sha256>".
#pragma once
#include <string>

struct Release {
    std::string version;  // Three numbers separated by dots.
    std::string sha256;   // 64 lowercase hexadecimal digits.
};

bool ParseRelease(const std::string& text, Release& out);
bool IsNewer(const std::string& candidate, const std::string& current);
