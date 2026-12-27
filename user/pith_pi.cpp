// pith on Joshua Tree (the Pi): pith c IN OUT, pith d IN OUT.
//
// A file is read and written whole, so it can be up to 6 MB, the kernel's
// limit. There is no -s: the small mode needs 340 MB.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "codec.hpp"
extern "C" {
#include "jtsys.h"
}

const size_t kMostFile = 6 * 1024 * 1024;

static void stop(const char* why) {
    printf("pith: %s\n", why);
    exit(1);
}

// There is no unwinding here. Whatever the codec throws is the end.
extern "C" {
static unsigned char thrown[128] __attribute__((aligned(16)));
void* __cxa_allocate_exception(size_t) { return thrown; }
void __cxa_throw(void* e, void*, void (*)(void*)) { stop(static_cast<std::exception*>(e)->what()); __builtin_trap(); }
void* __cxa_begin_catch(void* e) { return e; }
void __cxa_end_catch() {}
void __cxa_rethrow() { __builtin_trap(); }
int __gxx_personality_v0(...) { return 0; }
void _Unwind_Resume(void*) { __builtin_trap(); }
// What the compiler names to describe a class that is thrown.
void* _ZTVN10__cxxabiv117__class_type_infoE[4];
void* _ZTVN10__cxxabiv120__si_class_type_infoE[4];
}
namespace std {
[[noreturn]] void terminate() noexcept { __builtin_trap(); }
}

void* operator new(size_t n) {
    void* p = malloc(n ? n : 1);
    if (!p) stop("out of memory");
    return p;
}
void operator delete(void* p) noexcept { free(p); }
void operator delete(void* p, size_t) noexcept { free(p); }

static int run(int argc, char** argv) {
    if (argc != 3 || (strcmp(argv[0], "c") != 0 && strcmp(argv[0], "d") != 0)) stop("use: pith c IN OUT, or pith d IN OUT");
    const bool pack = argv[0][0] == 'c';
    const int there = jt_open(argv[2], JT_O_RDONLY);
    // open refuses a file too big for it, so only "no such file" means it is not there.
    if (there != -ENOENT) stop(there >= 0 || there == -EINVAL ? "that output file is already there" : "cannot use that output path");

    uint8_t* in = static_cast<uint8_t*>(operator new(kMostFile));
    int n = jt_readfile(argv[1], in, kMostFile);
    if (n < 0) n = 0;
    // readfile says "not found" for an empty file too, so ask open.
    if (n == 0) {
        const int fd = jt_open(argv[1], JT_O_RDONLY);
        if (fd < 0) stop("cannot open the input file");
        uint8_t one;
        if (jt_read(fd, &one, 1) > 0) stop("cannot read the input file");
        jt_close(fd);
    }
    uint8_t more;
    // readfile stops at its limit, or at a card error, without saying so.
    if (jt_readat(argv[1], unsigned(n), &more, 1) > 0) stop(size_t(n) == kMostFile ? "the input is over 6 MB" : "cannot read all of the input");

    std::vector<uint8_t> out;
    if (pack) {
        out = pith::compress(in, size_t(n), size_t(2) << 20, 1);  // small blocks: an app's memory is 128 MB
    } else {
        if (n > 4 && memcmp(in, "PITH", 4) == 0 && in[4] == pith::kSmallVersion)
            stop("packed with -s, which needs more memory than an app has");
        pith::FromMemory from{in, size_t(n)};
        const uint64_t size = pith::unpacked_size([&](uint8_t* to, size_t k) { return from(to, k); },
                                                  [&](size_t k) { from.p += k < from.left ? k : from.left, from.left -= k < from.left ? k : from.left; });
        if (size > kMostFile) stop("it unpacks to over 6 MB");
        out = pith::decompress(in, size_t(n), 1);
    }
    const long wrote = jt_writefile(argv[2], out.data(), unsigned(out.size()));
    if (wrote != long(out.size())) stop(out.size() > kMostFile ? "the output is over 6 MB" : "cannot write the output file");
    printf("%d -> %lu bytes\n", n, (unsigned long)out.size());
    return 0;
}

static char line[256];
static char* words[8];

extern "C" __attribute__((section(".text.start"), used)) void _start() {
    int n = jt_args(line, sizeof line - 1), argc = 0;
    if (n < 0) n = 0;
    line[n] = 0;
    for (char* p = line; *p && argc < 8;) {
        while (*p == ' ') p++;
        if (!*p) break;
        words[argc++] = p;
        while (*p && *p != ' ') p++;
        if (*p) *p++ = 0;
    }
    exit(run(argc, words));
}
