/* 26.9.0: fuzzes arch/arm64/web.c, the drawn page's state, on the host under ASan and UBSan, run by
   tools/checks/web-fuzz-check.sh. web.c is included whole (its statics reachable) over the real engine (drivers/dom.c,
   css.c, layout.c, paint.c, webtext.c, ttf.c with the embedded faces), with the kernel it calls stubbed out. From a fixed
   seed it builds pages heavy with forms (text fields, many radio groups, boxes, selects with no option or many, links,
   nested forms) and byte-mutated copies of tools/web/pages, then clicks, toggles and types at random hundreds of times
   a page, drawing between. Besides any sanitizer report it holds web.c to what a person sees:
     - a clicked radio is the one drawn checked in its group, however many groups and radios the page has;
     - a box clicked twice is as it was; a select clicked once per option is back where it began;
     - text typed into a field is what its field item draws (its first 256 bytes), after any number of retypes into
       any number of fields.
   A hang is caught by alarm. Seconds, no QEMU. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>

void uart_puts(const char *s) { (void)s; }
void uart_putc(char c) { (void)c; }
void uart_dec(unsigned v) { (void)v; }
unsigned long heap_mark(void) { return 0; } unsigned long heap_limit(void) { return 32ul << 20; } unsigned long heap_total(void) { return 32ul << 20; }
void heap_release(unsigned long m) { (void)m; }
void *kmalloc(unsigned int n) { return malloc(n ? n : 1); }
struct webtext_glyph;
typedef struct ttf_font ttf_font_t;
int text_raster(void *u, ttf_font_t *f, unsigned cp, int size64, int shift64, struct webtext_glyph *g) { (void)u; (void)f; (void)cp; (void)size64; (void)shift64; (void)g; return 0; }
static unsigned *tall_px;   /* tall(): 4 x 4096 pixels, exactly, so a read outside them is caught */
int browser_image_of(const char *src, unsigned n) { return tall_px && n == 4 && !memcmp(src, "tall", 4) ? 0 : -1; }
const unsigned *browser_image(unsigned k, unsigned *w, unsigned *h) { (void)k; *w = tall_px ? 4 : 0; *h = tall_px ? 4096 : 0; return tall_px; }
int browser_image_size(unsigned k, unsigned *w, unsigned *h) { (void)k; *w = 4; *h = 4096; return tall_px != 0; }
unsigned browser_images_loaded(void) { return 0; }
int browser_resolve(const char *href, unsigned n, char *out, unsigned *num) { (void)href; (void)n; out[0] = 0; *num = 0; return 0; }
int page_live(void) { return tall_px != 0; }   /* 26.23.0: appwin.c; no page stays up here but tall()'s */
void page_tell(const char *s, unsigned n) { (void)s; (void)n; }
const unsigned *page_picture(int k, int *w, int *h) { (void)k; *w = 4; *h = 4096; return tall_px; }
int browser_get(const char *url, char **body, unsigned *n) { (void)url; *body = 0; *n = 0; return 0; }

#include "../../arch/arm64/web.c"
#ifndef OV_TEXT
#define OV_TEXT 2048   /* web.c before 26.9.0, for the check's own mutation test */
#endif

static unsigned long long rs = 0x9E3779B97F4A7C15ull;
static unsigned rnd(unsigned n) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return n ? (unsigned)(rs % n) : 0; }
static int fails;
#define FAIL(...) do { fprintf(stderr, "FAIL: " __VA_ARGS__); fputc('\n', stderr); if (++fails > 10) exit(1); } while (0)

static char page[1 << 18]; static unsigned pn;
static void add(const char *s) { unsigned n = (unsigned)strlen(s); if (pn + n < sizeof page) { memcpy(page + pn, s, n); pn += n; } }
static void gen(void) {   /* a page of forms: groups of radios, boxes, selects, fields and links, in a few forms */
    char b[256]; pn = 0;
    add("<!DOCTYPE html><html><head><style>input,select{margin:2px} .h{display:none}</style></head><body>");
    unsigned forms = 1 + rnd(3);
    for (unsigned f = 0; f < forms; f++) {
        if (rnd(4)) add("<form action=/x>");
        unsigned rows = 2 + rnd(30);
        for (unsigned r = 0; r < rows; r++) {
            switch (rnd(8)) {
            case 0: case 1: {
                unsigned g = rnd(12), k = 1 + rnd(7);
                for (unsigned i = 0; i < k; i++) { snprintf(b, sizeof b, "<input type=radio name=g%u%s> r%u ", g, rnd(5) ? "" : " checked", i); add(b); }
                add("<br>"); break; }
            case 2: snprintf(b, sizeof b, "<label><input type=checkbox%s name=c%u> box</label><br>", rnd(2) ? " checked" : "", rnd(9)); add(b); break;
            case 3: {
                snprintf(b, sizeof b, "<select name=s%u>", rnd(6)); add(b);
                unsigned k = rnd(6);
                for (unsigned i = 0; i < k; i++) { snprintf(b, sizeof b, "<option%s%s>opt %u long %.*s</option>", rnd(4) ? "" : " selected", rnd(3) ? "" : " value=v", i, (int)rnd(40), "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"); add(b); }
                if (rnd(5) == 0) add("<optgroup><option>in a group</option></optgroup>");
                add("</select><br>"); break; }
            case 4: snprintf(b, sizeof b, "<input name=t%u%s value=\"%.*s\"><br>", rnd(5), rnd(6) ? "" : " type=password", (int)rnd(30), "some value some value some value"); add(b); break;
            case 5: add(rnd(2) ? "<input type=submit value=Go>" : "<button>Send</button>"); break;
            case 6: snprintf(b, sizeof b, "<p>text <a href=\"/p%u\">link %u</a> more</p>", rnd(99), r); add(b); break;
            case 7: add(rnd(2) ? "<div class=h><input type=radio name=g1><input type=checkbox></div>" : "<textarea name=ta>words</textarea>"); break;
            }
        }
        if (rnd(4)) add("</form>");
    }
    add("</body></html>");
}

static unsigned fb[800 * 600];
static void draw(void) { web_draw(fb, 800, 0, 0, 784, 600, 0, 2 + rnd(2)); }   /* the zooms the browser uses: 2 is 1x, 3 is 1.5x */

/* what web.c draws a control as: checked for a radio or box, the field item's text for a select or field */
static int drawn_checked(int k) { return p_checked(0, k) ? 1 : 0; }
static int field_text(int k, const char **t, unsigned *n) {
    for (unsigned i = 0; i < o.count; i++) if (o.it[i].kind == LAY_FIELD && o.it[i].node == k) { *t = o.it[i].text; *n = o.it[i].n; return 1; }
    return 0;
}
static int is_radio(int k) { return d.n[k].type == DOM_ELEM && tag_is(k, "input") && type_is(k, "radio"); }

static void props(void) {   /* clicks, toggles and typing at random on the loaded page, with what each must leave */
    draw();
    if (!ready) return;
    for (unsigned step = 0; step < 300; step++) {
        struct web_field f; int kind;
        if (rnd(3) == 0) {   /* anywhere: none of these may fault */
            int px = (int)rnd(900) - 50, py = (int)rnd(2000) - 50; unsigned hn;
            kind = web_field_at(px, py, &f); (void)web_click_at(px, py); (void)web_link_at(px, py, &hn);
            if (kind) { char v[64]; (void)web_next_value(f.node, v, sizeof v); }
            continue;
        }
        /* a control chosen from the items drawn, clicked in its middle as a person would */
        unsigned i = rnd(o.count ? o.count : 1);
        if (!o.count || o.it[i].kind != LAY_FIELD) continue;
        int k = o.it[i].node;
        int px = (o.it[i].x + o.it[i].w / 2) / CSS_FX, py = (o.it[i].y + o.it[i].h / 2) / CSS_FX;
        kind = web_field_at(px, py, &f);
        if (!kind || f.node != k) continue;
        if (kind == 3 && is_radio(k)) {
            web_toggle(k); draw();
            if (!drawn_checked(k)) FAIL("a clicked radio (node %d) is not drawn checked", k);
            for (unsigned j = 0; j < d.count; j++)
                if ((int)j != k && is_radio((int)j) && form_of((int)j) == form_of(k) && same_attr((int)j, k, "name") && drawn_checked((int)j))
                    FAIL("radio %u is still drawn checked beside the clicked %d in its group", j, k);
        } else if (kind == 3 && tag_is(k, "select")) {
            const char *t0, *t1; unsigned n0 = 0, n1 = 0; int had = field_text(k, &t0, &n0);
            char before[256]; unsigned bn = n0 < sizeof before ? n0 : sizeof before; if (had && bn) memcpy(before, t0, bn);   /* an empty field's text may be NULL; Linux UBSan refuses it even for 0 bytes */
            unsigned opts = 0; for (int c = d.n[k].child; c >= 0; c = d.n[c].next) if (d.n[c].type == DOM_ELEM && tag_is(c, "option")) opts++;
            for (unsigned r = 0; r < (opts ? opts : 1); r++) { web_toggle(k); draw(); }
            if (opts > 1 && had && field_text(k, &t1, &n1) && ck_get(k) >= 0 && (n1 != bn || (bn && memcmp(before, t1, bn))))
                FAIL("a select with %u options clicked %u times draws \"%.*s\", not \"%.*s\"", opts, opts, (int)n1, t1, (int)bn, before);
        } else if (kind == 3) {
            int was = drawn_checked(k); web_toggle(k); draw();
            if (drawn_checked(k) == was) FAIL("a clicked box (node %d) did not change", k);
            web_toggle(k); draw();
            if (drawn_checked(k) != was) FAIL("a box clicked twice (node %d) is not as it was", k);
        } else if (kind == 1) {
            char t[2100]; unsigned n = rnd(5) ? rnd(40) : rnd(sizeof t);
            for (unsigned c = 0; c < n; c++) t[c] = (char)('a' + rnd(26));
            web_set_text(k, t, n); draw();
            const char *dt; unsigned dn;
            unsigned want = n < OV_TEXT ? n : OV_TEXT;   /* a field keeps 256 bytes; the address bar gives it 200 */
            if (field_text(k, &dt, &dn) && (dn != want || (want && memcmp(dt, t, want))))
                FAIL("typed %u bytes into node %d, the field draws %u", n, k, dn);
        }
    }
}

/* 26.23.0: a canvas and an image a page stretches to 999999 px, drawn and drawn again by web_frame at every depth of the page. Picture rows
   were picked in int, so far enough down the row came out negative and the kernel read whatever lay before the pixels. */
static void tall(void) {
    tall_px = malloc(4 * 4096 * sizeof *tall_px);
    const char *pages[2] = { "<body style='margin:0'><canvas data-jt-canvas=1 width=999999 height=999999></canvas>", "<body style='margin:0'><img src=tall style='width:999999px;height:999999px'>" };
    for (int i = 0; i < 2; i++) {
        for (unsigned k = 0; k < 4 * 4096; k++) tall_px[k] = i ? 0x123456 : 0xFF123456;   /* a picture's top byte is how far it is seen through (26.26.0), a canvas's how solid it is */
        if (!web_load(pages[i], (unsigned)strlen(pages[i]))) { FAIL("the tall page did not load"); continue; }
        for (int z = 2; z <= 4; z++) for (long y = 0; y < 999000; y += 99900) {
            int r[4], s = (int)(y * z / 2);
            web_draw(fb, 800, 0, 0, 784, 600, s, z); if (!i) web_frame(fb, 800, 0, 0, 784, 600, s, z, r);
            if (fb[300 * 800 + 400] != 0x123456) { FAIL("picture %d at zoom %d, %d down: not its colour", i, z, s); break; }
        }
    }
    free(tall_px); tall_px = 0;
}
static void on_alarm(int s) { (void)s; fprintf(stderr, "FAIL: web.c hung\n"); _exit(1); }

int main(int argc, char **argv) {
    signal(SIGALRM, on_alarm);
    const char *seed = getenv("JT_SEED");   /* another fixed seed for a longer hunt; CI keeps the default */
    if (seed && *seed) { rs ^= strtoull(seed, 0, 10) * 0x2545F4914F6CDD1Dull; if (!rs) rs = 1; }
    web_init();
    if (!arena) { printf("FAIL: no engine\n"); return 1; }
    unsigned pages_n = 0;
    alarm(20); tall(); alarm(0);
    for (unsigned it = 0; it < 120; it++) {   /* generated pages */
        gen(); alarm(10);
        if (web_load(page, pn)) { props(); pages_n++; }
        alarm(0);
    }
    for (int a = 1; a < argc; a++) {   /* the saved pages, whole and mutated */
        FILE *fp = fopen(argv[a], "rb"); if (!fp) continue;
        size_t n = fread(page, 1, sizeof page - 1, fp); fclose(fp);
        static char m[1 << 18];
        for (unsigned it = 0; it < 30; it++) {
            memcpy(m, page, n);
            if (it) for (unsigned k = 0, ks = 1 + rnd(20); k < ks; k++) m[rnd((unsigned)n)] = "<>\"'=/ab&;#\0\n"[rnd(13)];
            char *copy = malloc(n ? n : 1); memcpy(copy, m, n);   /* exactly its size, so a read past the end is caught */
            alarm(10);
            if (web_load(copy, (unsigned)n)) { props(); pages_n++; }
            alarm(0); free(copy);
        }
    }
    if (fails) { printf("FAIL: %d of web.c's drawn-state properties broke\n", fails); return 1; }
    printf("PASS: web.c held up on %u pages of forms under ASan and UBSan: radios, boxes, selects and typing drawn as clicked\n", pages_n);
    return 0;
}
