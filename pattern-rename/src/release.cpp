#include "release.h"

#include <array>
#include <sstream>

namespace {

bool ParseVersion(const std::string& text, std::array<int, 3>& out) {
    size_t at = 0;
    for (size_t part = 0; part < 3; ++part) {
        const size_t start = at;
        int value = 0;
        while (at < text.size() && text[at] >= '0' && text[at] <= '9' && at - start < 5)
            value = value * 10 + (text[at++] - '0');
        if (at == start) return false;
        out[part] = value;
        if (part < 2 && (at >= text.size() || text[at++] != '.')) return false;
    }
    return at == text.size();
}

}  // namespace

bool ParseRelease(const std::string& text, Release& out) {
    std::istringstream in(text);
    std::string version, hash, extra;
    std::array<int, 3> numbers;
    if (!(in >> version >> hash) || (in >> extra)) return false;
    if (!ParseVersion(version, numbers) || hash.size() != 64 ||
        hash.find_first_not_of("0123456789abcdef") != std::string::npos)
        return false;
    out = {version, hash};
    return true;
}

bool IsNewer(const std::string& candidate, const std::string& current) {
    std::array<int, 3> a, b;
    return ParseVersion(candidate, a) && ParseVersion(current, b) && a > b;
}
