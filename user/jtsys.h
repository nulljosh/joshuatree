#ifndef JTSYS_H
#define JTSYS_H
/* Joshua Tree user-space syscall wrappers. This is the whole of what a
   ring-3 program gets: no libc, no startup files, no relocations. Every
   function here is one `int $0x80` with the arguments already in the
   registers docs/ARCHITECTURE.md names, so the generated code is the ABI
   itself rather than a layer over it.

   eax = call number, ebx/ecx/edx = arguments 1-3, eax = result on return,
   negative values are -errno. "memory" is in the clobber list because the
   kernel may write through a pointer argument (read, time), so the
   compiler must not keep a stale copy of that memory in a register across
   the trap. ebx is a general register here (this is built -fno-pic, so it
   is not reserved for a GOT pointer) and can be an input constraint
   directly.

   v2 adds lseek and the open() flags that make write() reach a file, and
   it adds arguments. A program is entered with the i386 cdecl frame a
   plain C function expects, which means this is a valid entry point and
   needs no assembly:

       void _start(int argc, char **argv) { ... jt_exit(0); }

   argv[0] is the program's own name and argv[argc] is NULL. A program
   that wants nothing from its arguments can still declare
   `void _start(void)`, which is what user/hello.c does and why it did not
   have to change. Either way _start must never return: there is no caller
   above it, and the return address the loader leaves at 0(%esp) is 0, so
   returning faults and the kernel reaps the task. Call jt_exit(). */

#define JT_SYS_EXIT        1
#define JT_SYS_READ        3
#define JT_SYS_WRITE       4
#define JT_SYS_OPEN        5
#define JT_SYS_CLOSE       6
#define JT_SYS_TIME        13
#define JT_SYS_LSEEK       19
#define JT_SYS_GETPID      20
#define JT_SYS_SCHED_YIELD 158

/* v3 (1.7.7): windows. Joshua Tree's own numbers, 384 up, past anything
   Linux i386 assigns. A program launched from the dock asks for the app
   window the desktop already opened for it and gets a framebuffer of that
   size to draw into; poll hands back keys, clicks and wheel ticks, and
   with JT_POLL_PRESENT copies the framebuffer to the screen first. There
   is no close call: exiting (or crashing) releases the window. */
#define JT_SYS_WINDOW_OPEN 384
#define JT_SYS_WINDOW_POLL 385
#define JT_SYS_TASKS       386 /* 1.9.6: uptime, memory, live slots; optional kill */
#define JT_SYS_HTTP_GET    387 /* 1.9.11: one GET from joshuatree.jaybulb.com; path only, see kernel/syscall.h */
#define JT_HTTP_PATH_MAX 128   /* longest path SYS_HTTP_GET accepts, bytes before the NUL */
#define JT_HTTP_BODY_MAX 2048  /* longest body bounced and copied out on a 200 */
#define JT_HTTP_BIG_MAX  65536 /* longest len accepted: above 2KB the body lands straight in the caller buffer, scratch bytes possible on failure */
#define JT_SYS_HTTP_POST   392 /* 1.9.26: Samantha's chat request, path only, host stays Settings-owned */
#define JT_SYS_READDIR     388 /* 1.9.13: list a directory into fixed-size records (387 is Curbfind's http_get) */
#define JT_SYS_MKDIR       389 /* make a folder; relative path like open */
#define JT_SYS_UNLINK      390 /* delete a file; relative path like open */
#define JT_SYS_SHELL_RUN   391 /* 1.9.24: run one allowlisted shell line, output into a buffer; see kernel/shellsys.c */
#define JT_SHELL_LINE_MAX 160  /* longest line the kernel copies in, bytes before the NUL: "<cwd>\n<command>" */
#define JT_SYS_AUDIO       393 /* 1.9.26: queue PCM / query playback / stop; see kernel/syscall.h */
#define JT_AUDIO_PLAY   1
#define JT_AUDIO_STATUS 2
#define JT_AUDIO_STOP   3
#define JT_AUDIO_END    1  /* flags: this call carries the last bytes of the clip, start now */
#define JT_AUDIO_S16    2  /* 28.0.0: signed 16-bit samples, low byte first; without it, unsigned 8-bit */
#define JT_AUDIO_STEREO 4  /* 28.0.0: left, right, left, right; only with JT_AUDIO_S16 */
#define JT_AUDIO_CHUNK_MAX 8192
#define JT_SYS_AUDIO_RECORD 394 /* 1.9.26: push-to-talk capture, 8-bit unsigned mono; see kernel/syscall.h */
#define JT_REC_START 1
#define JT_REC_READ  2
#define JT_REC_STOP  3
#define JT_REC_CHUNK_MAX 8192
#define JT_SYS_SYSINFO     395 /* 1.9.26: weather, chat host, phone flag, time in one read-only struct; see kernel/syscall.h */
#define JT_SYS_BRK         397 /* 1.9.27: per-task heap top; 0 queries, else sets. Returns the top or -errno; see kernel/brk.c */
#define JT_SYS_THREAD_SPAWN 407 /* 8.1.0, Pi only: (entry, stack top, arg) starts a thread in this app, returns its number or -errno; libjt/thread.h */
#define JT_SYS_THREAD_EXIT  408 /* 8.1.0, Pi only: this thread ends; the last thread to end is the app's exit */
#define JT_SYS_FUTEX        409 /* 8.1.0, Pi only: (0, addr, val) sleeps while *addr == val; (1, addr, n) wakes up to n sleepers */
#define JT_SYS_SPAWN        410 /* 8.4.0, Pi only: (name, words, 0) starts another app with those words; returns its pid or -errno */
#define JT_SYS_WAIT         411 /* 8.4.0, Pi only: (pid) waits for a child to end; returns its exit status (-1 for a fault or a kill) or -ECHILD */
#define JT_SYS_NOTIFY       413 /* 13.7.0, Pi only: (text) a one-line notice in the menu bar under the app's name, held while Focus is on */
#define JT_SYS_PRINT        414 /* 13.13.0, Pi only: (title, text, len) prints the text on the first printer that answers; 0 or -errno */
#define JT_SYS_HELD         417 /* 15.12.0, Pi only: which game keys have been down for 120 ms or more, JT_HELD_* bits, while this app is in front; a tap is still one JT_EV_KEY. -ENOSYS on i386, whose keyboard repeats by itself */
#define JT_HELD_UP    1        /* the arrow, or w */
#define JT_HELD_DOWN  2        /* s */
#define JT_HELD_LEFT  4        /* a */
#define JT_HELD_RIGHT 8        /* d */
#define JT_SYS_CONNECT      412 /* 8.5.0, Pi only: (host, port) opens a TCP connection; returns fd 100 for read, write and close, or -errno */
#define JT_SOCK_FD          100
#define JT_SYS_CLIPBOARD   399 /* 1.9.28: the one system clipboard, 4 KB; see kernel/syscall.h */
#define JT_CLIP_SET        1
#define JT_CLIP_GET        2
#define JT_CLIP_MAX        4096
#define JT_SYS_LAUNCH_REQUEST 396 /* 1.9.26: ask the desktop to open an app by exact APPS[] name; never launches inside the gate */
#define JT_SYS_REFRESH     398 /* ask the desktop to refetch weather or stocks; poll jt_sysinfo.data_stamp; see kernel/syscall.h */
#define JT_REFRESH_WEATHER 0
#define JT_REFRESH_STOCKS  1
#define JT_SYSINFO_VERSION 1
#define JT_WX_TEXT_MAX  24
#define JT_SYSINFO_HOST_MAX 40
#define JT_SYSINFO_MODEL_MAX 32
#define JT_APP_NAME_MAX 24
struct jt_sysinfo {
    unsigned int version, size, phone, epoch, wx_have, wx_state;
    int wx_temp_c, wx_code10;
    unsigned int llm_port;
    char wx_text[JT_WX_TEXT_MAX];
    char llm_host[JT_SYSINFO_HOST_MAX];
    unsigned int data_stamp;
    char llm_model[JT_SYSINFO_MODEL_MAX];   /* 30.38.0 */
};
#define JT_SYS_READFILE    401 /* a whole file into one buffer, up to 6MB (open() stops at 8KB); see kernel/syscall.h */
#define JT_SYS_READAT      403 /* 6.1.0, the Pi: len bytes of a file from byte off, for files too big to read whole; -ENOSYS on i386 */
#define JT_SYS_ARGS        404 /* 6.69.0, the Pi: the words after `userrun NAME`, into a buffer; returns how many bytes. -ENOSYS on i386 */
#define JT_SYS_WRITEFILE   405 /* 6.69.0, the Pi: a whole file from one buffer, up to 6MB, open's path rules; -ENOSYS on i386 */
#define JT_SYS_FEED        406 /* 7.7.0, the Pi: fetch a live feed into RAM; 1 is Stocks, ARG up to 8 comma-separated symbols, read back as STOCKS.TXT. -ENOSYS on i386 */
#define JT_SYS_TEXT        400 /* anti-aliased text for the window (389 is mkdir); see kernel/syscall.h */
#define JT_SYS_TEXT2       402 /* ARM64 only (3.9.0): Tree Sans drawn into a hi-res window at device size; see user/libjt/hires.h. -ENOSYS on i386 */
/* One JT_SYS_TEXT2 request, LP64 layout (the kernel reads the same offsets): x and y are device pixels (y the baseline),
   rgb 0x00RRGGBB, face 0 body, 1 bold, 2 display, 3 mono, pct the size as a percent of the face's 1x size times the
   scale (100 = twice the 1x size at scale 2), len bytes of s (1..255), adv one device-pixel advance per byte. */
struct jt_text2 { int x, y; unsigned int rgb; int face, pct, len; unsigned long s, adv; };
#define JT_TEXT_DRAW    0
#define JT_TEXT_MEASURE 1
#define JT_TEXT_CLEAR   2
#define JT_TEXT_MAX     96
struct jt_text { int x, y; unsigned int fg; const char *s; };
#define JT_DIRENT_NAME  32
#define JT_READDIR_MAX  64
#define JT_PATH_MAX     63     /* bytes of path before the NUL the kernel will read; longer is -EINVAL */
#define JT_POLL_PRESENT 1
#define JT_EV_KEY   1
#define JT_EV_CLICK 2
#define JT_EV_WHEEL 3
#define JT_EV_RESIZE 4
#define JT_EV_BACK  7   /* 30.15.0, Pi only: "go back", said to Samantha. One step back inside the app (a folder up, the open file, note or picture shut); at its first screen nothing. Never closes the app, as Esc there would */
#define JT_EV_DRAG  5   /* on the Pi (15.12.0) the press sends the JT_EV_CLICK, the moves send these and the release sends nothing. On i386: the pointer moved with the button held inside the window: a and b are where it is, in viewport coordinates; the press's own position comes first, and the release still sends a JT_EV_CLICK */
/* Key codes above ASCII, the same values the desktop's own apps see. */
#define JT_KEY_UP    256
#define JT_KEY_DOWN  257
#define JT_KEY_ENTER 258
#define JT_KEY_COPY  302 /* Ctrl+C, X, V: the clipboard keys, see jt_clip_set / jt_clip_get */
#define JT_KEY_CUT   303
#define JT_KEY_PASTE 304
#define JT_KEY_ESC   259
#define JT_KEY_LEFT  261
#define JT_KEY_RIGHT 262
#define JT_KEY_HOME  305
#define JT_KEY_END   306
#define JT_KEY_DELETE 307
#define JT_KEY_SAVE  308 /* Ctrl+S */
#define JT_KEY_F2    309 /* F2 pressed: push-to-talk down */
#define JT_KEY_F2_UP 310 /* F2 released */
#define JT_KEY_SLEFT 311 /* Shift+arrow extends a selection, Ctrl+A selects all */
#define JT_KEY_SRIGHT 312
#define JT_KEY_SUP   313
#define JT_KEY_SDOWN 314
#define JT_KEY_NEW   316 /* Ctrl+N or Cmd+N: a new document (Notes: a new note) */
#define JT_KEY_SELALL 315
#define JT_KEY_PRINT 318 /* 13.13.0: Cmd+P or Ctrl+P: print (Notes: the open note) */
#define JT_KEY_UNDO  317 /* 7.5.0: Ctrl+Z or Cmd+Z: undo (Notes: the last edit, and again to redo it) */
struct jt_window_info { unsigned int width, height, pitch; unsigned int *pixels; };
struct jt_event { unsigned int kind; int a, b; };
struct jt_tasks { unsigned int ticks, free_kb, total_kb, current, used; };
/* 20.1.0, Pi only: one running app, as JT_SYS_PROCS fills it for Activity (user/activity_pi.c). state: 1 its window is in
   front, 2 behind, 3 in the dock, 4 on another desktop, 5 it has none. mem_kb: its arena, touched heap pages and window
   buffer. busy_ms: what its turns took on core 0. cores: a bit per core its threads ran on. */
struct jt_proc { char name[16]; unsigned int pid, slot, state, threads, mem_kb, busy_ms, runs, cores; };
#define JT_SYS_PROCS    419 /* 20.1.0, Pi only: (buf, max) fills up to max struct jt_proc, returns how many or -errno. -ENOSYS on i386 */
#define JT_SYS_PROC_END 420 /* 20.1.0, Pi only: (pid) ends that app before its next turn: 0, -EPERM for the caller itself, -ESRCH for none */
/* SYS_READDIR: one record per entry. The name is NUL-terminated and cut to
   fit, size is 0 for a directory, is_dir is 1 or 0. The path is relative
   to the shell's current directory ("" or "." is that directory itself,
   "DOCS/SUB" two levels down, no leading slash, no "." or ".." parts); the
   kernel walks it and walks back inside the call, so a program keeps its
   own cwd string and passes it every time. The call returns the number of
   entries the directory holds, which can be more than the records it was
   handed: only the first `max` are written. SYS_OPEN takes the same
   relative paths. */
struct jt_dirent { char name[JT_DIRENT_NAME]; unsigned int size, is_dir; };

/* v2 open() flags and lseek() whence values, Linux i386's own numbers.
   O_RDONLY is 0, which is exactly what v1 required, so a v1 program's
   open(path, 0) means the same thing it always did. O_CREAT, O_TRUNC and
   O_APPEND only work alongside O_WRONLY or O_RDWR; asking for one on a
   read-only descriptor is -EINVAL, because nothing is ever written back
   from a read-only descriptor and a silent no-op would be worse. */
#define JT_O_RDONLY  0x0000
#define JT_O_WRONLY  0x0001
#define JT_O_RDWR    0x0002
#define JT_O_CREAT   0x0040
#define JT_O_TRUNC   0x0200
#define JT_O_APPEND  0x0400

#define JT_SEEK_SET 0
#define JT_SEEK_CUR 1
#define JT_SEEK_END 2

/* Flat user binaries get no .bss (see user/hello.ld): nothing zeroes it
   and there is no crt0 to do it at startup, so libjt pins its
   zero-initialised globals into .data instead, which the linker script
   does write out. ELF is the only object format the real i386 target
   uses; a host build (tools/checks/libjt-host-check.sh, on macOS/Mach-O
   here) doesn't have a .bss restriction at all and Mach-O's section
   attribute syntax differs, so this is a no-op there. 20.1.0: Apple clang does not define __ELF__ for i386-unknown-none
   (it still writes ELF), so the i386 apps failed to link on a Mac; anything not building for Apple is ELF here. */
#if defined(__ELF__) || !defined(__APPLE__)
#define JT_DATA __attribute__((section(".data")))
#else
#define JT_DATA
#endif

/* One argument register's worth: 32 bits on i386, 64 on aarch64 and x86-64, so a pointer
   passed to the kernel is never cut short. JT_X86_64 is set by arch/x86_64/Makefile: a
   64-bit Linux host build must not take the x86-64 trap. */
#if (defined(__aarch64__) && defined(__ELF__)) || defined(JT_X86_64)
typedef unsigned long jt_arg;
#else
typedef unsigned jt_arg;
#endif

#if defined(__i386__)
static inline int jt_syscall(int n, jt_arg a, jt_arg b, jt_arg c) {
    int r;
    __asm__ volatile ("int $0x80"
                      : "=a"(r)
                      : "a"(n), "b"(a), "c"(b), "d"(c)
                      : "memory");
    return r;
}
#elif defined(__aarch64__) && defined(__ELF__)
/* ARM64 (docs/ARCHITECTURE.md, M3b): the same numbers and the same -errno results,
   reached with `svc #0` instead of `int $0x80`. x8 = call number, x0 to x2 =
   arguments 1-3 (x3 to x5 are free for calls that grow more), x0 = result.
   Built position independent, no libc, no relocations, like the i386 ones. */
static inline int jt_syscall(int n, jt_arg a, jt_arg b, jt_arg c) {
    register long x8 __asm__("x8") = n;
    register jt_arg x0 __asm__("x0") = a;
    register jt_arg x1 __asm__("x1") = b;
    register jt_arg x2 __asm__("x2") = c;
    __asm__ volatile ("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2) : "memory");
    return (int)x0;
}
#elif defined(JT_X86_64)
/* x86-64 (arch/x86_64): the same numbers through `syscall`. rax = call number, rdi, rsi, rdx = arguments 1-3, rax =
   result. The CPU takes rcx and r11, and the kernel's C code may change every other caller-saved register. */
static inline int jt_syscall(int n, jt_arg a, jt_arg b, jt_arg c) {
    long r = n;
    __asm__ volatile ("syscall" : "+a"(r), "+D"(a), "+S"(b), "+d"(c) :: "rcx", "r8", "r9", "r10", "r11", "memory");
    return (int)r;
}
#else
/* Host builds (tools/checks/libjt-host-check.sh) compile libjt's
   string.c/stdlib.c natively to diff them against the host libc; `int
   $0x80` is not valid on a non-x86 host, and nothing the host harness
   exercises actually needs a real trap, so this stands in for it. It is
   never linked into a ring-3 program: every real build of user/ passes
   -target i386-unknown-none, which takes the branch above. */
static inline int jt_syscall(int n, jt_arg a, jt_arg b, jt_arg c) {
    (void)n; (void)a; (void)b; (void)c;
    return -1;
}
#endif

static inline void jt_exit(int code) {
    jt_syscall(JT_SYS_EXIT, (jt_arg)code, 0, 0);
    for (;;) { } /* SYS_EXIT never returns; the loop only tells the compiler that too */
}
static inline int jt_held(void) { int r = jt_syscall(JT_SYS_HELD, 0, 0, 0); return r > 0 ? r : 0; }
static inline int jt_notify(const char *text)                     { return jt_syscall(JT_SYS_NOTIFY, (jt_arg)text, 0, 0); }
static inline int jt_read(int fd, void *buf, unsigned len)        { return jt_syscall(JT_SYS_READ,  (jt_arg)fd, (jt_arg)buf, len); }
static inline int jt_write(int fd, const void *buf, unsigned len) { return jt_syscall(JT_SYS_WRITE, (jt_arg)fd, (jt_arg)buf, len); }
static inline int jt_open(const char *path, int flags)            { return jt_syscall(JT_SYS_OPEN,  (jt_arg)path, (jt_arg)flags, 0); }
/* Whole file into buf (at most max bytes): the byte count, 0 for an empty file, -ENOENT, -EFBIG (too big, nothing copied), -EFAULT. */
static inline int jt_close(int fd)                                { return jt_syscall(JT_SYS_CLOSE, (jt_arg)fd, 0, 0); }
static inline int jt_time(unsigned *out)                          { return jt_syscall(JT_SYS_TIME,  (jt_arg)out, 0, 0); }
static inline int jt_brk(unsigned top)                            { return jt_syscall(JT_SYS_BRK, top, 0, 0); }
static inline int jt_getpid(void)                                 { return jt_syscall(JT_SYS_GETPID, 0, 0, 0); }
static inline int jt_sched_yield(void)                            { return jt_syscall(JT_SYS_SCHED_YIELD, 0, 0, 0); }
static inline int jt_lseek(int fd, int off, int whence)           { return jt_syscall(JT_SYS_LSEEK, (jt_arg)fd, (jt_arg)off, (jt_arg)whence); }
static inline int jt_window_open(struct jt_window_info *info)     { return jt_syscall(JT_SYS_WINDOW_OPEN, (jt_arg)info, 0, 0); }
/* 3.9.0: the same call with the hi-res flag (argument 2). On the ARM64 kernel at scale 2 it maps a device-size buffer,
   twice the width and height, and reports width and height in logical pixels with pitch (bytes) = 2 * width * 4; the app
   draws through user/libjt/hires.h, which reads that scale off the pitch. Every other kernel (i386, ARM64 at scale 1)
   ignores the flag and answers pitch = width * 4, so the same source runs unchanged. */
static inline int jt_window_open_hires(struct jt_window_info *info) { return jt_syscall(JT_SYS_WINDOW_OPEN, (jt_arg)info, 1, 0); }
static inline int jt_tasks(struct jt_tasks *t, int kill)          { return jt_syscall(JT_SYS_TASKS, (jt_arg)t, (jt_arg)kill, 0); }
static inline int jt_procs(struct jt_proc *p, int max)            { return jt_syscall(JT_SYS_PROCS, (jt_arg)p, (jt_arg)max, 0); }
static inline int jt_proc_end(unsigned pid)                       { return jt_syscall(JT_SYS_PROC_END, (jt_arg)pid, 0, 0); }
/* 23.1.0, Pi only (-ENOSYS on i386), after OpenBSD's pledge and unveil. JT_SYS_PLEDGE (promises): from here on the app
   may only make calls in those classes; writing to fds 1 and 2, its own open descriptors, exit, yield, time, memory,
   threads and the like are always allowed. Promises only shrink: asking for one it gave up is -EPERM. A call it gave up
   ends the app on the spot, as a fault. JT_SYS_UNVEIL (path, perms): once called, the app sees only the paths it named
   (a folder means everything under it), each with perms of "r" read, "w" write, "c" create and remove; the closest
   named folder decides. Anything else is -ENOENT, a missing perm -EACCES. (0, 0) locks the list: later calls are -EPERM,
   and a list locked empty hides every path. Both last until the app ends; a child starts with all of them. */
#define JT_SYS_PLEDGE 421
#define JT_SYS_UNVEIL 422
#define JT_PLEDGE_RPATH  1u   /* open to read, readfile, readat, readdir */
#define JT_PLEDGE_WPATH  2u   /* open to write, truncate or append, writefile */
#define JT_PLEDGE_CPATH  4u   /* open with O_CREAT, writefile, mkdir, unlink */
#define JT_PLEDGE_INET   8u   /* connect, feed */
#define JT_PLEDGE_PROC  16u   /* spawn, wait, launch, the process list and End */
#define JT_PLEDGE_UI    32u   /* a window and its events, text, audio, clipboard, notices, printing, Mail's sheet, held keys */
#define JT_PLEDGE_UNVEIL 64u  /* unveil itself */
#define JT_PLEDGE_ALL  127u
#define JT_PLEDGE_MIC  128u   /* 30.62.0: listen; a built-in app that asks for it has it, a card app never does */
/* 30.62.0, Pi only: write down what the microphone hears, on this computer (arch/arm64/listen.h). (op, buf): 0 looks, 1 starts, 2 stops.
   Start answers 0 or why not: -ENODEV (-19) no microphone, -ENOENT (-2) the model is not on the card yet, -ENOMEM (-12) too little
   memory, -EBUSY (-16) somebody else is listening. After a stop words may still come: look until state is 0 or less. */
#define JT_SYS_LISTEN 424
struct jt_hear {
    int state;                /* 1 recording, 2 stopped and still writing, 0 idle; or why a start would fail; or how the recording ended: -ENOSPC (-28) too far behind, -EIO (-5) the model is damaged, -19 the microphone came out */
    unsigned level;           /* 0 to 32767, how loud it is now */
    unsigned got, all;        /* state -2: KB of the model that have come, of how many; 0 when it is not on its way */
    char words[1008];         /* what was heard since the last look, ASCII, 0 at the end */
};
static inline int jt_hear_look(struct jt_hear *h) { return jt_syscall(JT_SYS_LISTEN, 0, (jt_arg)h, 0); }
static inline int jt_hear_start(void) { return jt_syscall(JT_SYS_LISTEN, 1, 0, 0); }
static inline int jt_hear_stop(void) { return jt_syscall(JT_SYS_LISTEN, 2, 0, 0); }
/* 26.23.0, Pi only (-ENOSYS on i386): the page Blackcomb shows, kept running (user/qjs_pi.c). Only the program webjs.c
   started for the page may call it, -EPERM for any other. JT_SYS_PAGE (op, a, b):
   JT_PAGE_MAP (table, n): the page's pictures, at most JT_PAGE_PICS, each w x h pixels of 0xAARRGGBB `off` bytes into one buffer
   of at most 13 MiB, which is mapped (its address is the answer) and kept between calls; JT_PAGE_UP: the page is written, show it, and this program carries on;
   JT_PAGE_SHOW: the pictures have changed; JT_PAGE_BUSY: 1 while the last JT_PAGE_SHOW has not been drawn, 2 while the last
   JT_PAGE_HTML has not been read, 3 both; JT_PAGE_EVENT (buf, cap): the next line of what the person did (user/jsdom.h), its length, or
   -EAGAIN with none; JT_PAGE_HTML (text, n): the page has changed, the text left alone until it has been read.
   26.25.0: JT_PAGE_ASK (struct jt_page_ask): fetch an address of the page's own site (the kernel holds to that, through redirects too)
   into buf, one at a time; JT_PAGE_GOT (&status): the body's length and the HTTP status once it is there, -EAGAIN until then, -EIO
   when nothing came, -E2BIG past cap; JT_PAGE_RANDOM (buf, n): n bytes, at most 256, from the kernel's entropy. */
#define JT_SYS_PAGE 423
#define JT_PAGE_MAP 0
#define JT_PAGE_UP 1
#define JT_PAGE_SHOW 2
#define JT_PAGE_BUSY 3
#define JT_PAGE_EVENT 4
#define JT_PAGE_HTML 5
#define JT_PAGE_ASK 6
#define JT_PAGE_GOT 7
#define JT_PAGE_RANDOM 8
#define JT_PAGE_PICS 8
struct jt_page_ask { const char *url; char *buf; unsigned n, cap; };   /* 24 bytes on the Pi */
struct jt_page_pic { int k, w, h; unsigned off; };
static inline long jt_page(int op, const void *a, unsigned b)
{
#if defined(__aarch64__)   /* MAP answers an address: the whole register */
    register long x0 __asm__("x0") = op; register long x1 __asm__("x1") = (long)a; register long x2 __asm__("x2") = (long)b; register long x8 __asm__("x8") = JT_SYS_PAGE;
    __asm__ volatile ("svc #0" : "+r"(x0) : "r"(x1), "r"(x2), "r"(x8) : "memory", "cc");
    return x0;
#else
    return jt_syscall(JT_SYS_PAGE, (jt_arg)op, (jt_arg)a, (jt_arg)b);
#endif
}
static inline int jt_pledge(unsigned promises)                     { return jt_syscall(JT_SYS_PLEDGE, (jt_arg)promises, 0, 0); }
static inline int jt_unveil(const char *path, const char *perms)   { return jt_syscall(JT_SYS_UNVEIL, (jt_arg)path, (jt_arg)perms, 0); }
/* Body bytes on HTTP 200 (at most len), minus the status on any other reply
   (-100..-599), or -errno: -EINVAL bad path, -EFAULT bad pointer, -ENODEV no
   NIC, -EIO no answer. The host is fixed in the kernel; only the path is ours. */
static inline int jt_http_get(const char *path, void *buf, unsigned len) { return jt_syscall(JT_SYS_HTTP_GET, (jt_arg)path, (jt_arg)buf, len); }
/* One POST of application/json to the chat host. Body at most 6144 bytes, out clamped to 8192,
   reply_ticks 0 = 15s, clamped to 45s. Reply body bytes on HTTP 200, -status on any other reply,
   or -errno (-EBUSY a fetch is already in flight). */
struct jt_http_post { const char *path; const char *body; unsigned int body_len; char *out; unsigned int out_len; unsigned int reply_ticks; };
static inline int jt_http_post(struct jt_http_post *a) { return jt_syscall(JT_SYS_HTTP_POST, (jt_arg)a, 0, 0); }
#define JT_POST_WORKER 1u /* post to the fixed joshuatree Worker host instead of the chat host */
#define JT_POST_BIG    2u /* body and reply up to JT_HTTP_BIG_MAX, straight from/to the caller buffers */
static inline int jt_http_post_ex(struct jt_http_post *a, unsigned flags) { return jt_syscall(JT_SYS_HTTP_POST, (jt_arg)a, flags, 0); }
static inline int jt_readdir(const char *path, struct jt_dirent *out, unsigned max) { return jt_syscall(JT_SYS_READDIR, (jt_arg)path, (jt_arg)out, max); }
/* Bytes read (at most cap), -ENOENT missing or empty, -EINVAL, -EFAULT. */
static inline int jt_readfile(const char *path, void *buf, unsigned cap) { return jt_syscall(JT_SYS_READFILE, (jt_arg)path, (jt_arg)buf, cap); }
struct jt_readat { unsigned long buf; unsigned int off, len; };
/* Bytes read (0 at or past the end), or a negative errno. */
static inline int jt_readat(const char *path, unsigned off, void *buf, unsigned len) {
    struct jt_readat r = { (unsigned long)buf, off, len };
    return jt_syscall(JT_SYS_READAT, (jt_arg)path, (jt_arg)&r, 0);
}
static inline int jt_mkdir(const char *path)                      { return jt_syscall(JT_SYS_MKDIR, (jt_arg)path, 0, 0); }
static inline int jt_unlink(const char *path)                     { return jt_syscall(JT_SYS_UNLINK, (jt_arg)path, 0, 0); }
static inline int jt_shell_run(const char *line, char *out, unsigned outlen) { return jt_syscall(JT_SYS_SHELL_RUN, (jt_arg)line, (jt_arg)out, outlen); }
/* Fills at most size bytes (pass sizeof *si); returns bytes written, -EINVAL under 8, -EFAULT bad pointer.
   si->version is first so the struct can grow; check si->size for what the kernel really wrote. */
static inline int jt_sysinfo(struct jt_sysinfo *si)               { return jt_syscall(JT_SYS_SYSINFO, (jt_arg)si, sizeof *si, 0); }
/* 13.21.0, the Pi: the accent colour Settings picked (Display, Accent), 0x00RRGGBB, read once per run. Where the
   kernel has no such call (i386 answers -ENOSYS): the house blue, #0062cc. */
#define JT_SYS_ACCENT 415
/* 18.15.0, the Pi: the theme showing (Settings, Display, Theme), 1 for Dark. Asked each time, never kept: Auto turns it at
   19:00 and 07:00 while an app is open, so an app asks again when it is idle and repaints if it changed. Where the kernel
   has no such call (i386 answers -ENOSYS): Light. */
#define JT_SYS_THEME 418
static inline int jt_dark(void) { return jt_syscall(JT_SYS_THEME, 0, 0, 0) == 1; }
#define JT_SYS_MAILBAG      425 /* 30.70.0, Pi only, user/mailbag.c: (op, struct jt_mailbag *) 0 looks at the inbox, 1 files its machine mail */
#define JT_SYS_MAIL         416 /* 13.25.0, Pi only: (op) 0 asks the kernel for Mail's sign-in sheet (1 asked, 0 already signed in), 1 says whether mail is signed in */
static unsigned jt_accent_c JT_DATA __attribute__((unused));
static inline unsigned jt_accent(void) {
    if (!jt_accent_c) { int r = jt_syscall(JT_SYS_ACCENT, 0, 0, 0); jt_accent_c = r > 0 ? (unsigned)r : 0x000062CCu; }
    return jt_accent_c;
}
/* the accent a quarter darker: a pressed button, a hover */
static inline unsigned jt_accent_dark(void) { unsigned c = jt_accent(); return ((c >> 16 & 255) * 3 / 4) << 16 | ((c >> 8 & 255) * 3 / 4) << 8 | (c & 255) * 3 / 4; }
/* 0 queued, -EINVAL no app by that exact name, -EBUSY one is already pending. The desktop opens it on its next pass. */
static inline int jt_refresh(int kind, int arg)                   { return jt_syscall(JT_SYS_REFRESH, (jt_arg)kind, (jt_arg)arg, 0); }
static inline int jt_launch(const char *app)                      { return jt_syscall(JT_SYS_LAUNCH_REQUEST, (jt_arg)app, 0, 0); }
/* 7.7.0, the Pi: open an app with ARG as its words (JT_SYS_ARGS), as Files opens a song in Music. i386 ignores ARG. */
static inline int jt_launch_with(const char *app, const char *arg) { return jt_syscall(JT_SYS_LAUNCH_REQUEST, (jt_arg)app, (jt_arg)arg, 0); }
static inline int jt_args(char *buf, unsigned cap)                 { return jt_syscall(JT_SYS_ARGS, (jt_arg)buf, (jt_arg)cap, 0); }
/* 8.4.0, the Pi: start another app with these words and get its pid; wait for it and get its exit status. */
static inline int jt_spawn(const char *name, const char *words)      { return jt_syscall(JT_SYS_SPAWN, (jt_arg)name, (jt_arg)words, 0); }
static inline int jt_wait(int pid)                                    { return jt_syscall(JT_SYS_WAIT, (jt_arg)pid, 0, 0); }
/* 8.5.0, the Pi: a TCP connection to a name or a dotted address; read, write and close fd JT_SOCK_FD. One at a time. */
static inline int jt_connect(const char *host, int port)              { return jt_syscall(JT_SYS_CONNECT, (jt_arg)host, (jt_arg)port, 0); }
static inline int jt_writefile(const char *path, const void *buf, unsigned len) { return jt_syscall(JT_SYS_WRITEFILE, (jt_arg)path, (jt_arg)buf, (jt_arg)len); }
static inline int jt_feed(int kind, const char *arg)               { return jt_syscall(JT_SYS_FEED, (jt_arg)kind, (jt_arg)arg, 0); }
/* Replace the system clipboard with len bytes (0 clears). Returns len, -EINVAL over JT_CLIP_MAX, -EFAULT. */
struct jt_mailbag;
static inline int jt_mailbag(unsigned op, struct jt_mailbag *b) { return jt_syscall(JT_SYS_MAILBAG, (jt_arg)op, (jt_arg)b, 0); }
static inline int jt_mail(unsigned op) { return jt_syscall(JT_SYS_MAIL, (jt_arg)op, 0, 0); }
static inline int jt_print(const char *title, const void *text, unsigned len) { return jt_syscall(JT_SYS_PRINT, (jt_arg)title, (jt_arg)text, len); }
static inline int jt_clip_set(const void *buf, unsigned len)      { return jt_syscall(JT_SYS_CLIPBOARD, JT_CLIP_SET, (jt_arg)buf, len); }
/* Copy out at most len bytes of the clipboard; returns bytes copied (0 when empty), -EFAULT. A short len clips the paste. */
static inline int jt_clip_get(void *buf, unsigned len)            { return jt_syscall(JT_SYS_CLIPBOARD, JT_CLIP_GET, (jt_arg)buf, len); }
struct jt_audio_play { const void *pcm; unsigned int len; unsigned int rate; unsigned int flags; };
struct jt_audio_status { unsigned int version, size, playing, queued, space, rate, played; };
/* Queues up to JT_AUDIO_CHUNK_MAX bytes of PCM at rate Hz: 8-bit unsigned mono, or what JT_AUDIO_S16 and JT_AUDIO_STEREO
   in flags say. Returns bytes taken, whole frames (0 = ring full, or a clip of another format is still playing: retry next frame), -ENODEV no card. Pass JT_AUDIO_END on the call that carries
   the clip's last bytes; if a chunk is cut short the flag is dropped, so resend it with the rest. */
static inline int jt_audio_play(const void *pcm, unsigned len, unsigned rate, unsigned flags) {
    struct jt_audio_play p = { pcm, len, rate, flags };
    return jt_syscall(JT_SYS_AUDIO, JT_AUDIO_PLAY, (jt_arg)&p, sizeof p);
}
/* queued and space are bytes; played is frames (a left and right pair is one): mouth time in ms = played * 1000 / rate. */
static inline int jt_audio_status(struct jt_audio_status *st)    { return jt_syscall(JT_SYS_AUDIO, JT_AUDIO_STATUS, (jt_arg)st, sizeof *st); }
static inline int jt_audio_stop(void)                            { return jt_syscall(JT_SYS_AUDIO, JT_AUDIO_STOP, 0, 0); }
/* Arms capture at rate Hz: 0, -ENODEV no card, -EBUSY playback owns it (or the last take is still landing; retry). */
static inline int jt_rec_start(unsigned rate)                    { return jt_syscall(JT_SYS_AUDIO_RECORD, JT_REC_START, rate, 0); }
/* Copies up to n (max JT_REC_CHUNK_MAX) banked bytes, oldest first; returns the count, 0 = none yet. Never blocks. */
static inline int jt_rec_read(void *buf, unsigned n)             { return jt_syscall(JT_SYS_AUDIO_RECORD, JT_REC_READ, (jt_arg)buf, n); }
static inline int jt_rec_stop(void)                              { return jt_syscall(JT_SYS_AUDIO_RECORD, JT_REC_STOP, 0, 0); }
static inline int jt_text(const char *s, int x, int y, unsigned fg, int op) { struct jt_text t = { x, y, fg, s }; return jt_syscall(JT_SYS_TEXT, (jt_arg)&t, (jt_arg)op, 0); }
static inline void jt_text_clear(void) { jt_syscall(JT_SYS_TEXT, 0, JT_TEXT_CLEAR, 0); }
/* n bytes of s as one SYS_TEXT run (op DRAW or MEASURE); the width, or -1. */
static inline int jt_text_n(const char *s, int n, int x, int y, unsigned fg, int op) {
    char b[JT_TEXT_MAX + 1];
    if (n > JT_TEXT_MAX) n = JT_TEXT_MAX;
    for (int i = 0; i < n; i++) b[i] = s[i];
    b[n] = 0;
    return jt_text(b, x, y, fg, op);
}
/* Greedy word wrap with the real advance. Breaks only at spaces (a word
   wider than the column gets its own line). Lines are line_h apart, at most
   max_lines of them; returns the lines used. fg 0xFFFFFFFF measures only. */
static inline int jt_wrap(const char *s, int x, int y, int max_w, int line_h, int max_lines, unsigned fg) {
    int lines = 0;
    while (*s == ' ') s++;
    while (*s && lines < max_lines) {
        int end = 0, e = 0;                  /* end: bytes on this line so far */
        for (;;) {
            int wl = 0;
            while (s[e + wl] && s[e + wl] != ' ') wl++;
            if (!wl) break;
            int w = jt_text_n(s, e + wl, 0, 0, 0, JT_TEXT_MEASURE);
            if (w < 0) w = (e + wl) * 8;
            if (end && w > max_w) break;
            end = e + wl; e = end;
            while (s[e] == ' ') e++;
            if (!s[e]) break;
        }
        if (!end) break;
        if (end > JT_TEXT_MAX) end = JT_TEXT_MAX;
        jt_text_n(s, end, x, y + lines * line_h, fg, JT_TEXT_DRAW);
        lines++;
        s += end;
        while (*s == ' ') s++;
    }
    return lines;
}
static inline int jt_window_poll(struct jt_event *ev, unsigned flags) { return jt_syscall(JT_SYS_WINDOW_POLL, (jt_arg)ev, flags, 0); }
/* 30.41.0: a click that landed outside the app's own content: the PC sends its red dot and the dock that way. A click on an empty
   part of the window is not one, and must not close the app. */
static inline int jt_click_out(const struct jt_event *ev, const struct jt_window_info *info) {
    return ev->a < 0 || ev->b < 0 || ev->a >= (int)info->width || ev->b >= (int)info->height;
}
/* Resize helper, the app's two lines: after a poll, `if (r == 1 && jt_window_resized(&ev, &win)) { draw(); flags = JT_POLL_PRESENT; continue; }`.
   Returns 1 when ev was JT_EV_RESIZE and re-opening the window gave *info a buffer
   of the new size (the app must redraw all of it: the new buffer starts zeroed), else 0.
   Logs "ring3: window now WxH" once the new size is mapped, the line ring3resize-check.py reads. */
static inline int jt_window_resized(const struct jt_event *ev, struct jt_window_info *info) {
    if (ev->kind != JT_EV_RESIZE) return 0;
    struct jt_window_info n;
    if (jt_window_open(&n) != 0 || !n.pixels) return 0;
    *info = n;
    char b[40]; int l = 0; const char *a = "ring3: window now ";
    while (*a) b[l++] = *a++;
    for (int k = 0; k < 2; k++) {
        unsigned v = k ? n.height : n.width, d = 1000000000u; int on = 0;
        for (; d; d /= 10) { unsigned q = v / d % 10; if (q || on || d == 1) { b[l++] = (char)('0' + q); on = 1; } }
        if (!k) b[l++] = 'x';
    }
    b[l++] = '\n';
    jt_write(1, b, (unsigned)l);
    return 1;
}

#endif
