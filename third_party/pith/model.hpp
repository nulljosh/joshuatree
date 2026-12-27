// The middle-out model: the order bytes are written in, and how each one is
// predicted from the bytes written just before it.
//
// Everything here is integer arithmetic, so a file packed on one machine
// unpacks the same on any other.
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <new>
#include <stdexcept>
#include <vector>

namespace pith {

// ---- probabilities -------------------------------------------------------

// squash turns a score (log odds, 256 per unit) into a 16-bit probability.
// kSquash holds the curve every quarter unit from -12 to +12.
static constexpr int kSquash[97] = {0, 1, 1, 1, 1, 1, 2, 2, 3, 4, 5, 6, 8, 10, 13, 17, 22, 28, 36, 47, 60, 77, 98, 126, 162, 208, 267, 342, 439, 562, 720, 922, 1179, 1506, 1921, 2446, 3108, 3938, 4971, 6249, 7812, 9702, 11955, 14595, 17625, 21025, 24743, 28693, 32768, 36843, 40793, 44511, 47911, 50941, 53581, 55834, 57724, 59287, 60565, 61598, 62428, 63090, 63615, 64030, 64357, 64614, 64816, 64974, 65097, 65194, 65269, 65328, 65374, 65410, 65438, 65459, 65476, 65489, 65500, 65508, 65514, 65519, 65523, 65526, 65528, 65530, 65531, 65532, 65533, 65534, 65534, 65535, 65535, 65535, 65535, 65535, 65535};

constexpr int squash(int x) {
    if (x > 3071) x = 3071;
    if (x < -3071) x = -3071;
    x += 3072;
    int i = x >> 6, w = x & 63;
    int p = (kSquash[i] * (64 - w) + kSquash[i + 1] * w + 32) >> 6;
    return p < 32 ? 32 : p > 65503 ? 65503 : p;
}

// stretch is the inverse of squash, looked up by the top 12 bits. The table is
// built by the compiler, so it is ready before any code runs.
struct StretchTable {
    int16_t t[4096];
    int rate[32];
    constexpr StretchTable() : t(), rate() {
        int next = 0;
        for (int x = -3071; x <= 3071; x++) {
            int v = squash(x) >> 4;
            for (int i = next; i <= v; i++) t[i] = int16_t(x);
            next = v + 1;
        }
        for (int i = next; i < 4096; i++) t[i] = 3071;
        for (int i = 0; i < 32; i++) rate[i] = 131072 / (2 * i + 3);
    }
};
static constexpr StretchTable kTables;
inline int stretch(int p) { return kTables.t[p >> 4]; }

// One adaptive yes/no estimate, held at two speeds. The slow one settles as it
// sees more, the fast one keeps up with change, and their average is used.
// All zero bytes mean even odds and never seen, so a table of these needs no
// setting up. An estimate that has moved must keep a count of 1 or more: the
// first step is so big that it only fits in 32 bits from even odds.
struct Prob {
    uint16_t slow;  // the probability of a 1, with the top bit flipped
    uint16_t fast;  // the same in the top 11 bits, times seen (up to 31) below
    int p() const { return ((slow ^ 0x8000) + ((fast ^ 0x8000) & 0xFFE0) + 16) >> 1; }
    void update(int bit) {
        int n = fast & 31, target = bit ? 65535 : 0;
        int a = slow ^ 0x8000, b = ((fast ^ 0x8000) & 0xFFE0) | 16;
        a += ((target - a) * kTables.rate[n < 28 ? n : 28]) >> 16;
        b += ((target - b) * kTables.rate[n < 4 ? n : 4]) >> 16;
        a = a < 32 ? 32 : a > 65503 ? 65503 : a;
        b = b < 32 ? 32 : b > 65503 ? 65503 : b;
        slow = uint16_t(a ^ 0x8000);
        fast = uint16_t(((b ^ 0x8000) & 0xFFE0) | (n < 31 ? n + 1 : 31));
    }
};

// A zeroed array straight from the system. Pages that are never touched
// cost nothing, which matters for the big hashed tables on small files.
template <class T>
struct Table {
    void* raw = nullptr;
    T* at = nullptr;
    Table() {}
    Table(const Table&) = delete;
    Table& operator=(const Table&) = delete;
    ~Table() { free(raw); }
    void resize(size_t count) {
        free(raw);
        raw = calloc(count * sizeof(T) + 64, 1);
        if (!raw) throw std::bad_alloc();
        at = reinterpret_cast<T*>((reinterpret_cast<uintptr_t>(raw) + 63) & ~uintptr_t(63));
    }
    T& operator[](size_t i) { return at[i]; }
};

// Sixteen estimates that share one cache line: the 15 nodes of a 4-bit tree.
struct Bucket {
    Prob p[16];
};

// Blends N estimates into one, and learns which to trust. A smaller kRate
// learns faster. Every weight begins at kStart, where 65536 is 1.
template <int N, int kRate, int kStart>
struct Mixer {
    std::vector<int32_t> weights;
    Prob* src[N];
    int x[N];
    int pr = 32768;
    int32_t* w = nullptr;
    explicit Mixer(int sets) : weights(size_t(N) * sets, kStart) {}
    void set(int i, Prob* p) {
        src[i] = p;
        x[i] = stretch(p->p());
    }
    int mix(int which) {
        w = &weights[size_t(which) * N];
        int64_t dot = 0;
        for (int i = 0; i < N; i++) dot += int64_t(w[i]) * x[i];
        pr = squash(int(dot >> 16));
        return pr;
    }
    // Move the weights toward the inputs that were right.
    void learn(int bit) {
        const int err = (bit << 16) - pr;
        for (int i = 0; i < N; i++) {
            w[i] += (x[i] * err) >> kRate;
            src[i]->update(bit);
        }
    }
};

// The last word on a probability: how often answers given with this much
// confidence, in this context, turned out right.
struct Corrector {
    std::vector<uint16_t> t;
    size_t at = 0;
    explicit Corrector(size_t contexts) : t(contexts * 33) {
        for (size_t i = 0; i < t.size(); i++) t[i] = uint16_t(squash((int(i % 33) - 16) * 192));
    }
    int refine(int p, size_t context) {
        int s = stretch(p) + 3072, i = s / 192, w = s % 192;
        uint16_t* row = &t[context * 33 + size_t(i)];
        at = context * 33 + size_t(i) + (w >= 96);
        int q = (row[0] * (192 - w) + row[1] * w) / 192;
        q = (p + q) >> 1;
        return q < 32 ? 32 : q > 65503 ? 65503 : q;
    }
    void learn(int bit) { t[at] = uint16_t(t[at] + (((bit ? 65535 : 0) - t[at]) >> 6)); }
};

// ---- the model -----------------------------------------------------------

const int kClose = 8;    // how many of the bytes just written are compared one by one
const int kFar = 16;     // and how many behind those are counted
const int kWindow = 64;  // how many are counted when a byte is spelled out

// Counts up to 64 on a scale of 0 to 14, finer at the small end.
constexpr uint8_t count_step(int n) {
    return uint8_t(n < 7 ? n : n < 8 ? 6 : n < 10 ? 7 : n < 13 ? 8 : n < 17 ? 9 : n < 23 ? 10 : n < 31 ? 11 : n < 47 ? 12 : n < 63 ? 13 : 14);
}
struct CountSteps {
    uint8_t t[kWindow + 1];
    constexpr CountSteps() : t() {
        for (int i = 0; i <= kWindow; i++) t[i] = count_step(i);
    }
};
static constexpr CountSteps kSteps;

// Lets another thread watch the work and call it off. The unit is a quarter
// of an input byte: one for the sort, three for the model.
struct Progress {
    std::atomic<uint64_t> done{0};
    std::atomic<bool> stop{false};
    void add(uint64_t n) {
        done += n;
        if (stop) throw std::runtime_error("stopped");
    }
};

inline int ones_in(uint64_t v) {
    v -= v >> 1 & 0x5555555555555555u;
    v = (v & 0x3333333333333333u) + (v >> 2 & 0x3333333333333333u);
    return int(((v + (v >> 4)) & 0x0F0F0F0F0F0F0F0Fu) * 0x0101010101010101u >> 56);
}

// The place of the lowest set bit. v must not be 0.
inline int lowest(uint64_t v) { return ones_in((v & (0 - v)) - 1); }

struct Model {
    int hash_bits;
    // The last kWindow bytes, taken apart: bit i of plane[b] is bit b of the
    // byte i + 1 back. Questions about all of them take a few operations.
    uint64_t plane[8] = {};
    // the guess: is this byte the same as the last one?
    Table<Prob> g_mask, g_value, g_pair, g_count;
    // spelling it out, one bit at a time
    Table<Bucket> l_plain, l_first, l_second, l_skip;
    Table<Prob> l_ruled, l_window, l_recent;
    Mixer<4, 17, 20000> guess_mix;
    Mixer<7, 16, 13000> literal_mix;
    Corrector guess_fix, literal_fix;

    explicit Model(size_t n) : guess_mix(kClose + 1), literal_mix(16), guess_fix(9 * 17), literal_fix(256) {
        hash_bits = 12;  // buckets in the hashed table, as a power of two
        while (hash_bits < 18 && (size_t(16) << hash_bits) < n * 2) hash_bits++;
        g_mask.resize(256);
        g_value.resize(256 * 6);
        g_pair.resize(65536);
        g_count.resize(9 * 17);
        l_plain.resize(17);
        l_first.resize(256 * 17);
        l_second.resize(256 * 17);
        l_skip.resize(size_t(1) << hash_bits);
        l_ruled.resize(8 * 3);
        l_window.resize(8 * 256);
        l_recent.resize(8 * 256);
    }

    // The bucket for a context and, for the low half of a byte, the high half.
    Prob* hashed(Table<Bucket>& t, uint32_t h, int half) {
        h = (h + uint32_t(half) * 0x9E3779B1u) * 0x85EBCA6Bu;
        return t[h >> (32 - hash_bits)].p;
    }

    // Of the bytes marked in `alike`, the nearest three: which way each went
    // at this bit, and how far back the first is.
    static size_t recent(uint64_t alike, uint64_t went) {
        int found = 0, ways = 0, back = 0;
        for (; alike && found < 3; found++, alike &= alike - 1) {
            const int at = lowest(alike);
            if (found == 0) back = at < 3 ? at : at < 5 ? 3 : at < 9 ? 4 : at < 17 ? 5 : at < 33 ? 6 : 7;
            ways |= int(went >> at & 1) << found;
        }
        return size_t((found * 8 + ways) * 8 + back);
    }

    // Write or read a byte, knowing the ones before it. When reading, sym is
    // ignored.
    template <class Coder>
    int symbol(Coder& c, int sym, int last, int second, int third) {
        // Step 1: is it the same as the last byte?
        uint64_t same = ~uint64_t(0);  // the bytes in the window that equal the last
        for (int b = 0; b < 8; b++) same &= last >> b & 1 ? plane[b] : ~plane[b];
        const size_t mask = size_t(same & 0xFF);  // kClose of them
        const size_t near = size_t(ones_in(mask)), far = size_t(ones_in(same >> kClose & ((1 << kFar) - 1)));
        const size_t shape = second == last ? (third == last ? 0 : 2) : third == last ? 3 : third == second ? 4 : 5;
        const size_t count = near * (kFar + 1) + far;
        const int run = lowest(~same | 1 << kClose);  // how many in a row, up to kClose
        guess_mix.set(0, &g_mask[mask]);
        guess_mix.set(1, &g_value[size_t(last) * 6 + shape]);
        guess_mix.set(2, &g_pair[size_t(last) * 256 + size_t(second)]);
        guess_mix.set(3, &g_count[count]);
        int hit = c.code(sym == last, guess_fix.refine(guess_mix.mix(run), count));
        guess_mix.learn(hit);
        guess_fix.learn(hit);
        if (hit) return last;

        // Step 2: spell it out, top bit first.
        uint32_t h_skip = (uint32_t(last) << 8 | uint32_t(third)) * 2246822519u + 12345;
        int node = 1;  // a 1, then the bits so far
        uint64_t alike = ~uint64_t(0);  // the bytes in the window that begin with those bits
        int alikes = kWindow;
        for (int half = 0; half < 2; half++) {
            int which = half ? node - 15 : 0;  // 0 for the high four bits, then one tree per high half
            Prob* tree[4] = {l_plain[size_t(which)].p,
                             l_first[size_t(last * 17 + which)].p,
                             l_second[size_t(second * 17 + which)].p,
                             hashed(l_skip, h_skip, which)};
            int leaf = 1;
            for (int i = 3; i >= 0; i--) {
                const int shift = half ? i : i + 4;
                // The last byte is ruled out. Which way does it lie from here?
                int ruled = ((last | 256) >> (shift + 1)) == node ? 1 + ((last >> shift) & 1) : 0;
                int bit;
                if (shift == 0 && ruled) {
                    bit = ruled == 1;  // only two values were left, and one is ruled out
                } else {
                    // How many of the bytes alike so far went on with a 1, and with a 0?
                    const int ones = ones_in(alike & plane[shift]), zeros = alikes - ones;
                    for (int k = 0; k < 4; k++) literal_mix.set(k, &tree[k][leaf]);
                    literal_mix.set(4, &l_ruled[size_t(shift * 3 + ruled)]);
                    literal_mix.set(5, &l_window[size_t(shift * 256 + kSteps.t[ones] * 16 + kSteps.t[zeros])]);
                    literal_mix.set(6, &l_recent[size_t(shift) * 256 + recent(alike, plane[shift])]);
                    int p = literal_mix.mix((ruled ? 8 : 0) + shift);
                    bit = c.code((sym >> shift) & 1, literal_fix.refine(p, size_t(node)));
                    literal_mix.learn(bit);
                    literal_fix.learn(bit);
                    alike &= bit ? plane[shift] : ~plane[shift];
                    alikes = bit ? ones : zeros;
                }
                leaf = leaf * 2 + bit;
                node = node * 2 + bit;
            }
        }
        return node - 256;
    }

    // Write or read count bytes, the first at b and each next one step (1 or
    // -1) further on, as if there were zeros before the first.
    template <class Coder>
    void walk(Coder& c, uint8_t* b, ptrdiff_t step, size_t count, Progress* progress = nullptr) {
        int last = 0, second = 0, third = 0;
        for (size_t i = 0; i < count; i++) {
            uint8_t& byte = b[ptrdiff_t(i) * step];
            const int now = symbol(c, byte, last, second, third);
            byte = uint8_t(now);
            third = second, second = last, last = now;
            for (int k = 0; k < 8; k++) plane[k] = plane[k] << 1 | (now >> k & 1);
            if (progress && (i % 8192 == 8191 || i + 1 == count)) progress->add(3 * (i % 8192 + 1));
        }
    }
};

}  // namespace pith
