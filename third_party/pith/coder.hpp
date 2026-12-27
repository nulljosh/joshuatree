// Binary arithmetic coder. Each call writes or reads one yes/no answer that
// costs about log2(1/p) bits, where p is how likely the model said it was.
#pragma once
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace pith {

// Probabilities are 16-bit: p1 is the chance of a 1, out of 65536.
struct Encoder {
    std::vector<uint8_t>& out;
    uint64_t low = 0;
    uint32_t range = 0xFFFFFFFFu;
    uint8_t cache = 0;
    uint64_t pending = 1;
    explicit Encoder(std::vector<uint8_t>& o) : out(o) {}

    int code(int bit, uint32_t p1) {
        uint32_t bound = uint32_t((uint64_t(range) * p1) >> 16);
        if (bit) {
            range = bound;
        } else {
            low += bound;
            range -= bound;
        }
        while (range < (uint32_t(1) << 24)) {
            range <<= 8;
            shift();
        }
        return bit;
    }
    void finish() {
        for (int i = 0; i < 5; i++) shift();
    }

   private:
    void shift() {
        if (uint32_t(low) < 0xFF000000u || (low >> 32) != 0) {
            uint8_t carry = uint8_t(low >> 32);
            uint8_t b = cache;
            do {
                out.push_back(uint8_t(b + carry));
                b = 0xFF;
            } while (--pending != 0);
            cache = uint8_t(low >> 24);
        }
        pending++;
        low = (low & 0x00FFFFFFu) << 8;
    }
};

struct Decoder {
    const uint8_t* p;
    const uint8_t* end;
    uint32_t range = 0xFFFFFFFFu;
    uint32_t value = 0;
    Decoder(const uint8_t* b, const uint8_t* e) : p(b), end(e) {
        for (int i = 0; i < 5; i++) value = (value << 8) | next();
    }
    int code(int, uint32_t p1) {
        uint32_t bound = uint32_t((uint64_t(range) * p1) >> 16);
        int bit;
        if (value < bound) {
            range = bound;
            bit = 1;
        } else {
            value -= bound;
            range -= bound;
            bit = 0;
        }
        while (range < (uint32_t(1) << 24)) {
            range <<= 8;
            value = (value << 8) | next();
        }
        return bit;
    }
    // The coder writes exactly the bytes it will read, so a good block ends here.
    bool done() const { return p == end; }

   private:
    uint8_t next() {
        if (p >= end) throw std::runtime_error("corrupt block");
        return *p++;
    }
};

}  // namespace pith
