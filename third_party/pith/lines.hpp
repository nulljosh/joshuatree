// Sorted lists: words, file paths, numbers that count up.
//
// Each line of a sorted list begins like the one above it. So a line is
// written as a count, how many letters to drop from the end of the line above,
// and then the letters that are new. For "apple", "apply", "apt":
//
//   0 apple   1 y   3 t
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace pith {

const size_t kDropAll = 255;  // this count means nothing is shared

inline size_t line_length(const uint8_t* s, size_t n) {
    const void* end = n ? memchr(s, '\n', n) : nullptr;
    return end ? size_t(static_cast<const uint8_t*>(end) - s) : n;
}

inline std::vector<uint8_t> lines_out(const uint8_t* s, size_t n) {
    std::vector<uint8_t> out;
    out.reserve(n + n / 8);
    const uint8_t* above = s;
    size_t above_length = 0;
    for (size_t i = 0; i < n;) {
        const size_t length = line_length(s + i, n - i);
        const size_t most = std::min(length, above_length);
        size_t shared = 0;
        while (shared < most && s[i + shared] == above[shared]) shared++;
        if (above_length - shared >= kDropAll) shared = 0;
        out.push_back(uint8_t(std::min(above_length - shared, kDropAll)));
        const size_t end = std::min(n, i + length + 1);  // with the line's end, if it has one
        out.insert(out.end(), s + i + shared, s + end);
        above = s + i;
        above_length = length;
        i = end;
    }
    return out;
}

// n is how many bytes must come out. Anything else is damage.
inline std::vector<uint8_t> lines_back(const std::vector<uint8_t>& s, size_t n) {
    std::vector<uint8_t> out(n);
    size_t at = 0, above = 0, above_length = 0;
    for (size_t i = 0; i < s.size();) {
        const size_t drop = s[i++];
        if (drop != kDropAll && drop > above_length) throw std::runtime_error("corrupt block");
        const size_t shared = drop == kDropAll ? 0 : above_length - drop;
        const size_t fresh = line_length(s.data() + i, s.size() - i);
        const size_t take = std::min(s.size() - i, fresh + 1);
        if (shared + take > n - at) throw std::runtime_error("corrupt block");
        // The line above ends before this one starts, so the two never overlap.
        if (shared) memcpy(&out[at], &out[above], shared);
        if (take) memcpy(&out[at + shared], &s[i], take);
        above = at;
        above_length = shared + fresh;
        at += shared + take;
        i += take;
    }
    if (at != n) throw std::runtime_error("corrupt block");
    return out;
}

// Does dropping what lines share save an eighth?
inline bool looks_sorted(const uint8_t* s, size_t n) { return n >= 64 && lines_out(s, n).size() <= n - n / 8; }

}  // namespace pith
