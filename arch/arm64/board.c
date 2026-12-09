/* 17.1.0: `board`, the Pi's own checks in one word. It runs `cores`, `smp test`, `temp` and `gpu test`, says ok or FAIL for
   each, then `perf`'s numbers and one line: "board: 4 of 4 passed". The board-night list (docs/TESTING.md) asked for each of
   these by hand; now one photo of the Terminal carries them. Heat: at least 10 C under the point where the firmware slows the
   chip, and at 90% or more of its top clock (heat.c heat_ok), which a fan should hold. QEMU's virt has no sensor and no V3D,
   so there it runs two and says what it left for the Pi. tools/checks/arm64-smp-check.py runs it on virt with four cores. */
extern void (*cmd_out)(const char *s);
void cmd_dec(unsigned v);
unsigned cores_count(void);
int smp_test(void (*say)(const char *), void (*num)(unsigned));
const char *perf_line(void);
int heat_ok(void);
#if defined(PI_BUILD)
int gpu_test_passes(void);
#endif

static unsigned b_pass, b_of;
static void step(int ok, const char *what) { b_of++; b_pass += ok != 0; cmd_out(ok ? "board: ok   " : "board: FAIL "); cmd_out(what); cmd_out("\n"); }

int board_command(const char *q, unsigned n) {   /* cmd.c */
    if (n != 5 || q[0] != 'b' || q[1] != 'o' || q[2] != 'a' || q[3] != 'r' || q[4] != 'd') return 0;
    b_pass = b_of = 0;
    unsigned c = cores_count();
    cmd_out("cores: "); cmd_dec(c); cmd_out(" of 4 running\n");
    step(c == 4, "every core is up");
    step(smp_test(cmd_out, cmd_dec), "the cores share a job behind a lock");
    int h = heat_ok();
    if (h >= 0) step(h, "cool enough, and not slowed for heat");
#if defined(PI_BUILD)
    step(gpu_test_passes() == 6, "the GPU draws the screen");
#endif
    cmd_out(perf_line());
    cmd_out("board: "); cmd_dec(b_pass); cmd_out(" of "); cmd_dec(b_of); cmd_out(" passed");
    cmd_out(h < 0 ? "; heat and the GPU need the Pi\n" : "\n");
    return 1;
}
