// Fixed-width records: spreadsheets, scans, samples, arrays of numbers.
//
// A sort brings together bytes with the same bytes after them, and says nothing
// about bytes that share a place in their records. Two reversible
// rearrangements, done before the sort, make that visible:
//
//   columns  the first byte of every record, then the second of every record...
//   steps    each byte less the one a record earlier
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "calls.hpp"
#include "lines.hpp"

namespace pith {

const size_t kMaxWidth = 1024;

struct Shape {
    enum Kind { kPlain, kColumns, kSteps, kX86, kArm, kLines, kDirect, kDeep };
    Kind kind = kPlain;
    size_t width = 0;  // for columns and steps. For kDeep, what it is: kPlain is text
    // In the file: the width times 8, plus the kind.
    uint32_t code() const { return uint32_t(width * 8 + kind); }
    // False if the code cannot be real.
    static bool parse(uint32_t code, Shape& s) {
        const uint32_t kind = code & 7;
        s.kind = Kind(kind);
        s.width = code >> 3;
        if (kind == kColumns || kind == kSteps) return s.width > 0 && s.width <= kMaxWidth;
        if (kind == kDeep) return s.width == kPlain || s.width == kX86 || s.width == kArm || s.width == kDirect;
        return s.width == 0;
    }
    // Sorted before it is modelled? Programs and the like are not.
    bool sorts() const { return kind != kX86 && kind != kArm && kind != kDirect && kind != kDeep; }
};

// Every shape but kLines keeps the length.
inline std::vector<uint8_t> arrange(const uint8_t* s, size_t n, Shape shape) {
    if (shape.kind == Shape::kDeep) shape = Shape{Shape::Kind(shape.width), 0};
    if (shape.kind == Shape::kLines) return lines_out(s, n);
    std::vector<uint8_t> out(s, s + n);
    const size_t w = shape.width;
    if (shape.kind == Shape::kSteps) {
        for (size_t i = w; i < n; i++) out[i] = uint8_t(s[i] - s[i - w]);
    } else if (shape.kind == Shape::kColumns) {
        const size_t rows = n / w;  // a last part record stays where it is
        for (size_t c = 0, k = 0; c < w; c++)
            for (size_t r = 0; r < rows; r++) out[k++] = s[r * w + c];
    } else if (shape.kind == Shape::kX86) {
        x86_calls(out.data(), n, false);
    } else if (shape.kind == Shape::kArm) {
        arm_calls(out.data(), n, false);
    }
    return out;
}

// n is the length before arrange.
inline std::vector<uint8_t> restore(std::vector<uint8_t> s, Shape shape, size_t n) {
    if (shape.kind == Shape::kDeep) shape = Shape{Shape::Kind(shape.width), 0};
    if (shape.kind == Shape::kLines) return lines_back(s, n);
    const size_t w = shape.width;
    if (shape.kind == Shape::kSteps) {
        for (size_t i = w; i < n; i++) s[i] = uint8_t(s[i] + s[i - w]);
    } else if (shape.kind == Shape::kColumns) {
        std::vector<uint8_t> out(s);
        const size_t rows = n / w;
        for (size_t c = 0, k = 0; c < w; c++)
            for (size_t r = 0; r < rows; r++) out[r * w + c] = s[k++];
        return out;
    } else if (shape.kind == Shape::kX86) {
        x86_calls(s.data(), n, true);
    } else if (shape.kind == Shape::kArm) {
        arm_calls(s.data(), n, true);
    }
    return s;
}

// How many of n bytes are not within 4 of the byte w places on.
inline size_t strangers(const uint8_t* s, size_t n, size_t w) {
    size_t total = 0;
    for (size_t i = 0; i < n;) {
        uint8_t few = 0;  // counts in a byte, 255 at a time, so it is quick
        const size_t end = std::min(n, i + 255);
        for (; i < end; i++) few = uint8_t(few + (uint8_t(s[i] - s[i + w] + 4) > 8));
        total += few;
    }
    return total;
}

// Widths at which the data resembles itself far more than it does at others:
// the best one, and the shortest that divides it and gets halfway there. Seven
// records in a row can look better than one. Both are 0 if none stands out.
// Prose has none.
struct Widths {
    size_t best = 0, shortest = 0;
};

inline Widths find_widths(const uint8_t* s, size_t n) {
    Widths found;
    const size_t widest = std::min(kMaxWidth, n / 8);
    if (widest < 16) return found;
    const size_t look = std::min<size_t>(n - widest, 65536);
    s += (n - widest - look) / 2;
    std::vector<size_t> miss(widest);  // miss[w - 1] is for width w
    for (size_t w = 1; w <= widest; w++) miss[w - 1] = strangers(s, look, w);
    std::vector<size_t> sorted(miss);
    std::nth_element(sorted.begin(), sorted.begin() + ptrdiff_t(widest / 2), sorted.end());
    const size_t usual = sorted[widest / 2];
    auto least = std::min_element(miss.begin(), miss.end());
    if (*least * 10 >= usual * 8) return found;
    found.best = size_t(least - miss.begin()) + 1;
    const size_t halfway = *least + (usual - *least) / 2;
    do found.shortest++;
    while (found.best % found.shortest != 0 || miss[found.shortest - 1] > halfway);
    return found;
}

// Text has almost no control characters. Programs and packed numbers do.
inline bool looks_binary(const uint8_t* s, size_t n) {
    size_t odd = 0;
    for (size_t i = 0; i < n; i++) odd += s[i] < 32 && (s[i] < 9 || s[i] > 13);
    return odd > n / 32;
}

// The best shape for a block. cost(s, n, shape) gives a packed size. It is
// asked about samples, one from each half, since a file can hold more than one
// kind of thing. A shape has to save 2 percent of the sample to be used.
template <class Cost>
Shape find_shape(const uint8_t* s, size_t n, Cost cost) {
    Shape best;
    const size_t half = n / 2, sample = std::min<size_t>(half, 32768);
    const uint8_t* at[2] = {s + (half - sample) / 2, s + half + (half - sample) / 2};
    const Widths widths = find_widths(s, n);
    const bool lines = looks_sorted(at[0], sample) || looks_sorted(at[1], sample);
    const bool binary = looks_binary(at[0], sample) || looks_binary(at[1], sample);
    if (widths.best == 0 && !lines && !binary) return best;
    auto try_shape = [&](Shape shape) { return cost(at[0], sample, shape) + cost(at[1], sample, shape); };
    size_t least = try_shape(best);
    least -= least / 50;
    auto consider = [&](Shape::Kind kind, size_t w) {
        Shape shape;
        shape.kind = kind;
        shape.width = w;
        const size_t size = try_shape(shape);
        if (size >= least) return;
        least = size;
        best = shape;
    };
    if (lines) consider(Shape::kLines, 0);
    if (widths.best) {
        for (size_t w : {widths.shortest, widths.best}) {
            consider(Shape::kColumns, w);
            consider(Shape::kSteps, w);
            if (widths.best == widths.shortest) break;
        }
        // Numbers often look alike every 4 bytes and pack best as pairs.
        if (widths.shortest % 2 == 0) consider(Shape::kColumns, widths.shortest / 2);
    }
    // The numbers in a list have one width until they gain a digit, and a sample
    // cannot tell. It is rare for both to look good, so then try them in full.
    if (lines && best.width > 0) {
        Shape listed;
        listed.kind = Shape::kLines;
        if (cost(s, n, listed) < cost(s, n, best)) best = listed;
    }
    if (!binary || best.kind != Shape::kPlain) return best;

    // Would it do better unsorted? That takes several times as long, so it has
    // to save 5 percent, and its model learns slowly, so it needs a longer look:
    // all of a small block, or 64 KiB from each half and a point of leeway.
    const bool all = n <= 131072;
    const size_t look = all ? n : 65536;
    auto longer = [&](Shape shape) {
        if (all) return cost(s, n, shape);
        return cost(s + (half - look) / 2, look, shape) + cost(s + half + (half - look) / 2, look, shape);
    };
    least = longer(best);
    least -= least / (all ? 20 : 25);
    const bool x86 = looks_x86(s, n), arm = looks_arm(s, n);
    for (Shape::Kind kind : {Shape::kX86, Shape::kArm, Shape::kDirect}) {
        if (kind == Shape::kX86 ? !x86 : kind == Shape::kArm ? !arm : x86 || arm) continue;
        Shape shape;
        shape.kind = kind;
        const size_t size = longer(shape);
        if (size >= least) continue;
        least = size;
        best = shape;
    }
    return best;
}

}  // namespace pith
