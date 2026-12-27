// The pith container and block codec.
//
// File:  "PITH" version, then blocks, then an end mark with a CRC-32 of
//        the whole input, so a block missing at the end shows.
// Block: type (1 packed, 2 stored), raw length, for packed blocks the payload
//        length, a CRC-32 of all the input up to the end of this block, and
//        the payload. So each block can be checked before it is let out, and
//        a block that is missing or out of place does not fit the next one.
// Payload: what was done to the block first (0 for nothing), the sort index if
//        it was sorted, the size of the first walk, then the two walks,
//        arithmetic coded: middle to end, and middle back to start. Neither
//        needs the other, so both can run at once.
#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <exception>
#include <stdexcept>
#include <system_error>
#include <thread>
#include <vector>

#include "bwt.hpp"
#include "coder.hpp"
#include "deep.hpp"
#include "direct.hpp"
#include "model.hpp"
#include "records.hpp"

// A web page and Joshua Tree give a program one thread.
#if defined(__wasm__) && !defined(PITH_ONE_THREAD)
#define PITH_ONE_THREAD
#endif

namespace pith {

const uint8_t kVersion = 11;       // release 10, frozen: see tests/frozen
const uint8_t kSmallVersion = 12;  // the same, and blocks may be deep: release 11
inline bool known_version(uint8_t v) { return v == kVersion || v == kSmallVersion; }
const size_t kMaxBlock = size_t(64) << 20;
const size_t kDefaultBlock = size_t(16) << 20;
const size_t kInHand = size_t(32) << 20;  // input being worked on at once, unless one block is bigger
const size_t kDeepWeight = size_t(16) << 20;  // a deep block counts as this much or more: its model takes 340 MB

struct CrcTable {
    uint32_t t[256];
    constexpr CrcTable() : t() {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
    }
};
static constexpr CrcTable kCrc;

// Pass the last result back in as `crc` to carry on over more data.
inline uint32_t crc32(const uint8_t* p, size_t n, uint32_t crc = 0) {
    uint32_t c = ~crc;
    for (size_t i = 0; i < n; i++) c = kCrc.t[(c ^ p[i]) & 0xFF] ^ (c >> 8);
    return ~c;
}

inline void put_u32(std::vector<uint8_t>& o, uint32_t v) {
    for (int i = 0; i < 4; i++) o.push_back(uint8_t(v >> (8 * i)));
}

inline void put_varint(std::vector<uint8_t>& o, uint32_t v) {
    while (v >= 0x80) {
        o.push_back(uint8_t(v) | 0x80);
        v >>= 7;
    }
    o.push_back(uint8_t(v));
}

struct Cursor {
    const uint8_t* p;
    const uint8_t* end;
    uint8_t byte() {
        if (p >= end) throw std::runtime_error("truncated input");
        return *p++;
    }
    uint32_t u32() {
        uint32_t v = 0;
        for (int i = 0; i < 4; i++) v |= uint32_t(byte()) << (8 * i);
        return v;
    }
    uint32_t varint() {
        uint32_t v = 0;
        for (int shift = 0; shift < 35; shift += 7) {
            uint8_t b = byte();
            v |= uint32_t(b & 0x7F) << shift;
            if (!(b & 0x80)) return v;
        }
        throw std::runtime_error("corrupt block");
    }
};

// How many threads to use. 0 asks for one per core.
inline size_t thread_count(int threads) {
#if defined(PITH_ONE_THREAD)
    return threads > 0 ? size_t(threads) : 1;
#else
    return threads > 0 ? size_t(threads) : std::max(1u, std::thread::hardware_concurrency());
#endif
}

// How many blocks to work on at once. Big blocks need a lot of memory each, so
// at most 32 MiB of input is in hand at a time, or one block if that is more.
inline size_t worker_count(int threads, size_t block, size_t jobs) {
    return std::max<size_t>(1, std::min({thread_count(threads), jobs, std::max<size_t>(1, kInHand / block)}));
}

// Threads that no block is using. A block takes one, if there is one, to run
// its two walks side by side.
struct Spare {
    std::atomic<int> free;
    explicit Spare(size_t n) : free(int(std::min<size_t>(n, 1024))) {}
    bool take() {
        int n = free;
        while (n > 0)
            if (free.compare_exchange_weak(n, n - 1)) return true;
        return false;
    }
    void give() { free++; }
};

// Run job(0) to job(count - 1) on several threads. If any of them throws, the
// first exception is thrown again here once every thread has stopped. A thread
// with nothing left to do goes to `spare`.
template <class Job>
void run_jobs(size_t count, size_t workers, Spare& spare, Job job) {
#if defined(PITH_ONE_THREAD)
    (void)workers;
    for (size_t i = 0; i < count; i++) job(i);
    spare.give();
#else
    std::atomic<size_t> next{0};
    std::vector<std::exception_ptr> errors(count);
    auto work = [&] {
        for (size_t i; (i = next++) < count;) {
            try {
                job(i);
            } catch (...) {
                errors[i] = std::current_exception();
                next = count;
            }
        }
        spare.give();
    };
    std::vector<std::thread> pool;
    for (size_t i = 1; i < std::min(workers, count); i++) {
        try {
            pool.emplace_back(work);
        } catch (const std::system_error&) {
            break;  // no more threads to be had: carry on with these
        }
    }
    work();
    for (std::thread& t : pool) t.join();
    for (std::exception_ptr& e : errors)
        if (e) std::rethrow_exception(e);
#endif
}

// Run job(0) and job(1), at the same time if a thread can be spared.
template <class Job>
void run_pair(Spare& spare, Job job) {
    const bool both = spare.take();
    Spare after(0);
    try {
        run_jobs(2, both ? 2 : 1, after, job);
    } catch (...) {
        if (both) spare.give();
        throw;
    }
    if (both) spare.give();
}

// The two walks, out from the middle, each with its own model and output.
template <class M>
void pack_walks(uint8_t* b, size_t n, std::vector<uint8_t> (&walk)[2], Spare& spare, Progress* progress) {
    const size_t mid = n / 2;
    run_pair(spare, [&](size_t i) {
        Encoder enc(walk[i]);
        M model(n - mid);
        if (i == 0) model.walk(enc, b + mid, 1, n - mid, progress);
        else model.walk(enc, b + mid - 1, -1, mid, progress);
        enc.finish();
    });
}

template <class M>
void unpack_walks(uint8_t* b, size_t n, const uint8_t* p, const uint8_t* cut, const uint8_t* end, Spare& spare,
                  Progress* progress) {
    const size_t mid = n / 2;
    run_pair(spare, [&](size_t i) {
        Decoder dec(i == 0 ? p : cut, i == 0 ? cut : end);
        M model(n - mid);
        if (i == 0) model.walk(dec, b + mid, 1, n - mid, progress);
        else model.walk(dec, b + mid - 1, -1, mid, progress);
        if (!dec.done()) throw std::runtime_error("corrupt block");
    });
}

inline std::vector<uint8_t> pack_shaped(const uint8_t* s, size_t n, Shape shape, Spare& spare,
                                        Progress* progress) {
    const size_t raw = n;
    std::vector<uint8_t> block;
    if (shape.kind != Shape::kPlain) block = arrange(s, n, shape);
    if (block.size() > n) shape = Shape();  // lines with nothing in common
    if (shape.kind != Shape::kPlain) s = block.data(), n = block.size();
    uint32_t primary = 0;
    if (shape.sorts()) block = bwt_forward(s, n, primary);
    if (progress) progress->add(raw + 3 * (raw - n));
    std::vector<uint8_t> walk[2];
    if (shape.sorts()) pack_walks<Model>(block.data(), n, walk, spare, progress);
    else pack_walks<DirectModel>(block.data(), n, walk, spare, progress);
    std::vector<uint8_t> out;
    put_varint(out, shape.code());
    if (shape.kind == Shape::kLines) put_varint(out, uint32_t(n));
    if (shape.sorts()) put_varint(out, primary);
    put_varint(out, uint32_t(walk[0].size()));
    for (const std::vector<uint8_t>& w : walk) out.insert(out.end(), w.begin(), w.end());
    return out;
}

const size_t kLeastDeepWidth = 5;  // narrower records are followed well enough without

// The surest guess costs 1/1376 of a bit, so a packed byte cannot stand for
// more than about 11,000 bytes. A block that says so is damaged.
const size_t kMostBytes = 12000;

// How much progress a byte is worth when packing the small way: 4 for the usual
// way, which is done first, and the rest for the deep model.
const uint64_t kSmallWork = 40;

// The small mode: one walk from the middle to the end and then from the start
// to the middle, with one model that learns from both. kind is what the block
// is: kPlain for text, a program, or kDirect for anything else. width is the
// size of its records, or 0.
inline std::vector<uint8_t> pack_deep(const uint8_t* s, size_t n, Shape::Kind kind, size_t width, Progress* progress) {
    const Shape shape{Shape::kDeep, size_t(kind)};
    std::vector<uint8_t> block = arrange(s, n, shape);
    std::rotate(block.begin(), block.begin() + ptrdiff_t(n / 2), block.end());
    std::vector<uint8_t> out;
    put_varint(out, shape.code());
    put_varint(out, uint32_t(width));
    Encoder enc(out);
    DeepModel(n, kind != Shape::kPlain, width).walk(enc, block.data(), n, progress, kSmallWork - 4);
    enc.finish();
    return out;
}

// usual is the same block packed the usual way, which knows a program when it
// sees one. If it has bytes that text does not, a sample decides.
inline std::vector<uint8_t> pack_small(const uint8_t* s, size_t n, const std::vector<uint8_t>& usual, Progress* progress) {
    if (usual[0] == Shape::kX86 || usual[0] == Shape::kArm) return pack_deep(s, n, Shape::Kind(usual[0]), 0, progress);
    if (!looks_binary(s, n)) return pack_deep(s, n, Shape::kPlain, 0, progress);
    size_t width = find_widths(s, n).best;
    if (width < kLeastDeepWidth) width = 0;
    const size_t look = std::min<size_t>(n, 131072);
    const uint8_t* at = s + (n - look) / 2;
    const bool text = pack_deep(at, look, Shape::kPlain, 0, nullptr).size() < pack_deep(at, look, Shape::kDirect, width, nullptr).size();
    return text ? pack_deep(s, n, Shape::kPlain, 0, progress) : pack_deep(s, n, Shape::kDirect, width, progress);
}

inline std::vector<uint8_t> pack_block(const uint8_t* s, size_t n, Spare& spare,
                                       Progress* progress = nullptr, bool small = false) {
    if (small) {
        std::vector<uint8_t> usual = pack_block(s, n, spare, progress);
        std::vector<uint8_t> deep = pack_small(s, n, usual, progress);
        return deep.size() < usual.size() && n / kMostBytes <= deep.size() ? deep : usual;
    }
    Shape shape = find_shape(s, n, [&](const uint8_t* part, size_t size, Shape as) {
        return pack_shaped(part, size, as, spare, nullptr).size();
    });
    std::vector<uint8_t> out = pack_shaped(s, n, shape, spare, progress);
    // A long line over and over can shrink past what a reader will believe.
    if (n / kMostBytes > out.size()) out = pack_shaped(s, n, Shape(), spare, nullptr);
    return out;
}

// Deep blocks belong in version 12 only, where the reader has counted their memory.
inline std::vector<uint8_t> unpack_block(const uint8_t* p, size_t len, size_t n, Spare& spare,
                                         Progress* progress = nullptr, bool deep = true) {
    Cursor in{p, p + len};
    Shape shape;
    if (!Shape::parse(in.varint(), shape)) throw std::runtime_error("corrupt block");
    if (shape.kind == Shape::kDeep && !deep) throw std::runtime_error("corrupt block");
    const size_t raw = n;
    if (shape.kind == Shape::kDeep) {
        const size_t width = in.varint();
        if (width != 0 && (width < kLeastDeepWidth || width > kMaxWidth || shape.width != Shape::kDirect))
            throw std::runtime_error("corrupt block");
        std::vector<uint8_t> out(n);
        Decoder dec(in.p, in.end);
        DeepModel(n, shape.width != Shape::kPlain, width).walk(dec, out.data(), n, progress);
        if (!dec.done()) throw std::runtime_error("corrupt block");
        std::rotate(out.begin(), out.begin() + ptrdiff_t(n - n / 2), out.end());
        return restore(std::move(out), shape, n);
    }
    if (shape.kind == Shape::kLines) n = in.varint();
    if (n == 0 || n > raw) throw std::runtime_error("corrupt block");
    const uint32_t primary = shape.sorts() ? in.varint() : 0;
    const size_t first = in.varint();
    if (first > size_t(in.end - in.p)) throw std::runtime_error("corrupt block");
    const uint8_t* cut = in.p + first;
    std::vector<uint8_t> out(n);
    if (shape.sorts()) {
        unpack_walks<Model>(out.data(), n, in.p, cut, in.end, spare, progress);
        out = bwt_inverse(out, primary);
    } else {
        unpack_walks<DirectModel>(out.data(), n, in.p, cut, in.end, spare, progress);
    }
    out = restore(std::move(out), shape, raw);
    if (progress) progress->add(raw + 3 * (raw - n));
    return out;
}

// Pack everything `read` has to give and hand the result to `write`, a few
// blocks at a time, so the input can be bigger than memory.
//   size_t read(uint8_t* to, size_t n)   fills all n, or less to end the block
//                                        here. 0 is the end of the input
//   void write(const uint8_t* from, size_t n)
// The output is the same whatever the number of threads. small asks for the
// smallest file, at about a tenth of the speed.
template <class Read, class Write>
void pack_stream(Read read, Write write, size_t block = kDefaultBlock, int threads = 0, Progress* progress = nullptr,
                 bool small = false) {
    if (block == 0 || block > kMaxBlock) throw std::runtime_error("bad block size");
    const size_t workers = worker_count(threads, small ? std::max(block, kDeepWeight) : block, size_t(-1));
    const uint8_t head[5] = {'P', 'I', 'T', 'H', small ? kSmallVersion : kVersion};
    write(head, sizeof head);
    uint32_t crc = 0;
    for (bool more = true; more;) {
        std::vector<std::vector<uint8_t>> raw, packed;
        std::vector<uint32_t> check;
        while (more && raw.size() < workers) {
            std::vector<uint8_t> b(block);
            const size_t got = read(b.data(), block);
            more = got > 0;
            if (!more) break;
            b.resize(got);
            crc = crc32(b.data(), got, crc);
            check.push_back(crc);
            raw.push_back(std::move(b));
        }
        if (raw.empty()) break;
        packed.resize(raw.size());
        Spare spare(thread_count(threads) - raw.size());
        run_jobs(raw.size(), workers, spare, [&](size_t i) { packed[i] = pack_block(raw[i].data(), raw[i].size(), spare, progress, small); });
        for (size_t i = 0; i < raw.size(); i++) {
            const bool shrank = packed[i].size() + 4 < raw[i].size();
            const std::vector<uint8_t>& body = shrank ? packed[i] : raw[i];
            std::vector<uint8_t> lead = {uint8_t(shrank ? 1 : 2)};
            put_u32(lead, uint32_t(raw[i].size()));
            if (shrank) put_u32(lead, uint32_t(body.size()));
            put_u32(lead, check[i]);
            write(lead.data(), lead.size());
            write(body.data(), body.size());
        }
    }
    std::vector<uint8_t> tail = {0};
    put_u32(tail, crc);
    write(tail.data(), tail.size());
}

// The start of a block: type, raw length, the length of what follows and the
// checksum so far.
struct BlockHead {
    uint8_t type = 0;  // 0 is the end mark
    size_t raw = 0, len = 0;
    uint32_t check = 0;
    template <class Read>
    static BlockHead from(Read read) {
        auto need = [&](uint8_t* to, size_t n) {
            if (read(to, n) != n) throw std::runtime_error("truncated input");
        };
        auto u32 = [&] {
            uint8_t b[4];
            need(b, 4);
            return uint32_t(b[0]) | uint32_t(b[1]) << 8 | uint32_t(b[2]) << 16 | uint32_t(b[3]) << 24;
        };
        BlockHead h;
        need(&h.type, 1);
        if (h.type == 0) {
            h.check = u32();
            return h;
        }
        if (h.type > 2) throw std::runtime_error("corrupt block");
        h.raw = u32();
        h.len = h.type == 1 ? u32() : h.raw;
        h.check = u32();
        // A packed block is always smaller than what it holds, though not
        // unbelievably so.
        if (h.raw == 0 || h.raw > kMaxBlock || h.len > h.raw || h.raw / kMostBytes > h.len)
            throw std::runtime_error("corrupt block");
        return h;
    }
};

// The way back. Every byte handed to write has been checked. If this throws,
// what was written is right but the rest is missing.
template <class Read, class Write>
void unpack_stream(Read read, Write write, int threads = 0, Progress* progress = nullptr) {
    uint8_t head[5];
    if (read(head, 5) != 5 || memcmp(head, "PITH", 4) != 0) throw std::runtime_error("not a pith file");
    if (!known_version(head[4])) throw std::runtime_error("packed by a different version of pith");
    uint32_t crc = 0;
    BlockHead next = BlockHead::from(read);
    while (next.type != 0) {
        std::vector<BlockHead> heads;
        std::vector<std::vector<uint8_t>> body, out;
        const bool small = head[4] == kSmallVersion;
        const size_t least = small ? kDeepWeight : 0;
        size_t held = 0;
        // At least one block, and no more than 32 MiB of output at a time.
        while (next.type != 0 && heads.size() < thread_count(threads) && (heads.empty() || held + std::max(next.raw, least) <= kInHand)) {
            std::vector<uint8_t> b(next.len);
            if (read(b.data(), next.len) != next.len) throw std::runtime_error("truncated input");
            held += std::max(next.raw, least);
            heads.push_back(next);
            body.push_back(std::move(b));
            next = BlockHead::from(read);
        }
        out.resize(heads.size());
        Spare spare(thread_count(threads) - heads.size());
        run_jobs(heads.size(), heads.size(), spare, [&](size_t i) {
            if (heads[i].type == 1) {
                out[i] = unpack_block(body[i].data(), body[i].size(), heads[i].raw, spare, progress, small);
            } else {
                out[i].swap(body[i]);
                if (progress) progress->add(4 * heads[i].raw);
            }
        });
        for (size_t i = 0; i < out.size(); i++) {
            crc = crc32(out[i].data(), out[i].size(), crc);
            if (crc != heads[i].check) throw std::runtime_error("checksum mismatch");
            write(out[i].data(), out[i].size());
        }
    }
    if (crc != next.check) throw std::runtime_error("blocks missing at the end");
    uint8_t extra;
    if (read(&extra, 1) != 0) throw std::runtime_error("extra bytes after the end");
}

// The same two for data already in memory.
struct FromMemory {
    const uint8_t* p;
    size_t left;
    size_t operator()(uint8_t* to, size_t n) {
        n = std::min(n, left);
        if (n) memcpy(to, p, n);
        p += n;
        left -= n;
        return n;
    }
};

inline std::vector<uint8_t> compress(const uint8_t* s, size_t n, size_t block = kDefaultBlock,
                                     int threads = 0, Progress* progress = nullptr, bool small = false) {
    if (block > n) block = std::max<size_t>(1, std::min(n, kMaxBlock));  // no need for more
    std::vector<uint8_t> out;
    FromMemory in{s, n};
    pack_stream([&](uint8_t* to, size_t k) { return in(to, k); },
                [&](const uint8_t* p, size_t k) { out.insert(out.end(), p, p + k); }, block, threads, progress, small);
    return out;
}

inline std::vector<uint8_t> decompress(const uint8_t* p, size_t n, int threads = 0,
                                       Progress* progress = nullptr) {
    std::vector<uint8_t> out;
    FromMemory in{p, n};
    unpack_stream([&](uint8_t* to, size_t k) { return in(to, k); },
                  [&](const uint8_t* b, size_t k) { out.insert(out.end(), b, b + k); }, threads, progress);
    return out;
}

// The size a pith file will unpack to, from its block headers alone. 0 if
// they do not add up. skip(n) passes over n bytes.
template <class Read, class Skip>
uint64_t unpacked_size(Read read, Skip skip) {
    uint8_t head[5];
    uint64_t total = 0;
    try {
        if (read(head, 5) != 5 || memcmp(head, "PITH", 4) != 0 || !known_version(head[4])) return 0;
        for (BlockHead h = BlockHead::from(read); h.type != 0; h = BlockHead::from(read)) {
            skip(h.len);
            total += h.raw;
        }
    } catch (const std::exception&) {
        return 0;
    }
    return total;
}

}  // namespace pith
