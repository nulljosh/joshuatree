// Compiled programs. A call says how far away its target is, so two calls to
// one function hold different bytes. Turning distances into places makes them
// the same, and the sort can bring them together. The change can be undone
// exactly, and does no harm but a little size if the bytes were not code.
#pragma once
#include <cstddef>
#include <cstdint>

namespace pith {

// x86: E8 (call) or E9 (jump), then a 32-bit distance, low byte first. Only
// distances under 16 MiB are touched, and they stay under it, wrapping round.
// Their top byte is 00 or FF. It keeps its place, so the way back finds the
// same calls. The three bytes under it are turned round, high byte first.
inline bool x86_call(const uint8_t* p) { return (p[0] & 0xFE) == 0xE8; }

inline void x86_calls(uint8_t* s, size_t n, bool undo) {
    for (size_t i = 0; i + 5 <= n; i++) {
        if (!x86_call(s + i)) continue;
        uint8_t* p = s + i + 1;
        i += 4;  // whether or not it is a call, so no two can overlap
        if (p[3] != 0 && p[3] != 0xFF) continue;
        const uint32_t here = uint32_t(i + 1), sign = p[3] ? 0x1000000 : 0;
        uint32_t v = undo ? uint32_t(p[0]) << 16 | uint32_t(p[1]) << 8 | p[2]
                          : uint32_t(p[2]) << 16 | uint32_t(p[1]) << 8 | p[0];
        v = undo ? (v | sign) - here : (v | sign) + here;
        for (int k = 0; k < 3; k++) p[k] = uint8_t(v >> (undo ? 8 * k : 16 - 8 * k));
        p[3] = v & 0x1000000 ? 0xFF : 0;
    }
}

// 64-bit ARM: every instruction is 4 bytes, and BL holds a 26-bit distance
// counted in instructions.
inline uint32_t arm_word(const uint8_t* p) {
    return uint32_t(p[3]) << 24 | uint32_t(p[2]) << 16 | uint32_t(p[1]) << 8 | p[0];
}
inline bool arm_call(uint32_t v) { return v >> 26 == 0x25; }

inline void arm_calls(uint8_t* s, size_t n, bool undo) {
    for (size_t i = 0; i + 4 <= n; i += 4) {
        uint32_t v = arm_word(s + i);
        if (!arm_call(v)) continue;
        const uint32_t here = uint32_t(i / 4);
        v = 0x94000000 | ((undo ? v - here : v + here) & 0x3FFFFFF);
        for (int k = 0; k < 4; k++) s[i + size_t(k)] = uint8_t(v >> (8 * k));
    }
}

// Whether the bytes hold many calls that land inside the block, as code does
// and nothing else is likely to.
inline bool looks_x86(const uint8_t* s, size_t n) {
    size_t calls = 0;
    for (size_t i = 0; i + 5 <= n; i++)
        if (x86_call(s + i)) {
            const int64_t to = int64_t(i) + 5 + int32_t(arm_word(s + i + 1));
            calls += to >= 0 && to < int64_t(n);
        }
    return calls > 16 && calls > n / 1024;
}
inline bool looks_arm(const uint8_t* s, size_t n) {
    size_t calls = 0;
    for (size_t i = 0; i + 4 <= n; i += 4) {
        const uint32_t v = arm_word(s + i);
        if (!arm_call(v)) continue;
        const int64_t to = int64_t(i / 4) + (int32_t(v << 6) >> 6);
        calls += to >= 0 && to < int64_t(n / 4);
    }
    return calls > 16 && calls > n / 1024;
}

}  // namespace pith
