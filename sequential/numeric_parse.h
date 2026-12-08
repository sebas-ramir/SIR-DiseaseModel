#ifndef SIR_NUMERIC_PARSE_H
#define SIR_NUMERIC_PARSE_H

#include <cstdint>
#include <cstdlib>
#include <limits>
#include <string>
#include <string_view>

using namespace std;

/// Parses text made only of decimal digits as an unsigned 64-bit integer.
/// <returns>True if the whole text was a valid number that fits in 64 bits.</returns>
inline bool parseUnsigned(string_view text, uint64_t& value) {
    if (text.empty()) {
        return false;
    }
    uint64_t result = 0;
    for (char c : text) {
        if (c < '0' || c > '9') {
            return false;
        }
        const auto digit = static_cast<uint64_t>(c - '0');
        if (result > (numeric_limits<uint64_t>::max() - digit) / 10) {
            return false;
        }
        result = result * 10 + digit;
    }
    value = result;
    return true;
}

/// Parses a decimal floating-point number; rejects empty text and trailing characters.
inline bool parseDouble(const string& text, double& value) {
    char* end = nullptr;
    value = strtod(text.c_str(), &end);
    return !text.empty() && end == text.c_str() + text.size();
}

#endif  // SIR_NUMERIC_PARSE_H
