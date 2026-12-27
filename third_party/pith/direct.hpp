// The model for programs and other binary files.
//
// A sort throws away where a byte was, and in a program that matters: what an
// instruction means depends on the bytes just before it. So these blocks are
// not sorted. The two walks still start in the middle and move outward, but
// each byte is guessed from the ones written before it in the file itself.
//
// Integer arithmetic only, like the rest.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "model.hpp"

namespace pith {

struct DirectModel {
    static const int kHashed = 6;            // contexts looked up by hash
    static const int kInputs = kHashed + 2;  // and the last byte, and the match
    static const int kMaxBits = 17;
    static const int kMatchBits = 18;
    static const int32_t kMostWeight = 1 << 20;
    static const int kLongest = 400;  // a match is not followed back further than this

    int bits = 10;  // buckets for each context, as a power of two
    Table<Bucket> seen[kHashed];
    Table<Prob> after_last, after_match;
    // Two sets of weights for the blend, 65536 being 1: one picked by the bits so
    // far and how far to trust the match, one by the byte before the last.
    std::vector<int32_t> by_node, by_second;
    Corrector fix;
    std::vector<uint32_t> places;  // where each run of five bytes was last seen, plus 1
    size_t match = 0;              // the byte that followed it that time
    int length = 0;                // how many bytes before that agree

    explicit DirectModel(size_t n)
        : by_node(256 * 4 * kInputs, 14000), by_second(256 * 8 * kInputs, 14000), fix(256 * 4), places(size_t(1) << kMatchBits) {
        while (bits < kMaxBits && (size_t(4) << bits) < n * 2) bits++;
        for (Table<Bucket>& t : seen) t.resize(size_t(1) << bits);
        after_last.resize(65536);
        after_match.resize(64);
    }

    static int blend(const int32_t* w, const int* x) {
        int32_t sum = 0;
        for (int k = 0; k < kInputs; k++) sum += (w[k] >> 4) * x[k];
        return squash(sum >> 12);
    }
    // Move the weights toward the inputs that were right. They stay under 16
    // so that blend fits in 32 bits.
    static void lean(int32_t* w, const int* x, int err) {
        for (int k = 0; k < kInputs; k++) {
            const int32_t to = w[k] + ((x[k] * err) >> 14);
            w[k] = to < -kMostWeight ? -kMostWeight : to > kMostWeight ? kMostWeight : to;
        }
    }

    // The 15 estimates for a context. A bucket's first slot has no estimate to
    // hold, so it keeps a check that the bucket belongs to this context. If
    // neither of two buckets does, the one used less is cleared and taken.
    Prob* bucket(int which, uint32_t h) {
        const size_t i = (h * 0x9E3779B1u) >> (32 - bits);
        const uint16_t check = uint16_t(h | 1);
        Prob* a = seen[which][i].p;
        if (a->slow == check) return a;
        Prob* b = seen[which][i ^ 1].p;
        if (b->slow == check) return b;
        if ((b[1].fast & 31) < (a[1].fast & 31)) a = b;
        else b[1].fast = uint16_t((b[1].fast & ~31) | (((b[1].fast & 31) + 1) >> 1));  // its turn is nearer, but never 0
        memset(static_cast<void*>(a), 0, sizeof(Bucket));
        a->slow = check;
        return a;
    }

    // Write or read count bytes, the first at b and each next one step (1 or
    // -1) further on.
    template <class Coder>
    void walk(Coder& c, uint8_t* b, ptrdiff_t step, size_t count, Progress* progress = nullptr) {
        uint64_t past = 0;  // the last eight bytes, the newest lowest
        for (size_t i = 0; i < count; i++) {
            uint8_t& byte = b[ptrdiff_t(i) * step];
            const int now = symbol(c, byte, past, i, length ? b[ptrdiff_t(match) * step] : -1);
            byte = uint8_t(now);
            past = past << 8 | uint64_t(now);
            follow(b, step, i + 1, past);
            if (progress && (i % 8192 == 8191 || i + 1 == count)) progress->add(3 * (i % 8192 + 1));
        }
    }

    // Keep the match going, or look for one. n bytes are written.
    void follow(const uint8_t* b, ptrdiff_t step, size_t n, uint64_t past) {
        if (length && b[ptrdiff_t(match) * step] == uint8_t(past)) length++, match++;
        else length = 0;
        if (n < 5) return;
        const uint32_t h = (uint32_t(past) + uint32_t(past >> 32 & 255) * 0x1000193u) * 0x9E3779B1u;
        uint32_t& place = places[h >> (32 - kMatchBits)];
        if (!length && place) {
            match = place;
            while (length < kLongest && size_t(length) < match &&
                   b[ptrdiff_t(match - 1 - size_t(length)) * step] == b[ptrdiff_t(n - 1 - size_t(length)) * step])
                length++;
        }
        place = uint32_t(n);
    }

    // When reading, sym is ignored. likely is the byte the match points at, or
    // -1 for none.
    template <class Coder>
    int symbol(Coder& c, int sym, uint64_t past, size_t at, int likely) {
        const uint32_t last4 = uint32_t(past), last = last4 & 255, second = last4 >> 8 & 255, place = uint32_t(at & 3);
        uint32_t h[kHashed] = {
            last4 & 0xFFFF,
            last4,
            last4 >> 8 & 0xFFFF,
            last | place << 8 | (last4 >> 24) << 16,
            last4 >> 24 | uint32_t(past >> 56) << 8 | place << 16,
            (last4 & 0xF0F0F0F0u) * 7 + (uint32_t(past >> 32) & 0xF0),
        };
        for (int k = 0; k < kHashed; k++) h[k] = (h[k] + uint32_t(k) * 0x3C6EF372u) * 0x9E3779B1u;
        const int reach = length < 16 ? length : length < 32 ? 16 + (length - 16) / 4 : length < kLongest ? 20 + length / 40 : 31;
        const int trusted = length < 8 ? 1 : length < 24 ? 2 : 3;
        int node = 1;  // a 1, then the bits so far
        Prob unsure{};
        for (int half = 0; half < 2; half++) {
            Prob* tree[kHashed];
            uint32_t mixed[kHashed];
            for (int k = 0; k < kHashed; k++) {
                uint32_t m = (h[k] + uint32_t(half ? node : 0) * 0xD6E8FEB9u) * 0x85EBCA6Bu;
                mixed[k] = m ^= m >> 15;
                // All six are on their way from memory before the first is used.
                __builtin_prefetch(&seen[k][(m * 0x9E3779B1u) >> (32 - bits)]);
            }
            for (int k = 0; k < kHashed; k++) tree[k] = bucket(k, mixed[k]);
            int leaf = 1;
            for (int i = 3; i >= 0; i--) {
                const int shift = half ? i : i + 4;
                const bool matching = likely >= 0 && ((likely | 256) >> (shift + 1)) == node;
                Prob* from[kInputs];
                for (int k = 0; k < kHashed; k++) from[k] = &tree[k][leaf];
                from[kHashed] = &after_last[last * 256 + size_t(node)];
                unsure = Prob{};
                from[kHashed + 1] = matching ? &after_match[size_t(reach * 2 + (likely >> shift & 1))] : &unsure;
                int x[kInputs];
                for (int k = 0; k < kInputs; k++) x[k] = stretch(from[k]->p());

                const int trust = matching ? trusted : 0;
                int32_t* w1 = &by_node[size_t(node + 256 * trust) * kInputs];
                int32_t* w2 = &by_second[(second * 8 + size_t(shift)) * kInputs];
                const int p1 = blend(w1, x), p2 = blend(w2, x);
                const int p = squash((stretch(p1) + stretch(p2)) / 2);
                const int bit = c.code(sym >> shift & 1, fix.refine(p, size_t(node + 256 * trust)));
                lean(w1, x, (bit << 16) - p1);
                lean(w2, x, (bit << 16) - p2);
                for (int k = 0; k < kInputs; k++) from[k]->update(bit);
                fix.learn(bit);
                leaf = leaf * 2 + bit;
                node = node * 2 + bit;
            }
        }
        return node - 256;
    }
};

}  // namespace pith
