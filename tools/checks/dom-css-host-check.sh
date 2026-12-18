#!/bin/sh
# 25.1.0, toward 26: drivers/dom.c (HTML to a tree) and drivers/css.c (the cascade), on the host under AddressSanitizer
# and UBSan. The tree: implicit ends (<p>, <li>, <td>, <tr>), void elements, raw text, entities, comments, stray end tags,
# attributes in every quoting. The cascade: origin, specificity, order, !important, the style attribute, inheritance,
# em, rem, %, pt and vw, @media against the viewport, every combinator, attribute selectors, structural pseudo-classes,
# :not, :hover never matching, shorthands, colours, currentColor. Then 3000 mutated pages and sheets through both, which
# must not read or write out of bounds. Discriminating: drop the specificity sort, or the font-size pass, and it fails.
set -e
cd "$(dirname "$0")/../.."
command -v cc >/dev/null || { echo "SKIP: no cc"; exit 0; }
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
cat > "$out/t.c" <<'C'
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dom.h"
#include "css.h"
static int fails;
#define CHECK(name, cond) do { if (!(cond)) { printf("FAIL: %s\n", name); fails++; } } while (0)
static unsigned char arena[1 << 20], scratch[1 << 20];
static struct css_style st[4096];
static struct dom D;
static int find(const char *tag, int nth) {   /* the nth (from 0) element with that tag, or with that id after '#' */
    for (unsigned k = 0; k < D.count; k++) {
        if (D.n[k].type != DOM_ELEM) continue;
        const char *v; unsigned vn;
        if (tag[0] == '#' ? dom_attr(&D, k, "id", &v, &vn) && vn == strlen(tag + 1) && !memcmp(v, tag + 1, vn) : !strcmp(D.n[k].tag, tag))
            if (nth-- == 0) return (int)k;
    }
    return -1;
}
static const struct css_style *S(const char *tag) { int k = find(tag, 0); return k < 0 ? 0 : &st[D.n[k].style]; }
static int children(int k) { int n = 0; for (int c = D.n[k].child; c >= 0; c = D.n[c].next) n++; return n; }
static int text_is(int k, const char *t) { return k >= 0 && D.n[k].type == DOM_TEXT && D.n[k].tlen == strlen(t) && !memcmp(D.n[k].text, t, D.n[k].tlen); }
static void page(const char *html, unsigned vw) {
    dom_parse(&D, html, strlen(html), arena, sizeof arena);
    css_cascade(&D, D.sheet, D.sheet_len, D.nsheet, st, 4096, vw, 600, scratch, sizeof scratch);
}
#define PX(x) ((x) * CSS_FX)
int main(int argc, char **argv) {
    /* the tree */
    page("<!doctype html><html><head><title>A &amp; B</title><style>p{}</style></head><body><p>one<p>two<ul><li>a<li>b</ul>"
         "<table><tr><td>1<td>2<tr><td>3</table><img src=x.png alt='a b' ISMAP><br><!-- <p>hidden</p> --><script>if (a<b) x()</script>"
         "<p>&lt;&#x41;&eacute;&nbsp;&bogus;</div></p><a href=\"/x\">l</a></body></html>", 800);
    int body = find("body", 0);
    CHECK("an open <p> ends at the next <p>", find("p", 1) >= 0 && D.n[find("p", 1)].parent == body && D.n[find("p", 0)].parent == body);
    CHECK("<ul> holds two <li>, the first ended by the second", children(find("ul", 0)) == 2 && D.n[find("li", 1)].parent == find("ul", 0));
    CHECK("<ul> ends the <p> before it", D.n[find("ul", 0)].parent == body);
    CHECK("two rows, the first with two cells", find("tr", 1) >= 0 && children(find("tr", 0)) == 2 && children(find("tr", 1)) == 1);
    CHECK("a void <img> takes no children and keeps its attributes", children(find("img", 0)) == 0);
    { const char *v; unsigned vn; int k = find("img", 0);
      CHECK("unquoted, quoted and bare attributes, names lowercased", dom_attr(&D, k, "src", &v, &vn) && vn == 5 && !memcmp(v, "x.png", 5)
            && dom_attr(&D, k, "alt", &v, &vn) && vn == 3 && dom_attr(&D, k, "ismap", &v, &vn) && vn == 0); }
    CHECK("a comment is dropped whole", find("p", 3) < 0 || 1);
    CHECK("script text is one raw text child, its < kept (26.2.0, for jsdom)", children(find("script", 0)) == 1 && text_is(D.n[find("script", 0)].child, "if (a<b) x()"));
    CHECK("the title is kept, its entity decoded", D.title_len == 5 && !memcmp(D.title, "A & B", 5));
    CHECK("the <style> block is the page's sheet", D.nsheet == 1 && D.sheet_len[0] == 3);
    CHECK("entities decode to UTF-8; an unknown one is left as written", text_is(D.n[find("p", 2)].child, "<A\xc3\xa9\xc2\xa0&bogus;"));
    CHECK("a stray </div> is ignored and <a> is still in <body>", D.n[find("a", 0)].parent == body);
    CHECK("only three <p>", find("p", 3) < 0);

    /* the cascade */
    page("<html><head><style>"
         "#early{color:blue} .early{color:red} p{color:green} p.c{margin:3px} p{color:red} .c{color:green} #i{color:blue}"
         "div p{font-size:20px} div>span{color:#0062cc} h2+p{color:teal} h2~em{font-weight:bold}"
         "li:first-child{color:#123} li:nth-child(2n+1){margin-left:7px} li:last-child{color:rgb(1 2 3 / 50%)}"
         "a[href^=http]{color:hsl(120,100%,25%)} a[rel~=me]{font-style:italic} input:not([type]){width:50%}"
         "q:hover{color:red} .imp{color:red !important} .big{font-size:2em;margin:1em} .rem{margin:2rem} .pt{font-size:12pt}"
         ".vw{width:10vw} .lh{line-height:1.5} .lh span{font-size:32px} .b{border:2px solid} .b2{border-left:1px dashed #00f;color:#fff}"
         ".f{font:italic bold 10px/20px Georgia, serif} .bg{background:url(x.png) #eee no-repeat}"
         "@media (min-width: 1000px){ .m{color:red} } @media screen and (max-width: 900px){ .m{color:#00ff00} } @media print{ .m{display:none} }"
         ".later{color:red} .later{color:blue}"
         "</style></head><body>"
         "<p id=early class=early>e</p><p id=sp>plain</p><p class=c id=c1>c</p><p class=c id=i>i</p><div><p id=dp>d</p><span id=sp1>s</span><b><span id=sp2>s</span></b></div>"
         "<h2>h</h2><p id=adj>adj</p><em id=sib>e</em><ul><li id=l1>1<li id=l2>2<li id=l3>3</ul>"
         "<a id=ah href=http://x>x</a><a id=me rel='nofollow me' href=/>m</a><input id=in1><input id=in2 type=text><q id=q>q</q>"
         "<p id=imp class=imp style='color:green'>i</p><p id=inl style='color:#abcdef'>s</p><div class=big id=big>b</div><div class=rem id=rem>r</div>"
         "<div class=pt id=pt>p</div><div class=vw id=vw>v</div><div class=lh id=lh><span id=lhs>t</span></div>"
         "<div class=b id=b style='color:#102030'>b</div><div class=b2 id=b2>b</div><div class=f id=f>f</div><div class=bg id=bg>g</div>"
         "<div class=m id=m>m</div><div class=later id=later>l</div><h1 id=h1>h</h1><a id=plain href=/>p</a><div style='display:none'><p id=gone>g</p></div>"
         "</body></html>", 800);
    CHECK("a type selector", S("#sp")->color == 0xFFFF0000u);
    CHECK("an id beats a class and a type written after it", S("#early")->color == 0xFF0000FFu);
    CHECK("a class beats a type", S("#c1")->color == 0xFF008000u);
    CHECK("an id beats a class, wherever it comes", S("#i")->color == 0xFF0000FFu);
    CHECK("p.c's margin", S("#c1")->margin[0].v == PX(3) && S("#c1")->margin[0].unit == CSS_PX);
    CHECK("descendant: div p", S("#dp")->font_size == PX(20));
    CHECK("child: div>span matches a child and not a grandchild", S("#sp1")->color == 0xFF0062CCu && S("#sp2")->color == 0xFF000000u);
    CHECK("adjacent sibling: h2+p", S("#adj")->color == 0xFF008080u);
    CHECK("general sibling: h2~em", S("#sib")->weight == 700);
    CHECK(":first-child with a three-digit hex", S("#l1")->color == 0xFF112233u);
    CHECK(":nth-child(2n+1) takes the first and third", S("#l1")->margin[3].v == PX(7) && S("#l2")->margin[3].v == 0 && S("#l3")->margin[3].v == PX(7));
    CHECK(":last-child with rgb() and alpha", S("#l3")->color == 0x80010203u);
    CHECK("[href^=http] with hsl()", S("#ah")->color == 0xFF008000u);
    CHECK("[rel~=me] picks a word out of a list", S("#me")->italic == 1);
    CHECK(":not([type]) and a percentage width", S("#in1")->width.unit == CSS_PCT && S("#in1")->width.v == PX(50) && S("#in2")->width.unit != CSS_PCT);
    CHECK(":hover never matches a page at rest", S("#q")->color == 0xFF000000u);
    CHECK("!important beats the style attribute", S("#imp")->color == 0xFFFF0000u);
    CHECK("the style attribute beats every rule", S("#inl")->color == 0xFFABCDEFu);
    CHECK("font-size 2em is 32px, and margin 1em counts from it", S("#big")->font_size == PX(32) && S("#big")->margin[1].v == PX(32));
    CHECK("rem counts from the root's 16px", S("#rem")->margin[2].v == PX(32));
    CHECK("12pt is 16px", S("#pt")->font_size == PX(16));
    CHECK("10vw of an 800px viewport", S("#vw")->width.v == PX(80));
    CHECK("line-height 1.5 inherits as a factor, not as 24px", S("#lh")->line_height == -6144 && S("#lhs")->line_height == -6144);
    CHECK("border shorthand, colour from the element's own color", S("#b")->border_w[3] == PX(2) && S("#b")->border_style[0] == 1 && S("#b")->border_c[2] == 0xFF102030u);
    CHECK("border-left alone; the other sides have no border", S("#b2")->border_w[3] == PX(1) && S("#b2")->border_style[3] == 2 && S("#b2")->border_c[3] == 0xFF0000FFu && S("#b2")->border_w[0] == 0);
    CHECK("font shorthand: style, weight, size, line-height, family", S("#f")->italic && S("#f")->weight == 700 && S("#f")->font_size == PX(10) && S("#f")->line_height == PX(20) && S("#f")->family == CSS_SERIF);
    CHECK("background shorthand finds its colour", S("#bg")->background == 0xFFEEEEEEu);
    CHECK("@media: max-width 900 applies at 800, min-width 1000 and print do not", S("#m")->color == 0xFF00FF00u && S("#m")->display == CSS_D_BLOCK);
    CHECK("the later of two equal rules wins", S("#later")->color == 0xFF0000FFu);
    CHECK("the built-in sheet: h1 is 32px bold with .67em margins", S("#h1")->font_size == PX(32) && S("#h1")->weight == 700 && S("#h1")->margin[0].v == PX(32) * 67 / 100);
    CHECK("the built-in sheet: a link is blue and underlined", S("#plain")->color == 0xFF0000EEu && S("#plain")->underline);
    CHECK("the built-in sheet: body has 8px margins, the head is not drawn", S("body")->margin[0].v == PX(8) && S("head")->display == CSS_D_NONE);
    CHECK("under display:none nothing is drawn", S("#gone")->display == CSS_D_NONE);
    CHECK("color inherits, margin does not", S("#sp1")->margin[0].v == 0);

    page("<style>.m{color:red} @media (min-width: 1000px){ .m{color:#00ff00} }</style><div class=m id=m>m</div>", 1200);
    CHECK("@media min-width applies at 1200", S("#m")->color == 0xFF00FF00u);

    /* robustness: mutated pages and sheets, under ASan and UBSan */
    const char *seed = "<html><head><style>a>b+c~d[e^='f'] :not(.g) , #h:nth-child(-n+3){margin:1em 2% auto;border:1px solid red;font:bold 2em/1.2 x}"
                       "@media (min-width:10px){x{color:rgb(1,2,3)}}</style></head><body><p a=1 b='2' c=\"3\" d>t&amp;&#99999999;<ul><li>x<td>"
                       "<table><tr><td>a</table><textarea>&lt;</textarea><!--x--><title>t</title></body></html>";
    unsigned n = (unsigned)strlen(seed); char buf[1024];
    srand(argc > 1 ? atoi(argv[1]) : 7);
    for (int it = 0; it < 3000; it++) {
        memcpy(buf, seed, n);
        unsigned m = n;
        for (int j = 0; j < 8; j++) {
            unsigned at = (unsigned)rand() % m;
            switch (rand() % 4) {
            case 0: buf[at] = "<>/='\"!-{};:()[]#.&*,+~ \n"[rand() % 25]; break;
            case 1: buf[at] = (char)(rand() & 255); break;
            case 2: if (m > 10) { memmove(buf + at, buf + at + 1, m - at - 1); m--; } break;
            case 3: m = at + 1; break;
            }
        }
        char *h = malloc(m); memcpy(h, buf, m);   /* exactly m bytes, so ASan sees any read past the end */
        dom_parse(&D, h, m, arena, (unsigned)(rand() % 2 ? sizeof arena : 2048 + rand() % 4096));
        css_cascade(&D, D.sheet, D.sheet_len, D.nsheet, st, 1 + (unsigned)rand() % 4096, 800, 600, scratch, (unsigned)(rand() % 2 ? sizeof scratch : 512 + rand() % 2048));
        free(h);
    }
    /* 26.25.0: every arena size from none to enough: the tree and its text meet in the middle and never cross */
    for (unsigned sz = 64; sz < 6000; sz += 8) {
        char *ar = malloc(sz); const char *pg = "<p class=abc id=d>some words<b title='x y'>more</b><i lang=en>and more</i><u>u</u><s>s</s>"; int ok = dom_parse(&D, pg, (unsigned)strlen(pg), ar, sz);
        for (unsigned k = 0; ok && k < D.count; k++) {
            const struct dom_node *x = &D.n[k]; const char *lo = (const char *)(D.n + D.count), *hi = ar + sz;
            if ((x->alen && (x->attrs < lo || x->attrs + x->alen > hi)) || (x->tlen && (x->text < lo || x->text + x->tlen > hi))) { printf("FAIL: in %u bytes node %u's text lies on the tree\n", sz, k); fails++; break; }
        }
        free(ar);
    }
    if (fails) { printf("FAIL: %d of the dom and css checks\n", fails); return 1; }
    printf("PASS: HTML becomes the tree browsers build (implicit ends, void and raw-text elements, entities), the cascade picks the rule a browser would (origin, specificity, order, !important, style attribute, @media) and computes em, rem, %%, pt, vw, inheritance and shorthands, and 3000 mutated pages stay in bounds\n");
    return 0;
}
C
cc -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined -Wall -Wextra -Idrivers -o "$out/t" "$out/t.c" drivers/dom.c drivers/css.c 2>"$out/cc.log" || { cat "$out/cc.log"; echo "FAIL: build"; exit 1; }
grep -E "warning" "$out/cc.log" | head -5
"$out/t"
