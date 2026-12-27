// Burrows-Wheeler transform over suffixes, with an implied end marker.
#pragma once
#include <cstdint>
#include <stdexcept>
#include <vector>

#include "sais.hpp"

namespace pith {

// Rows are the sorted suffixes of s + '$'. Row 0 is "$" itself.
// Returns the last column without the '$' entry; `primary` is the row it sat in.
inline std::vector<uint8_t> bwt_forward(const uint8_t* s, size_t n, uint32_t& primary) {
    std::vector<uint8_t> out(n);
    primary = 0;
    if (n == 0) return out;
    std::vector<int> sa = sa_is(s, int(n), 255);
    size_t k = 0;
    out[k++] = s[n - 1];
    for (size_t j = 0; j < n; j++) {
        if (sa[j] == 0) primary = uint32_t(j + 1);
        else out[k++] = s[sa[j] - 1];
    }
    return out;
}

inline std::vector<uint8_t> bwt_inverse(const std::vector<uint8_t>& b, uint32_t primary) {
    size_t n = b.size();
    std::vector<uint8_t> out(n);
    if (n == 0) return out;
    if (primary == 0 || primary > n) throw std::runtime_error("bad primary index");
    uint32_t count[257] = {0};
    for (uint8_t c : b) count[c + 1]++;
    for (int c = 0; c < 256; c++) count[c + 1] += count[c];
    // lf[row] = row of the suffix one character earlier in the text
    std::vector<uint32_t> lf(n + 1, 0);
    for (size_t row = 0; row <= n; row++) {
        if (row == primary) continue;
        uint8_t c = b[row < primary ? row : row - 1];
        lf[row] = 1 + count[c]++;
    }
    uint32_t row = 0;
    for (size_t k = n; k-- > 0;) {
        if (row == primary) throw std::runtime_error("corrupt block");
        out[k] = b[row < primary ? row : row - 1];
        row = lf[row];
    }
    return out;
}

}  // namespace pith
