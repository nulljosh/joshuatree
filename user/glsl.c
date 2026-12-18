/* glsl.c (27, WebGL in Blackcomb): the shader compiler and the loop that runs what it makes. See glsl.h.
   How it works, in order:
     1. tokens: the source through GLSL's preprocessor (#define, #if, the lot) into one array.
     2. one pass over them writes the program out. Every value is single floats in registers, each written once; a
        variable is only a note of which registers hold it now, so assigning costs nothing. A function call reads the
        function's own tokens again in place, so nothing is ever called at run time.
     3. lanes that take different ways are handled by choosing: after an if, each variable that changed becomes
        SEL(condition, new, old). return, break, continue and discard clear a lane's "still here" flag, and an
        assignment to anything older than that flag keeps the old value where it is clear. A loop with a constant count
        is written out; any other runs until no lane is left in it, its changing variables kept in registers of their own.
     4. work that depends only on uniforms moves to a list that runs once a draw, what nobody uses is dropped, and the
        registers are shared out again so a program's working set stays small.
   The source is a page's, so untrusted: every array grows or stops with a message, and op counts are capped. */
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#include <setjmp.h>
#include "glsl.h"

#define N GLSL_N
#define MAX_OPS 60000
enum { O_NOP, O_MOV, O_FADD, O_FSUB, O_FMUL, O_FDIV, O_FMAD, O_FNMS, O_FNEG, O_FABS, O_FSIGN, O_FLOOR, O_CEIL, O_TRUNC, O_ROUND, O_FRACT, O_FMOD, O_FMIN, O_FMAX,
    O_SQRT, O_RSQ, O_SIN, O_COS, O_ASIN, O_ATAN, O_ATAN2, O_EXP2, O_LOG2, O_POW, O_FLT, O_FLE, O_FEQ, O_FNE, O_IADD, O_ISUB, O_IMUL, O_IDIV, O_IMOD, O_UDIV, O_UMOD,
    O_ILT, O_ILE, O_ULT, O_ULE, O_IEQ, O_AND, O_OR, O_XOR, O_NOT, O_ANDN, O_SHL, O_SHR, O_USHR, O_F2I, O_F2U, O_I2F, O_U2F, O_SEL, O_DDX, O_DDY, O_IDX, O_TEX, O_JNONE, O_JANY, O_JMP };
#define TRUE_ 0xFFFFFFFFu

/* ---------------------------------------------------------------- 1. tokens ---- */
enum { K_END, K_ID, K_INT, K_UINT, K_FLT, K_P };
struct tok { unsigned char k; int line, id; union { int i; unsigned u; float f; } v; };
#define P2(a, b) ((a) | (b) << 8)
#define P3(a, b, c) ((a) | (b) << 8 | (c) << 16)
enum { CB = 0x40000000 };                                 /* a register number with this bit is a constant */
struct iop { int op, d, a, b, c; };
struct var { int name; struct gty t; int n, *cur; int level, ser, sampler; };
struct val { struct gty t; int n, *r; struct var *v; int *ix; int dyn, stride, count; };
struct fnp { int name, q; struct gty t; };
struct fn { int name, np, body; struct gty ret; struct fnp p[24]; };
struct sdef { int name, nf; struct { int name; struct gty t; int off; } f[40]; int size; };
struct live { struct var act, cont; int fn, once; struct var *ret; int vbase; };
struct jrec { struct var *v; int ix, old; };
struct cse { int op, a, b, c, r, next; };
struct mac { int name, fn, np, par[16], busy, nb; struct tok *body; };
struct snap { int nop, npro, nreg, ncse, nj, nvar, ser, pos, nloop, ntex, nlive; };
struct blk { struct blk *next; };
static struct C {
    jmp_buf jb; char *err; unsigned errn; struct blk *mem; char *at; size_t left;
    char **sym; int nsym, csym, *shash;
    struct tok *t; int nt, ct, pos;
    struct mac *mac; int nmac, cmac;
    struct iop *op, *pro; int nop, cop, npro, cpro;
    int *kind, *def, nreg, creg;                          /* kind: 0 changes by lane, 1 uniform, 2 a raw uniform; def: the op that made it, for joining a multiply and an add */
    unsigned *kb; int nk, ck;
    struct cse *cs; int ncse, ccse, *chash;
    struct jrec *j; int nj, cj;
    struct var **var; int nvar, cvar, nglob, ser;
    struct live live[40]; int nlive;
    int (*loop)[2], nloop, cloop;
    struct glsl_tex *tex; int ntex, ctex;
    struct fn *fn; int nfn, cfn; struct sdef *sd; int nsd, csd;
    struct glsl_io *uni, *in, *out; int nuni, cuni, nin, cin, nout, cout, slots;
    int frag, es3, depth; struct var *kill; struct var *vpos, *vpsize, *vcolor, *vdata, *vfragz; struct var *vfc, *vff, *vpc, *vvid, *viid;
} *c;

static _Noreturn void fail_at(int line, const char *m, const char *what) { snprintf(c->err, c->errn, "ERROR: 0:%d: %s%s%s", line, m, what ? ": " : "", what ? what : ""); longjmp(c->jb, 1); }
static _Noreturn void fail(const char *m, const char *what) { fail_at(c->pos < c->nt ? c->t[c->pos].line : 0, m, what); }
static void *al(size_t n) {
    n = (n + 15) & ~(size_t)15;
    if (n > c->left) {
        size_t z = n > 65536 ? n : 65536; struct blk *b = malloc(z + 16); if (!b) fail_at(0, "out of memory", 0);
        b->next = c->mem; c->mem = b; c->at = (char *)b + 16; c->left = z;
    }
    void *p = c->at; c->at += n; c->left -= n; memset(p, 0, n); return p;
}
static void *grow_(void *p, int n, int *cap, size_t z) { if (n < *cap) return p; int k = *cap ? *cap * 2 : 64; void *q = al((size_t)k * z); if (n) memcpy(q, p, (size_t)n * z); *cap = k; return q; }
#define GROW(p, n, cap) ((p) = grow_((p), (n), &(cap), sizeof *(p)))
static int intern(const char *s, int n) {
    unsigned h = 2166136261u; for (int i = 0; i < n; i++) h = (h ^ (unsigned char)s[i]) * 16777619u;
    for (unsigned k = h & 8191;; k = (k + 1) & 8191) {
        int e = c->shash[k];
        if (!e) { if (c->nsym > 7000) fail_at(0, "too many names", 0); GROW(c->sym, c->nsym, c->csym); char *d = al((size_t)n + 1); memcpy(d, s, (size_t)n); c->sym[c->nsym] = d; c->shash[k] = ++c->nsym; return c->nsym - 1; }
        if (!strncmp(c->sym[e - 1], s, (size_t)n) && !c->sym[e - 1][n]) return e - 1;
    }
}
static int isid(int x) { return (x >= 'a' && x <= 'z') || (x >= 'A' && x <= 'Z') || x == '_' || (x >= '0' && x <= '9'); }
static int isnum(int x) { return x >= '0' && x <= '9'; }
/* one token of s[i..n); 0 at the end of the line or text. Comments and joined lines are gone before this runs. */
static int lex(const char *s, int n, int *ip, int line, struct tok *t) {
    int i = *ip; while (i < n && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\f' || s[i] == '\v')) i++;
    if (i >= n || s[i] == '\n') { *ip = i; return 0; }
    memset(t, 0, sizeof *t); t->line = line; int a = i;
    if (isnum(s[i]) || (s[i] == '.' && i + 1 < n && isnum(s[i + 1]))) {
        char b[64]; int hex = s[i] == '0' && i + 1 < n && (s[i + 1] | 32) == 'x', flt = 0;
        if (hex) { i += 2; while (i < n && (isnum(s[i]) || ((s[i] | 32) >= 'a' && (s[i] | 32) <= 'f'))) i++; }
        else while (i < n && (isnum(s[i]) || s[i] == '.' || (s[i] | 32) == 'e' || ((s[i] == '+' || s[i] == '-') && (s[i - 1] | 32) == 'e'))) { if (!isnum(s[i])) flt = 1; i++; }
        int l = i - a < 63 ? i - a : 63; memcpy(b, s + a, (size_t)l); b[l] = 0;
        if (flt || (i < n && (s[i] | 32) == 'f' && !hex)) { t->k = K_FLT; t->v.f = strtof(b, 0); if (i < n && (s[i] | 32) == 'f') i++; }
        else { t->k = K_INT; t->v.u = (unsigned)strtoul(b, 0, 0); if (i < n && (s[i] | 32) == 'u') { t->k = K_UINT; i++; } }
    } else if (isid(s[i])) { while (i < n && isid(s[i])) i++; t->k = K_ID; t->id = intern(s + a, i - a); }
    else {
        static const int two[] = { P2('<', '='), P2('>', '='), P2('=', '='), P2('!', '='), P2('&', '&'), P2('|', '|'), P2('^', '^'), P2('+', '+'), P2('-', '-'), P2('+', '='), P2('-', '='), P2('*', '='), P2('/', '='), P2('%', '='), P2('&', '='), P2('|', '='), P2('^', '='), P2('<', '<'), P2('>', '>') };
        t->k = K_P; t->id = (unsigned char)s[i++];
        if (i < n) for (unsigned k = 0; k < sizeof two / sizeof *two; k++) if (two[k] == P2(t->id, (unsigned char)s[i])) { t->id = two[k]; i++; if ((t->id == P2('<', '<') || t->id == P2('>', '>')) && i < n && s[i] == '=') { t->id |= '=' << 16; i++; } break; }
    }
    *ip = i; return 1;
}
static void put(struct tok t) { if (c->nt > 400000) fail_at(t.line, "the shader is too long", 0); GROW(c->t, c->nt, c->ct); c->t[c->nt++] = t; }
static struct mac *mac_of(int id) { for (int i = c->nmac - 1; i >= 0; i--) if (c->mac[i].name == id) return &c->mac[i]; return 0; }
static struct tok *expand(struct tok *in, int n, int *on) {    /* every macro in in[0..n) */
    struct tok *o = 0; int no = 0, co = 0; if (++c->depth > 60) fail_at(n ? in->line : 0, "macros nested too deep", 0);
    for (int i = 0; i < n; i++) {
        struct mac *m = in[i].k == K_ID ? mac_of(in[i].id) : 0;
        if (!m || m->busy || (m->fn && (i + 1 >= n || in[i + 1].k != K_P || in[i + 1].id != '('))) { GROW(o, no, co); o[no++] = in[i]; continue; }
        struct tok *b = m->body; int nb = m->nb, line = in[i].line;
        if (m->fn) {
            struct tok *av[16]; int an[16], na = 0, d = 0, s = i + 2, k = s;
            for (;; k++) {
                if (k >= n) fail_at(line, "a macro call is not closed", c->sym[m->name]);
                if (in[k].k != K_P) continue;
                int p = in[k].id; if (p == '(' || p == '[') d++; else if ((p == ')' || p == ']') && d) d--;
                else if (!d && (p == ',' || p == ')')) { if (na == 16) fail_at(line, "too many macro arguments", 0); av[na] = expand(in + s, k - s, &an[na]); na++; s = k + 1; if (p == ')') break; }
            }
            if (na != m->np && !(m->np == 0 && na == 1 && !an[0])) fail_at(line, "wrong number of macro arguments", c->sym[m->name]);
            i = k; struct tok *r = 0; int nr = 0, cr = 0;
            for (int q = 0; q < nb; q++) {
                int a = -1; if (b[q].k == K_ID) for (int z = 0; z < m->np; z++) if (m->par[z] == b[q].id) a = z;
                if (a < 0) { GROW(r, nr, cr); r[nr++] = b[q]; } else for (int z = 0; z < an[a]; z++) { GROW(r, nr, cr); r[nr++] = av[a][z]; }
            }
            b = r; nb = nr;
        }
        m->busy = 1; int ne; struct tok *e = expand(b, nb, &ne); mac_of(m->name)->busy = 0;
        if (no + ne > 400000) fail_at(line, "a macro grows too long", 0);
        for (int q = 0; q < ne; q++) { GROW(o, no, co); o[no] = e[q]; o[no++].line = line; }
    }
    c->depth--; *on = no; return o;
}
/* #if's sums */
static struct tok *pe, *pend;
static int pp_is(int p) { if (pe < pend && pe->k == K_P && pe->id == p) { pe++; return 1; } return 0; }
static int pp_bin(int lv);
static int pp_un(void) {
    if (pp_is('!')) return !pp_un();
    if (pp_is('-')) return (int)(0u - (unsigned)pp_un());
    if (pp_is('+')) return pp_un();
    if (pp_is('~')) return ~pp_un();
    if (pp_is('(')) { int v = pp_bin(0); pp_is(')'); return v; }
    if (pe < pend) { struct tok *t = pe++; return t->k == K_INT || t->k == K_UINT ? t->v.i : t->k == K_FLT ? (int)t->v.f : 0; }
    return 0;
}
static int pp_bin(int lv) {
    static const int ops[10][4] = { { P2('|', '|') }, { P2('&', '&') }, { '|' }, { '^' }, { '&' }, { P2('=', '='), P2('!', '=') }, { '<', '>', P2('<', '='), P2('>', '=') }, { P2('<', '<'), P2('>', '>') }, { '+', '-' }, { '*', '/', '%' } };
    if (lv == 10) return pp_un();
    int a = pp_bin(lv + 1);
    for (;;) {
        int o = 0; for (int k = 0; k < 4 && !o; k++) if (ops[lv][k] && pp_is(ops[lv][k])) o = ops[lv][k];
        if (!o) return a;
        int b = pp_bin(lv + 1);
        switch (o) {
        case P2('|', '|'): a = a || b; break; case P2('&', '&'): a = a && b; break; case '|': a |= b; break; case '^': a ^= b; break; case '&': a &= b; break;
        case P2('=', '='): a = a == b; break; case P2('!', '='): a = a != b; break; case '<': a = a < b; break; case '>': a = a > b; break; case P2('<', '='): a = a <= b; break; case P2('>', '='): a = a >= b; break;
        case P2('<', '<'): a = (int)((unsigned)a << (b & 31)); break; case P2('>', '>'): a >>= b & 31; break; case '+': a = (int)((unsigned)a + (unsigned)b); break; case '-': a = (int)((unsigned)a - (unsigned)b); break; case '*': a = (int)((unsigned)a * (unsigned)b); break;
        case '/': a = b && b != -1 ? a / b : 0; break; default: a = b && b != -1 ? a % b : 0;
        }
    }
}
static void define(const char *name, int v) { GROW(c->mac, c->nmac, c->cmac); struct mac *m = &c->mac[c->nmac++]; memset(m, 0, sizeof *m); m->name = intern(name, (int)strlen(name)); m->body = al(sizeof(struct tok)); m->body->k = K_INT; m->body->v.i = v; m->nb = 1; }
static void preprocess(const char *src, int n) {
    char *s = al((size_t)n + 2); int m = 0, lines = 0;         /* comments to a space, a line joined by \ to one; the newlines it swallowed go after it */
    for (int i = 0; i < n; i++) {
        if (src[i] == '\\' && i + 1 < n && (src[i + 1] == '\n' || (src[i + 1] == '\r' && i + 2 < n && src[i + 2] == '\n'))) { i += src[i + 1] == '\r' ? 2 : 1; lines++; continue; }
        if (src[i] == '/' && i + 1 < n && src[i + 1] == '/') { while (i < n && src[i] != '\n') i++; i--; continue; }
        if (src[i] == '/' && i + 1 < n && src[i + 1] == '*') { i += 2; while (i + 1 < n && !(src[i] == '*' && src[i + 1] == '/')) { if (src[i] == '\n') lines++; i++; } i++; s[m++] = ' '; continue; }
        s[m++] = src[i]; (void)lines;
    }
    s[m] = 0; n = m;
    struct tok *run = 0, t; int nr = 0, cr = 0, line = 1, i = 0, nif = 0; unsigned char on[64], done[64]; int live = 1;
    static const char *const D[] = { "define", "undef", "if", "ifdef", "ifndef", "elif", "else", "endif", "version", "extension", "pragma", "error", "line" };
    int dir[13], iddef = intern("defined", 7); for (int k = 0; k < 13; k++) dir[k] = intern(D[k], (int)strlen(D[k]));
    while (i < n) {
        int a = i; while (a < n && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r')) a++;
        if (a < n && s[a] == '#') {
            int ne; struct tok *e = expand(run, nr, &ne); for (int q = 0; q < ne; q++) put(e[q]);
            nr = 0; i = a + 1; int d = -1; if (lex(s, n, &i, line, &t) && t.k == K_ID) for (int k = 0; k < 13; k++) if (dir[k] == t.id) d = k;
            struct tok *l = 0; int nl = 0, cl = 0, after = i;
            while (d >= 0 && d != 11 && lex(s, n, &i, line, &t)) { GROW(l, nl, cl); l[nl++] = t; }
            int up = nif ? on[nif - 1] : 1; (void)up;
            if (d == 2 || d == 5) { int w = 0; for (int q = 0; q < nl; q++) { if (l[q].k == K_ID && l[q].id == iddef) { int par = q + 1 < nl && l[q + 1].k == K_P && l[q + 1].id == '('; int x = q + 1 + par; t = l[q]; t.k = K_INT; t.v.i = x < nl && l[x].k == K_ID && mac_of(l[x].id) != 0; q = x + par; l[w++] = t; } else l[w++] = l[q]; } nl = w; }
            int outer = 1; for (int q = 0; q + 1 < nif; q++) outer &= on[q];
            if (d == 2 || d == 3 || d == 4) {
                if (nif == 64) fail_at(line, "#if nested too deep", 0);
                int v = 0; if (live) { if (d == 2) { int k; struct tok *x = expand(l, nl, &k); pe = x; pend = x + k; v = pp_bin(0) != 0; } else v = (nl && l[0].k == K_ID && mac_of(l[0].id) != 0) == (d == 3); }
                on[nif] = (unsigned char)v; done[nif++] = (unsigned char)v;
            } else if (d == 5 || d == 6) {
                if (!nif) fail_at(line, "#else without #if", 0);
                int v = !done[nif - 1]; if (v && d == 5 && outer) { int k; struct tok *x = expand(l, nl, &k); pe = x; pend = x + k; v = pp_bin(0) != 0; }
                on[nif - 1] = (unsigned char)v; done[nif - 1] |= (unsigned char)v;
            } else if (d == 7) { if (!nif) fail_at(line, "#endif without #if", 0); nif--; }
            else if (live && d == 0 && nl && l[0].k == K_ID) {
                struct mac x; memset(&x, 0, sizeof x); x.name = l[0].id; int q = 1, z = after;
                while (z < n && (s[z] == ' ' || s[z] == '\t')) z++;
                z += (int)strlen(c->sym[x.name]);                /* F(a) is a macro with arguments only with no space before the ( */
                if (z < n && s[z] == '(') { x.fn = 1; q = 2; while (q < nl && !(l[q].k == K_P && l[q].id == ')')) { if (l[q].k == K_ID) { if (x.np == 16) fail_at(line, "too many macro arguments", 0); x.par[x.np++] = l[q].id; } q++; } q++; }
                x.body = l + (q < nl ? q : nl); x.nb = q < nl ? nl - q : 0;
                struct mac *o = mac_of(x.name); if (!o) { GROW(c->mac, c->nmac, c->cmac); o = &c->mac[c->nmac++]; }
                *o = x;
            } else if (live && d == 1 && nl) { struct mac *o = mac_of(l[0].id); if (o) *o = c->mac[--c->nmac]; }
            else if (live && d == 11) { int e2 = after; while (e2 < n && s[e2] != '\n') e2++; char b[80]; int k = e2 - after < 79 ? e2 - after : 79; memcpy(b, s + after, (size_t)k); b[k] = 0; fail_at(line, "#error", b); }
            live = 1; for (int q = 0; q < nif; q++) live &= on[q];
            while (i < n && s[i] != '\n') i++;
        } else if (live) while (lex(s, n, &i, line, &t)) { GROW(run, nr, cr); run[nr++] = t; }
        else while (i < n && s[i] != '\n') i++;
        if (i < n) i++;
        line++;
    }
    if (nif) fail_at(line, "#if without #endif", 0);
    int ne; struct tok *e = expand(run, nr, &ne); for (int q = 0; q < ne; q++) put(e[q]);
    memset(&t, 0, sizeof t); t.line = line; put(t); put(t);
}

/* ---------------------------------------------------------------- 2. registers and operations ---- */
static int newreg(int kind) { if (c->nreg == c->creg) { int k = c->creg; GROW(c->kind, c->nreg, k); GROW(c->def, c->nreg, c->creg); } c->kind[c->nreg] = kind; c->def[c->nreg] = -1; return c->nreg++; }
static int kbit(unsigned u) {
    for (int i = c->nk - 1; i >= 0 && i > c->nk - 400; i--) if (c->kb[i] == u) return CB | i;
    GROW(c->kb, c->nk, c->ck); c->kb[c->nk] = u; return CB | c->nk++;
}
static int kf(float f) { union { float f; unsigned u; } x; x.f = f; return kbit(x.u); }
static int ki(int i) { return kbit((unsigned)i); }
static int isk(int r) { return (r & CB) != 0; }
static unsigned ku(int r) { return c->kb[r & ~CB]; }
static float kfv(int r) { union { float f; unsigned u; } x; x.u = ku(r); return x.f; }
static int isf(int r, float f) { return isk(r) && kfv(r) == f; }
static int isb(int r, unsigned u) { return isk(r) && ku(r) == u; }
static void run1(const struct glsl_op *op, int n, glane *r, glsl_sample fn, const struct glsl_tex *tex, void *u);
static int raw(int op, int d, int a, int b, int x, int pro) {
    if (c->nop + c->npro > MAX_OPS) fail("the shader does too much", 0);
    struct iop o = { op, d, a, b, x };
    if (pro) { GROW(c->pro, c->npro, c->cpro); c->pro[c->npro++] = o; return c->npro - 1; }
    GROW(c->op, c->nop, c->cop); c->op[c->nop++] = o; return c->nop - 1;
}
static int emit(int op, int a, int b, int x) {
    int nin = op == O_SEL || op == O_FMAD || op == O_FNMS ? 3 : b >= 0 ? 2 : 1;
    if (isk(a) && (nin < 2 || isk(b)) && (nin < 3 || isk(x))) {    /* all constant: run it now */
        static glane k[4]; struct glsl_op o = { (unsigned short)op, 3, 0, 1, 2 };
        for (int l = 0; l < N; l++) { k[0].u[l] = ku(a); k[1].u[l] = nin > 1 ? ku(b) : 0; k[2].u[l] = nin > 2 ? ku(x) : 0; }
        run1(&o, 1, k, 0, 0, 0); return kbit(k[3].u[0]);
    }
    if ((op == O_FADD || op == O_FMUL || op == O_FMIN || op == O_FMAX || op == O_IADD || op == O_IMUL || op == O_AND || op == O_OR || op == O_XOR || op == O_IEQ || op == O_FEQ) && a > b) { int t = a; a = b; b = t; }   /* a constant goes second */
    switch (op) {
    case O_FADD: if (isf(b, 0)) return a; break;
    case O_FSUB: if (isf(b, 0)) return a; if (isf(a, 0)) return emit(O_FNEG, b, -1, -1); break;
    case O_FMUL: if (isf(b, 1)) return a; if (isf(b, 0)) return kf(0); if (isf(b, -1)) return emit(O_FNEG, a, -1, -1); break;
    case O_FDIV: if (isk(b) && kfv(b) != 0) return emit(O_FMUL, a, kf(1.0f / kfv(b)), -1); if (isf(a, 0)) return a; break;
    case O_POW: if (isf(b, 1)) return a; if (isf(b, 2)) return emit(O_FMUL, a, a, -1); if (isf(b, 0.5f)) return emit(O_SQRT, a, -1, -1); break;
    case O_FMAD: if (isf(a, 0) || isf(b, 0)) return x; if (isf(x, 0)) return emit(O_FMUL, a, b, -1); if (isf(b, 1)) return emit(O_FADD, a, x, -1); if (isf(a, 1)) return emit(O_FADD, b, x, -1); break;
    case O_FNMS: if (isf(a, 0) || isf(b, 0)) return x; break;
    case O_IADD: case O_XOR: case O_SHL: case O_SHR: case O_USHR: if (isb(b, 0)) return a; break;
    case O_IMUL: if (isb(b, 1)) return a; if (isb(b, 0)) return b; break;
    case O_AND: if (a == b || isb(b, TRUE_)) return a; if (isb(b, 0)) return b; break;
    case O_OR: if (a == b || isb(b, 0)) return a; if (isb(b, TRUE_)) return b; break;
    case O_ANDN: if (isb(a, 0) || isb(b, 0)) return a; if (isb(b, TRUE_) || a == b) return ki(0); if (isb(a, TRUE_)) return emit(O_NOT, b, -1, -1); break;
    case O_SEL: if (isk(a)) return ku(a) ? b : x; if (b == x) return b; if (isb(b, 0)) return emit(O_ANDN, x, a, -1); if (isb(x, 0)) return emit(O_AND, a, b, -1); if (isb(b, TRUE_)) return emit(O_OR, a, x, -1); break;
    case O_NOT: if (c->def[a] >= 0 && c->cs[c->def[a]].op == O_NOT) return c->cs[c->def[a]].a; break;
    case O_FNEG: if (c->def[a] >= 0 && c->cs[c->def[a]].op == O_FNEG) return c->cs[c->def[a]].a; break;
    }
    if (op == O_FADD || op == O_FSUB) {                             /* a multiply feeding an add is one operation */
        struct cse *d;
        if (!isk(b) && c->def[b] >= 0 && (d = &c->cs[c->def[b]])->op == O_FMUL) return emit(op == O_FADD ? O_FMAD : O_FNMS, d->a, d->b, a);
        if (op == O_FADD && !isk(a) && c->def[a] >= 0 && (d = &c->cs[c->def[a]])->op == O_FMUL) return emit(O_FMAD, d->a, d->b, b);
    }
    unsigned h = ((unsigned)op * 31 + (unsigned)a) * 2654435761u; h = (h ^ (unsigned)b * 40503u ^ (unsigned)x * 65599u); h = (h ^ h >> 15) & 16383;
    for (int e = c->chash[h]; e; e = c->cs[e - 1].next) { struct cse *q = &c->cs[e - 1]; if (q->op == op && q->a == a && q->b == b && q->c == x) return q->r; }
    int uni = op != O_DDX && op != O_DDY && (isk(a) || c->kind[a]) && (nin < 2 || isk(b) || c->kind[b]) && (nin < 3 || isk(x) || c->kind[x]);
    int d = newreg(uni); raw(op, d, a, b, x, uni);
    GROW(c->cs, c->ncse, c->ccse); c->cs[c->ncse] = (struct cse){ op, a, b, x, d, c->chash[h] }; c->def[d] = c->ncse++; c->chash[h] = c->ncse;
    return d;
}
static void cse_cut(int n) {                                        /* forget what was worked out since: its block may not have run */
    while (c->ncse > n) {
        struct cse *q = &c->cs[--c->ncse]; unsigned h = ((unsigned)q->op * 31 + (unsigned)q->a) * 2654435761u; h = (h ^ (unsigned)q->b * 40503u ^ (unsigned)q->c * 65599u); h = (h ^ h >> 15) & 16383;
        c->chash[h] = q->next; if (q->r < c->nreg) c->def[q->r] = -1;
    }
}
#define E1(o, a) emit(o, a, -1, -1)
#define E2(o, a, b) emit(o, a, b, -1)
#define SEL(m, a, b) emit(O_SEL, m, a, b)

/* ---- variables: which registers hold them now ---- */
static void setreg(struct var *v, int ix, int r) { if (v->cur[ix] == r) return; GROW(c->j, c->nj, c->cj); c->j[c->nj++] = (struct jrec){ v, ix, v->cur[ix] }; v->cur[ix] = r; }
static void assign1(struct var *v, int ix, int r) {
    int m = kbit(TRUE_);
    for (int k = c->nlive - 1; k > v->level; k--) m = emit(O_AND, emit(O_AND, m, c->live[k].act.cur[0], -1), c->live[k].cont.cur[0], -1);
    setreg(v, ix, SEL(m, r, v->cur[ix]));
}
static void undo(int mark) { while (c->nj > mark) { struct jrec *q = &c->j[--c->nj]; q->v->cur[q->ix] = q->old; } }
struct chg { struct var *v; int ix, r; };
/* what changed since mark in variables older than ser, with their registers now; the old ones are put back */
static int changes(int mark, int ser, struct chg **out) {
    int n = 0; struct chg *g = al((size_t)(c->nj - mark + 1) * sizeof *g);
    for (int i = mark; i < c->nj; i++) { struct jrec *q = &c->j[i]; if (q->v->ser >= ser) continue; int k = 0; while (k < n && !(g[k].v == q->v && g[k].ix == q->ix)) k++; if (k == n) g[n++] = (struct chg){ q->v, q->ix, q->v->cur[q->ix] }; }
    undo(mark); *out = g; return n;
}
static struct var *newvar(int name, struct gty t, int n, int global) {
    struct var *v = al(sizeof *v); v->name = name; v->t = t; v->n = n; v->cur = al((size_t)(n ? n : 1) * sizeof(int)); v->level = global ? -1 : c->nlive - 1; v->ser = c->ser++; v->sampler = -1;
    for (int i = 0; i < n; i++) v->cur[i] = CB;
    GROW(c->var, c->nvar, c->cvar); c->var[c->nvar++] = v; return v;
}
static void flagvar(struct var *v, int level) { memset(v, 0, sizeof *v); v->n = 1; v->cur = al(sizeof(int)); v->cur[0] = kbit(TRUE_); v->level = level; v->ser = c->ser++; }
static void enter(int fn, int vbase) { if (c->nlive == 40) fail("calls nested too deep", 0); struct live *l = &c->live[c->nlive]; flagvar(&l->act, c->nlive - 1); flagvar(&l->cont, c->nlive - 1); l->fn = fn; l->once = 0; l->ret = 0; l->vbase = vbase; c->nlive++; }
static struct snap snapshot(void) { return (struct snap){ c->nop, c->npro, c->nreg, c->ncse, c->nj, c->nvar, c->ser, c->pos, c->nloop, c->ntex, c->nlive }; }
static void rollback(struct snap s) { undo(s.nj); cse_cut(s.ncse); c->nop = s.nop; c->npro = s.npro; c->nreg = s.nreg; c->nvar = s.nvar; c->ser = s.ser; c->pos = s.pos; c->nloop = s.nloop; c->ntex = s.ntex; c->nlive = s.nlive; }

/* ---------------------------------------------------------------- 3. types and values ---- */
static const char *const TY[] = { "void", "float", "int", "uint", "bool", "vec2", "vec3", "vec4", "ivec2", "ivec3", "ivec4", "uvec2", "uvec3", "uvec4", "bvec2", "bvec3", "bvec4", "mat2", "mat3", "mat4", "mat2x2", "mat2x3", "mat2x4", "mat3x2", "mat3x3", "mat3x4", "mat4x2", "mat4x3", "mat4x4", "sampler2D", "samplerCube", "sampler3D", "sampler2DShadow", "sampler2DArray", 0 };
static const struct gty TT[] = { { 0, 0, 0 }, { 1, 1, 1 }, { 2, 1, 1 }, { 3, 1, 1 }, { 4, 1, 1 }, { 1, 2, 1 }, { 1, 3, 1 }, { 1, 4, 1 }, { 2, 2, 1 }, { 2, 3, 1 }, { 2, 4, 1 }, { 3, 2, 1 }, { 3, 3, 1 }, { 3, 4, 1 }, { 4, 2, 1 }, { 4, 3, 1 }, { 4, 4, 1 },
    { 1, 2, 2 }, { 1, 3, 3 }, { 1, 4, 4 }, { 1, 2, 2 }, { 1, 3, 2 }, { 1, 4, 2 }, { 1, 2, 3 }, { 1, 3, 3 }, { 1, 4, 3 }, { 1, 2, 4 }, { 1, 3, 4 }, { 1, 4, 4 }, { GT_S2D, 1, 1 }, { GT_SCUBE, 1, 1 }, { GT_S3D, 1, 1 }, { GT_S2DSH, 1, 1 }, { GT_S2DA, 1, 1 } };
enum { NTY = 34 };
enum { W_CONST = NTY, W_IN, W_OUT, W_INOUT, W_UNIFORM, W_ATTRIBUTE, W_VARYING, W_HIGHP, W_MEDIUMP, W_LOWP, W_INVARIANT, W_CENTROID, W_FLAT, W_SMOOTH, W_LAYOUT, W_PRECISION, W_STRUCT, W_IF, W_ELSE, W_FOR, W_WHILE, W_DO, W_RETURN, W_BREAK, W_CONTINUE, W_DISCARD, W_SWITCH, W_CASE, W_DEFAULT, W_TRUE, W_FALSE, W_LOCATION, W_MAIN, B_FIRST };
static const char *const WORDS[] = { "const", "in", "out", "inout", "uniform", "attribute", "varying", "highp", "mediump", "lowp", "invariant", "centroid", "flat", "smooth", "layout", "precision", "struct", "if", "else", "for", "while", "do", "return", "break", "continue", "discard", "switch", "case", "default", "true", "false", "location", "main", 0 };
enum { B_radians = B_FIRST, B_degrees, B_sin, B_cos, B_tan, B_asin, B_acos, B_atan, B_sinh, B_cosh, B_tanh, B_asinh, B_acosh, B_atanh, B_pow, B_exp, B_log, B_exp2, B_log2, B_sqrt, B_inversesqrt, B_abs, B_sign, B_floor, B_ceil, B_trunc, B_round, B_roundEven, B_fract, B_mod, B_modf, B_min, B_max, B_clamp, B_mix, B_step, B_smoothstep, B_isnan, B_isinf,
    B_length, B_distance, B_dot, B_cross, B_normalize, B_faceforward, B_reflect, B_refract, B_matrixCompMult, B_outerProduct, B_transpose, B_determinant, B_inverse, B_lessThan, B_lessThanEqual, B_greaterThan, B_greaterThanEqual, B_equal, B_notEqual, B_any, B_all, B_not, B_dFdx, B_dFdy, B_fwidth,
    B_floatBitsToInt, B_floatBitsToUint, B_intBitsToFloat, B_uintBitsToFloat, B_texture2D, B_texture2DProj, B_texture2DLod, B_texture2DLodEXT, B_texture2DGradEXT, B_textureCube, B_textureCubeLod, B_textureCubeLodEXT, B_textureCubeGradEXT, B_texture, B_textureLod, B_textureGrad, B_textureProj, B_textureOffset, B_texelFetch, B_textureSize, B_LAST };
static const char *const BUILT[] = { "radians", "degrees", "sin", "cos", "tan", "asin", "acos", "atan", "sinh", "cosh", "tanh", "asinh", "acosh", "atanh", "pow", "exp", "log", "exp2", "log2", "sqrt", "inversesqrt", "abs", "sign", "floor", "ceil", "trunc", "round", "roundEven", "fract", "mod", "modf", "min", "max", "clamp", "mix", "step", "smoothstep", "isnan", "isinf",
    "length", "distance", "dot", "cross", "normalize", "faceforward", "reflect", "refract", "matrixCompMult", "outerProduct", "transpose", "determinant", "inverse", "lessThan", "lessThanEqual", "greaterThan", "greaterThanEqual", "equal", "notEqual", "any", "all", "not", "dFdx", "dFdy", "fwidth",
    "floatBitsToInt", "floatBitsToUint", "intBitsToFloat", "uintBitsToFloat", "texture2D", "texture2DProj", "texture2DLod", "texture2DLodEXT", "texture2DGradEXT", "textureCube", "textureCubeLod", "textureCubeLodEXT", "textureCubeGradEXT", "texture", "textureLod", "textureGrad", "textureProj", "textureOffset", "texelFetch", "textureSize", 0 };

static struct tok *cur_(void) { return &c->t[c->pos]; }
static int isp(int p) { struct tok *t = cur_(); return t->k == K_P && t->id == p; }
static int isw(int w) { struct tok *t = cur_(); return t->k == K_ID && t->id == w; }
static int eat(int p) { if (isp(p)) { c->pos++; return 1; } return 0; }
static int eatw(int w) { if (isw(w)) { c->pos++; return 1; } return 0; }
static void want(int p) { if (!eat(p)) { char b[8] = { (char)p, 0 }; fail("syntax error, expected", b); } }
static int ident(void) { struct tok *t = cur_(); if (t->k != K_ID) fail("syntax error, expected a name", 0); c->pos++; return t->id; }
static struct gty ty(int base, int rows, int cols) { return (struct gty){ (unsigned char)base, (unsigned char)rows, (unsigned char)cols, 0, 0 }; }
static int elem(const struct gty *t) { return t->base == GT_STRUCT ? c->sd[t->st].size : t->rows * t->cols; }
static int comps(const struct gty *t) { int n = elem(t); if (t->arr) { if (t->arr > 4096 || n * t->arr > 65536) fail("an array is too big", 0); n *= t->arr; } return n; }
int glsl_comps(const struct gty *t) { return t->rows * t->cols * (t->arr ? t->arr : 1); }
static int sampler(const struct gty *t) { return t->base >= GT_S2D && t->base <= GT_S2DA; }
static struct sdef *sd_of(int name) { for (int i = 0; i < c->nsd; i++) if (c->sd[i].name == name) return &c->sd[i]; return 0; }
static struct val mk(struct gty t) { struct val v; memset(&v, 0, sizeof v); v.t = t; v.n = comps(&t); v.r = al((size_t)(v.n ? v.n : 1) * sizeof(int)); v.dyn = -1; return v; }
static struct val fval(int base, int r) { struct val v = mk(ty(base, 1, 1)); v.r[0] = r; return v; }
static int at(const struct val *v, int i) { return v->r[v->n == 1 ? 0 : i]; }
static int to_base(int r, int from, int to) {
    if (from == to || to == GT_VOID) return r;
    if (to == GT_BOOL) return from == GT_FLOAT ? E2(O_FNE, r, kf(0)) : E1(O_NOT, E2(O_IEQ, r, ki(0)));
    if (from == GT_BOOL) return E2(O_AND, r, to == GT_FLOAT ? kf(1) : ki(1));
    if (to == GT_FLOAT) return E1(from == GT_UINT ? O_U2F : O_I2F, r);
    if (from == GT_FLOAT) return E1(to == GT_UINT ? O_F2U : O_F2I, r);
    return r;
}
static struct val conv(struct val v, int base) { if (v.t.base == base || v.t.base >= GT_S2D) return v; struct val o = mk(v.t); for (int i = 0; i < v.n; i++) o.r[i] = to_base(v.r[i], v.t.base, base); o.t.base = (unsigned char)base; return o; }
static struct val rval(struct val v) { v.v = 0; v.dyn = -1; return v; }
static struct val map1(int op, struct val a) { struct val o = mk(a.t); for (int i = 0; i < a.n; i++) o.r[i] = E1(op, a.r[i]); return o; }
static struct val map2(int op, struct val a, struct val b) {
    struct val o = mk(a.n >= b.n ? a.t : b.t); if (a.n != b.n && a.n != 1 && b.n != 1) fail("sizes do not match in an operation", 0);
    for (int i = 0; i < o.n; i++) o.r[i] = E2(op, at(&a, i), at(&b, i)); return o;
}
static struct val map3(int op, struct val a, struct val b, struct val x) {
    struct val o = mk(a.n >= b.n && a.n >= x.n ? a.t : b.n >= x.n ? b.t : x.t);
    if ((a.n != o.n && a.n != 1) || (b.n != o.n && b.n != 1) || (x.n != o.n && x.n != 1)) fail("sizes do not match in an operation", 0);
    for (int i = 0; i < o.n; i++) o.r[i] = emit(op, at(&a, i), at(&b, i), at(&x, i)); return o;
}
static int dotn(const int *a, int sa, const int *b, int sb, int n) { int s = E2(O_FMUL, a[0], b[0]); for (int i = 1; i < n; i++) s = E2(O_FADD, s, E2(O_FMUL, a[i * sa], b[i * sb])); return s; }
static int dot(struct val a, struct val b) { if (a.n != b.n) fail("sizes do not match in dot", 0); return dotn(a.r, 1, b.r, 1, a.n); }
static struct val scale(struct val a, int s) { return map2(O_FMUL, a, fval(GT_FLOAT, s)); }
static struct val matmul(struct val a, struct val b) {              /* columns first, as GLSL keeps them */
    int ar = a.t.cols > 1 ? a.t.rows : 1, ac = a.t.cols > 1 ? a.t.cols : a.t.rows, br = b.t.rows, bc = b.t.cols;
    if (b.t.cols == 1 && a.t.cols > 1) bc = 1;
    if (ac != br) fail("sizes do not match in a matrix multiply", 0);
    struct val o = mk(a.t.cols == 1 ? ty(GT_FLOAT, bc, 1) : ty(GT_FLOAT, ar, bc));
    for (int k = 0; k < bc; k++) for (int r = 0; r < ar; r++) o.r[k * ar + r] = dotn(a.r + r, a.t.cols > 1 ? ar : 1, b.r + k * br, 1, ac);
    return o;
}
static struct val compare(int p, struct val a, struct val b) {      /* lane masks, piece by piece */
    if (a.t.base != b.t.base) { if (a.t.base == GT_FLOAT) b = conv(b, GT_FLOAT); else if (b.t.base == GT_FLOAT) a = conv(a, GT_FLOAT); }
    int f = a.t.base == GT_FLOAT, u = a.t.base == GT_UINT; struct val o;
    if (p == '>' || p == P2('>', '=')) { struct val t = a; a = b; b = t; p = p == '>' ? '<' : P2('<', '='); }
    if (p == '<') o = map2(f ? O_FLT : u ? O_ULT : O_ILT, a, b); else if (p == P2('<', '=')) o = map2(f ? O_FLE : u ? O_ULE : O_ILE, a, b);
    else { o = map2(f ? (p == P2('=', '=') ? O_FEQ : O_FNE) : O_IEQ, a, b); if (!f && p != P2('=', '=')) o = map1(O_NOT, o); }
    o.t.base = GT_BOOL; return o;
}
static struct val arith(int p, struct val a, struct val b) {
    a = rval(a); b = rval(b);
    if (a.t.base != b.t.base && p != P2('<', '<') && p != P2('>', '>')) { if (a.t.base == GT_FLOAT) b = conv(b, GT_FLOAT); else if (b.t.base == GT_FLOAT) a = conv(a, GT_FLOAT); }
    int f = a.t.base == GT_FLOAT, u = a.t.base == GT_UINT;
    if (a.t.base > GT_UINT || a.t.arr || b.t.arr || a.t.base == GT_VOID) fail("wrong types in an operation", 0);
    switch (p) {
    case '+': return map2(f ? O_FADD : O_IADD, a, b); case '-': return map2(f ? O_FSUB : O_ISUB, a, b);
    case '*': if (f && (a.t.cols > 1 || b.t.cols > 1) && a.n > 1 && b.n > 1) return matmul(a, b); return map2(f ? O_FMUL : O_IMUL, a, b);
    case '/': return map2(f ? O_FDIV : u ? O_UDIV : O_IDIV, a, b); case '%': return map2(u ? O_UMOD : O_IMOD, a, b);
    case '&': return map2(O_AND, a, b); case '|': return map2(O_OR, a, b); case '^': return map2(O_XOR, a, b);
    case P2('<', '<'): return map2(O_SHL, a, b); case P2('>', '>'): return map2(u ? O_USHR : O_SHR, a, b);
    }
    fail("unknown operator", 0);
}

/* ---- assignment ---- */
static void store(struct val l, struct val r) {
    if (!l.v) fail("the left of an assignment is not a variable", 0);
    if (l.t.base != r.t.base && l.t.base < GT_S2D) r = conv(r, l.t.base);
    if (r.n != l.n) fail("sizes do not match in an assignment", l.v->name >= 0 ? c->sym[l.v->name] : 0);
    if (l.dyn < 0) { for (int i = 0; i < l.n; i++) assign1(l.v, l.ix[i], r.r[i]); return; }
    for (int k = 0; k < l.count; k++) { int m = E2(O_IEQ, l.dyn, ki(k)); for (int i = 0; i < l.n; i++) { int ix = l.ix[i] + k * l.stride; assign1(l.v, ix, SEL(m, r.r[i], l.v->cur[ix])); } }
}
static struct val part(struct val v, struct gty t, int off, int n) {  /* n registers of v from off, still assignable */
    struct val o = v; o.t = t; o.n = n; o.r = v.r + off; if (v.v) o.ix = v.ix + off; return o;
}
static struct val subscript(struct val v, struct val i) {
    struct gty t = v.t; int count, st;
    if (t.arr) { count = t.arr; t.arr = 0; st = elem(&t); } else if (t.cols > 1) { count = t.cols; st = t.rows; t.cols = 1; } else { count = t.rows; st = 1; t.rows = 1; }
    i = conv(i, GT_INT); int k = i.r[0];
    if (isk(k)) { int q = (int)ku(k); if (q < 0 || q >= count) fail("an index is out of range", 0); return part(v, t, q * st, st); }
    if (v.t.base >= GT_S2D) fail("samplers and structs need a constant index", 0);
    if (v.dyn >= 0) fail("two indexes that are not constant", 0);
    int base = v.r[0], run = !isk(base) && c->kind[base] == 2; for (int q = 0; q < count * st && run; q++) run = v.r[q] == base + q;
    if (!run) {                                                     /* side by side first, so the index can reach them */
        int u = 1; for (int q = 0; q < count * st; q++) u &= isk(v.r[q]) || c->kind[v.r[q]];
        base = c->nreg; for (int q = 0; q < count * st; q++) newreg(u); for (int q = 0; q < count * st; q++) raw(O_MOV, base + q, v.r[q], -1, -1, u);
    }
    struct val o = mk(t); for (int q = 0; q < st; q++) { o.r[q] = newreg(0); raw(O_IDX, o.r[q], base + q, k, st << 16 | count, 0); }
    if (v.v) { o.v = v.v; o.ix = v.ix; o.dyn = k; o.stride = st; o.count = count; }
    return o;
}
static struct val field(struct val v, int name) {
    if (v.t.base == GT_STRUCT) { struct sdef *s = &c->sd[v.t.st]; for (int i = 0; i < s->nf; i++) if (s->f[i].name == name) return part(v, s->f[i].t, s->f[i].off, comps(&s->f[i].t)); fail("no such field", c->sym[name]); }
    const char *s = c->sym[name]; int n = (int)strlen(s); static const char set[] = "xyzwrgbastpq";
    if (n > 4 || v.t.cols > 1 || v.t.arr) fail("no such field", s);
    struct val o = mk(ty(v.t.base, n, 1)); o.v = v.v; o.dyn = v.dyn; o.stride = v.stride; o.count = v.count; if (v.v) o.ix = al(4 * sizeof(int));
    for (int i = 0; i < n; i++) { const char *q = strchr(set, s[i]); int k = q ? (int)(q - set) & 3 : 9; if (k >= v.n) fail("no such field", s); o.r[i] = v.r[k]; if (v.v) o.ix[i] = v.ix[k]; }
    return o;
}

/* ---------------------------------------------------------------- 4. the built-in functions ---- */
static int sqrt_(int a) { return E1(O_SQRT, a); }
static int tex(struct val s, int kind, const int *co, int nc, int lod, int mode, int out) {   /* out: 0 the colour, else which register; gives the first of four */
    if (!isk(s.r[0])) fail("a sampler must be known when the shader is built", 0);
    GROW(c->tex, c->ntex, c->ctex); struct glsl_tex *t = &c->tex[c->ntex++]; memset(t, 0, sizeof *t); t->slot = (int)ku(s.r[0]); t->kind = kind; t->mode = mode; (void)out;
    int d = newreg(0); newreg(0); newreg(0); newreg(0);
    int arg = raw(O_TEX, d, co[0], co[1], c->ntex - 1, 0); raw(O_NOP, -1, nc > 2 ? co[2] : -1, lod, -1, 0); (void)arg;   /* the NOP after it carries its other two inputs */
    return d;
}
static struct val texval(int d, int base) { struct val v = mk(ty(base, 4, 1)); for (int i = 0; i < 4; i++) v.r[i] = d + i; return v; }
static struct val texture_(int b, struct val *a, int n) {
    struct val s = a[0], p = conv(a[1], b == B_texelFetch ? GT_INT : GT_FLOAT); int k = s.t.base, co[3], mode = 0, lod = -1, need = k == GT_S2D ? 2 : 3;
    if (!sampler(&s.t)) fail("the first argument is not a sampler", 0);
    if (b == B_textureSize) { int z[3] = { ki(0), ki(0), ki(0) }; int d = tex(s, k, z, 2, n > 1 ? conv(a[1], GT_INT).r[0] : ki(0), 4, 0); struct val v = mk(ty(GT_INT, k == GT_S3D || k == GT_S2DA ? 3 : 2, 1)); for (int i = 0; i < v.n; i++) v.r[i] = d + i; return v; }
    if (b == B_texture2DProj || b == B_textureProj) { int w = E2(O_FDIV, kf(1), p.r[p.n - 1]); for (int i = 0; i < 3; i++) co[i] = E2(O_FMUL, p.r[i < p.n - 1 ? i : 0], w); if (n > 2) { mode = 1; lod = a[2].r[0]; } }
    else { if (p.n < need) fail("too few texture coordinates", 0); for (int i = 0; i < 3; i++) co[i] = p.r[i < p.n ? i : 0]; }
    if (b == B_texture2DLod || b == B_texture2DLodEXT || b == B_textureCubeLod || b == B_textureCubeLodEXT || b == B_textureLod) { mode = 2; lod = conv(a[2], GT_FLOAT).r[0]; }
    else if (b == B_texelFetch) { mode = 3; lod = n > 2 ? conv(a[2], GT_INT).r[0] : ki(0); }
    else if (b == B_texture2DGradEXT || b == B_textureGrad || b == B_textureCubeGradEXT) mode = 0;   /* ponytail: the pixel's own slope stands in for the one given; a size-aware one when a page shows the difference */
    else if (n > 2 && b != B_textureOffset) { mode = 1; lod = conv(a[2], GT_FLOAT).r[0]; }
    if (k == GT_S2DSH) {
        int d = tex(s, GT_S2D, co, 2, kf(0), 2, 0); return fval(GT_FLOAT, E2(O_AND, E2(O_FLE, co[2], d), kf(1)));
    }
    return texval(tex(s, k, co, need, lod, mode, 0), GT_FLOAT);
}
static struct val det_inv(struct val m, int inverse) {               /* by cofactors, 2 x 2 to 4 x 4 */
    int n = m.t.cols, det; struct val o = mk(m.t);
#define M(C_, R_) m.r[(C_) * n + (R_)]
    if (n == 2) { o.r[0] = M(1, 1); o.r[1] = E1(O_FNEG, M(0, 1)); o.r[2] = E1(O_FNEG, M(1, 0)); o.r[3] = M(0, 0); det = E2(O_FSUB, E2(O_FMUL, M(0, 0), M(1, 1)), E2(O_FMUL, M(1, 0), M(0, 1))); }
    else for (int q = 0; q < n; q++) for (int r = 0; r < n; r++) {
        int s[9], k = 0; for (int a = 0; a < n; a++) if (a != q) for (int b = 0; b < n; b++) if (b != r) s[k++] = M(a, b);
        int v; if (n == 3) v = E2(O_FSUB, E2(O_FMUL, s[0], s[3]), E2(O_FMUL, s[2], s[1]));
        else { int x = E2(O_FSUB, E2(O_FMUL, s[4], s[8]), E2(O_FMUL, s[7], s[5])), y = E2(O_FSUB, E2(O_FMUL, s[1], s[8]), E2(O_FMUL, s[7], s[2])), z = E2(O_FSUB, E2(O_FMUL, s[1], s[5]), E2(O_FMUL, s[4], s[2])); v = E2(O_FADD, E2(O_FSUB, E2(O_FMUL, s[0], x), E2(O_FMUL, s[3], y)), E2(O_FMUL, s[6], z)); }
        o.r[r * n + q] = (q + r) & 1 ? E1(O_FNEG, v) : v;
    }
    if (n > 2) { det = E2(O_FMUL, M(0, 0), o.r[0]); for (int r = 1; r < n; r++) det = E2(O_FADD, det, E2(O_FMUL, M(0, r), o.r[r * n])); }
#undef M
    if (!inverse) return fval(GT_FLOAT, det);
    return scale(o, E2(O_FDIV, kf(1), det));
}
static struct val any_all(struct val v, int op) { int r = v.r[0]; for (int i = 1; i < v.n; i++) r = E2(op, r, v.r[i]); return fval(GT_BOOL, r); }
static struct val builtin(int b, struct val *a, int n) {
    static const unsigned char need[] = { 1,1,1,1,1,1,1,1,1,1,1,1,1,1,2,1,1,1,1,1,1,1,1,1,1,1,1,1,1,2,2,2,2,3,3,2,3,1,1, 1,2,2,2,1,3,2,3,2,2,1,1,1,2,2,2,2,2,2,1,1,1,1,1,1, 1,1,1,1, 2,2,3,3,4,2,3,3,4,2,3,4,2,3,3,1 };
    if (n < need[b - B_FIRST]) fail("too few arguments", BUILT[b - B_FIRST]);
    if (b >= B_texture2D) return texture_(b, a, n);
    for (int i = 0; i < n; i++) { if (a[i].t.arr || a[i].t.base > GT_BOOL || a[i].t.base == GT_VOID) fail("wrong argument types", BUILT[b - B_FIRST]); if (!(b == B_modf && i == 1)) a[i] = rval(a[i]); }
    if (b <= B_sqrt || (b >= B_floor && b <= B_modf) || (b >= B_step && b <= B_inverse) || b == B_sign || b == B_mix || b == B_inversesqrt) for (int i = 0; i < n; i++) if (a[i].t.base != GT_BOOL && b != B_modf) a[i] = conv(a[i], GT_FLOAT);
    struct val x = a[0], y, z; int f = x.t.base == GT_FLOAT, r;
    switch (b) {
    case B_radians: return scale(x, kf(0.017453292519943295f)); case B_degrees: return scale(x, kf(57.29577951308232f));
    case B_sin: return map1(O_SIN, x); case B_cos: return map1(O_COS, x); case B_tan: return map2(O_FDIV, map1(O_SIN, x), map1(O_COS, x));
    case B_asin: return map1(O_ASIN, x); case B_acos: return map2(O_FSUB, fval(GT_FLOAT, kf(1.5707963267948966f)), map1(O_ASIN, x));
    case B_atan: return n > 1 ? map2(O_ATAN2, x, a[1]) : map1(O_ATAN, x);
    case B_sinh: case B_cosh: case B_tanh: y = map1(O_EXP2, scale(x, kf(1.4426950408889634f))); z = map2(O_FDIV, fval(GT_FLOAT, kf(1)), y); if (b == B_tanh) { x = map2(O_FMIN, map2(O_FMAX, x, fval(GT_FLOAT, kf(-20))), fval(GT_FLOAT, kf(20))); y = map1(O_EXP2, scale(x, kf(1.4426950408889634f))); z = map2(O_FDIV, fval(GT_FLOAT, kf(1)), y); return map2(O_FDIV, map2(O_FSUB, y, z), map2(O_FADD, y, z)); } return scale(map2(b == B_sinh ? O_FSUB : O_FADD, y, z), kf(0.5f));
    case B_asinh: case B_acosh: y = map1(O_SQRT, map2(b == B_asinh ? O_FADD : O_FSUB, map2(O_FMUL, x, x), fval(GT_FLOAT, kf(1)))); return scale(map1(O_LOG2, map2(O_FADD, x, y)), kf(0.6931471805599453f));
    case B_atanh: return scale(map1(O_LOG2, map2(O_FDIV, map2(O_FADD, x, fval(GT_FLOAT, kf(1))), map2(O_FSUB, fval(GT_FLOAT, kf(1)), x))), kf(0.34657359027997264f));
    case B_pow: return map2(O_POW, x, a[1]); case B_exp: return map1(O_EXP2, scale(x, kf(1.4426950408889634f))); case B_log: return scale(map1(O_LOG2, x), kf(0.6931471805599453f));
    case B_exp2: return map1(O_EXP2, x); case B_log2: return map1(O_LOG2, x); case B_sqrt: return map1(O_SQRT, x); case B_inversesqrt: return map1(O_RSQ, x);
    case B_abs: if (f) return map1(O_FABS, x); y = mk(x.t); for (int i = 0; i < x.n; i++) y.r[i] = SEL(E2(O_ILT, x.r[i], ki(0)), E2(O_ISUB, ki(0), x.r[i]), x.r[i]); return y;
    case B_sign: return map1(O_FSIGN, x); case B_floor: return map1(O_FLOOR, x); case B_ceil: return map1(O_CEIL, x); case B_trunc: return map1(O_TRUNC, x); case B_round: case B_roundEven: return map1(O_ROUND, x); case B_fract: return map1(O_FRACT, x);
    case B_mod: return map2(O_FMOD, x, a[1]); case B_modf: y = map1(O_TRUNC, x); store(a[1], y); return map2(O_FSUB, x, y);
    case B_min: case B_max: case B_clamp:
        for (int i = 1; i < n; i++) if (f && a[i].t.base != GT_FLOAT) a[i] = conv(a[i], GT_FLOAT);
        if (f) return b == B_clamp ? map2(O_FMIN, map2(O_FMAX, x, a[1]), a[2]) : map2(b == B_min ? O_FMIN : O_FMAX, x, a[1]);
        r = x.t.base == GT_UINT ? O_ULT : O_ILT; y = x;
        if (b != B_min) y = map3(O_SEL, map2(r, y, a[1]), a[1], y);
        if (b != B_max) { z = b == B_min ? a[1] : a[2]; y = map3(O_SEL, map2(r, z, y), z, y); }
        y.t = x.t; return y;
    case B_mix: if (a[2].t.base == GT_BOOL) { y = map3(O_SEL, a[2], a[1], x); y.t = x.t; return y; } y = mk(x.t); for (int i = 0; i < x.n; i++) y.r[i] = E2(O_FADD, x.r[i], E2(O_FMUL, E2(O_FSUB, a[1].r[i], x.r[i]), at(&a[2], i))); return y;
    case B_step: y = map2(O_FLE, x, a[1]); y = map2(O_AND, y, fval(GT_FLOAT, kf(1))); y.t.base = GT_FLOAT; return y;
    case B_smoothstep: y = map2(O_FDIV, map2(O_FSUB, a[2], x), map2(O_FSUB, a[1], x)); y = map2(O_FMIN, map2(O_FMAX, y, fval(GT_FLOAT, kf(0))), fval(GT_FLOAT, kf(1))); return map2(O_FMUL, map2(O_FMUL, y, y), map2(O_FSUB, fval(GT_FLOAT, kf(3)), scale(y, kf(2))));
    case B_isnan: y = map2(O_FNE, x, x); y.t.base = GT_BOOL; return y; case B_isinf: y = map2(O_FEQ, map1(O_FABS, x), fval(GT_FLOAT, kbit(0x7F800000u))); y.t.base = GT_BOOL; return y;
    case B_length: return fval(GT_FLOAT, x.n == 1 ? E1(O_FABS, x.r[0]) : sqrt_(dot(x, x))); case B_distance: x = map2(O_FSUB, x, a[1]); return fval(GT_FLOAT, sqrt_(dot(x, x)));
    case B_dot: return fval(GT_FLOAT, dot(x, a[1]));
    case B_cross: y = a[1]; if (x.n != 3 || y.n != 3) fail("cross needs two vec3", 0); z = mk(x.t); for (int i = 0; i < 3; i++) z.r[i] = E2(O_FSUB, E2(O_FMUL, x.r[(i + 1) % 3], y.r[(i + 2) % 3]), E2(O_FMUL, x.r[(i + 2) % 3], y.r[(i + 1) % 3])); return z;
    case B_normalize: return scale(x, E1(O_RSQ, dot(x, x)));
    case B_faceforward: r = E2(O_FLT, dot(a[2], a[1]), kf(0)); y = map1(O_FNEG, x); for (int i = 0; i < x.n; i++) y.r[i] = SEL(r, x.r[i], y.r[i]); return y;
    case B_reflect: r = dot(a[1], x); return map2(O_FSUB, x, scale(a[1], E2(O_FADD, r, r)));
    case B_refract: { int eta = a[2].r[0], d = dot(a[1], x), k = E2(O_FSUB, kf(1), E2(O_FMUL, E2(O_FMUL, eta, eta), E2(O_FSUB, kf(1), E2(O_FMUL, d, d)))), no = E2(O_FLT, k, kf(0)), q = E2(O_FADD, E2(O_FMUL, eta, d), sqrt_(E2(O_FMAX, k, kf(0)))); y = map2(O_FSUB, scale(x, eta), scale(a[1], q)); for (int i = 0; i < y.n; i++) y.r[i] = SEL(no, kf(0), y.r[i]); return y; }
    case B_matrixCompMult: return map2(O_FMUL, x, a[1]);
    case B_outerProduct: y = mk(ty(GT_FLOAT, x.n, a[1].n)); for (int i = 0; i < a[1].n; i++) for (int k = 0; k < x.n; k++) y.r[i * x.n + k] = E2(O_FMUL, x.r[k], a[1].r[i]); return y;
    case B_transpose: y = mk(ty(GT_FLOAT, x.t.cols, x.t.rows)); for (int i = 0; i < x.t.cols; i++) for (int k = 0; k < x.t.rows; k++) y.r[k * x.t.cols + i] = x.r[i * x.t.rows + k]; return y;
    case B_determinant: case B_inverse: if (x.t.cols != x.t.rows || x.t.cols < 2) fail("that needs a square matrix", 0); return det_inv(x, b == B_inverse);
    case B_lessThan: return compare('<', x, a[1]); case B_lessThanEqual: return compare(P2('<', '='), x, a[1]); case B_greaterThan: return compare('>', x, a[1]); case B_greaterThanEqual: return compare(P2('>', '='), x, a[1]); case B_equal: return compare(P2('=', '='), x, a[1]); case B_notEqual: return compare(P2('!', '='), x, a[1]);
    case B_any: return any_all(x, O_OR); case B_all: return any_all(x, O_AND); case B_not: return map1(O_NOT, x);
    case B_dFdx: return map1(O_DDX, x); case B_dFdy: return map1(O_DDY, x); case B_fwidth: return map2(O_FADD, map1(O_FABS, map1(O_DDX, x)), map1(O_FABS, map1(O_DDY, x)));
    case B_floatBitsToInt: x.t.base = GT_INT; return x; case B_floatBitsToUint: x.t.base = GT_UINT; return x; case B_intBitsToFloat: case B_uintBitsToFloat: x.t.base = GT_FLOAT; return x;
    }
    fail("not built yet", BUILT[b - B_FIRST]);
}

/* ---------------------------------------------------------------- 5. expressions ---- */
static struct val expr(void);
static struct val ternary(void);
static void stmt(void);
static void block(void);
static int istype(void) { struct tok *t = cur_(); return t->k == K_ID && (t->id < NTY || sd_of(t->id)); }
static struct gty type_(void) {
    int id = ident(); struct gty t; if (id < NTY) t = TT[id]; else { struct sdef *s = sd_of(id); if (!s) fail("not a type", c->sym[id]); t = ty(GT_STRUCT, 1, 1); t.st = (short)(s - c->sd); }
    return t;
}
static int constint(void) { struct val v = ternary(); if (v.n != 1 || !isk(v.r[0])) fail("this must be a constant", 0); return (int)ku(conv(v, GT_INT).r[0]); }
static void dims(struct gty *t) { if (eat('[')) { if (isp(']')) t->arr = -1; else { int n = constint(); if (n < 1) fail("an array needs a size above zero", 0); t->arr = n; } want(']'); } }
static int args(struct val *a, int max) {                            /* after the ( */
    int n = 0; if (isw(0) && c->t[c->pos + 1].k == K_P && c->t[c->pos + 1].id == ')') c->pos++;
    if (eat(')')) return 0;
    do { if (n == max) fail("too many arguments", 0); a[n++] = ternary(); } while (eat(','));
    want(')'); return n;
}
static struct val construct(struct gty t) {
    if (t.arr || t.base == GT_STRUCT) {
        struct val *a = al(1024 * sizeof *a); int n = args(a, 1024); if (t.arr < 0) t.arr = n;
        struct val o = mk(t); int k = 0; for (int i = 0; i < n; i++) { struct val v = t.arr ? conv(a[i], t.base) : a[i]; for (int q = 0; q < v.n && k < o.n; q++) o.r[k++] = v.r[q]; }
        if (k != o.n) fail("wrong number of values in a constructor", 0); return o;
    }
    struct val a[16]; int n = args(a, 16); struct val o = mk(t); if (!n) fail("a constructor needs a value", 0);
    for (int i = 0; i < n; i++) if (a[i].t.base > GT_BOOL || a[i].t.base == GT_VOID || a[i].t.arr) fail("wrong type in a constructor", 0);
    if (n == 1 && a[0].n == 1) { int r = to_base(a[0].r[0], a[0].t.base, t.base); for (int i = 0; i < o.n; i++) o.r[i] = t.cols == 1 ? r : i / t.rows == i % t.rows ? r : kf(0); return o; }
    if (n == 1 && a[0].t.cols > 1 && t.cols > 1) { for (int q = 0; q < t.cols; q++) for (int r = 0; r < t.rows; r++) o.r[q * t.rows + r] = q < a[0].t.cols && r < a[0].t.rows ? a[0].r[q * a[0].t.rows + r] : kf(q == r); return o; }
    int k = 0; for (int i = 0; i < n; i++) for (int q = 0; q < a[i].n && k < o.n; q++) o.r[k++] = to_base(a[i].r[q], a[i].t.base, t.base);
    if (k < o.n) fail("too few values in a constructor", 0); return o;
}
static int same(struct gty a, struct gty b) { return a.base == b.base && a.rows == b.rows && a.cols == b.cols && a.arr == b.arr && (a.base != GT_STRUCT || a.st == b.st); }
static struct val call(struct fn *f, struct val *a) {
    int back = c->pos, outer = c->nvar; if (!f->body) fail("a function has no body", c->sym[f->name]);
    if (++c->depth > 30) fail("functions nested too deep, or one calls itself", c->sym[f->name]);
    struct var ret; memset(&ret, 0, sizeof ret); struct val rv = mk(f->ret); ret.name = -1; ret.t = f->ret; ret.n = rv.n; ret.cur = rv.r; for (int i = 0; i < rv.n; i++) rv.r[i] = CB; ret.level = c->nlive - 1; ret.ser = c->ser++;
    struct var *keep = al(sizeof ret); *keep = ret;
    enter(1, outer); c->live[c->nlive - 1].ret = keep; struct var *pv[24];
    for (int i = 0; i < f->np; i++) { struct val v = f->p[i].t.base < GT_S2D ? conv(a[i], f->p[i].t.base) : a[i]; pv[i] = newvar(f->p[i].name, f->p[i].t, comps(&f->p[i].t), 0); for (int k = 0; k < pv[i]->n; k++) if (f->p[i].q != W_OUT) pv[i]->cur[k] = v.r[k]; }
    c->pos = f->body; block(); c->pos = back; c->nlive--; c->nvar = outer; c->depth--;
    for (int i = 0; i < f->np; i++) if (f->p[i].q == W_OUT || f->p[i].q == W_INOUT) { struct val v = mk(f->p[i].t); memcpy(v.r, pv[i]->cur, (size_t)v.n * sizeof(int)); store(a[i], v); }
    struct val o = mk(f->ret); memcpy(o.r, keep->cur, (size_t)o.n * sizeof(int)); return o;
}
static struct var *find(int name) {
    int base = c->nlive ? c->live[0].vbase : c->nvar; for (int k = c->nlive - 1; k >= 0; k--) if (c->live[k].fn) { base = c->live[k].vbase; break; }
    for (int i = c->nvar - 1; i >= base; i--) if (c->var[i]->name == name) return c->var[i];
    for (int i = (c->nglob < base ? c->nglob : base) - 1; i >= 0; i--) if (c->var[i]->name == name) return c->var[i];
    return 0;
}
static struct val ref(struct var *v) { struct val o = mk(v->t); memcpy(o.r, v->cur, (size_t)v->n * sizeof(int)); o.v = v; o.ix = al((size_t)(v->n ? v->n : 1) * sizeof(int)); for (int i = 0; i < v->n; i++) o.ix[i] = i; return o; }
static struct val primary(void) {
    struct tok *t = cur_();
    if (t->k == K_FLT) { c->pos++; return fval(GT_FLOAT, kf(t->v.f)); }
    if (t->k == K_INT) { c->pos++; return fval(GT_INT, ki(t->v.i)); }
    if (t->k == K_UINT) { c->pos++; return fval(GT_UINT, kbit(t->v.u)); }
    if (eat('(')) { struct val v = expr(); want(')'); return v; }
    if (t->k != K_ID) fail("syntax error", 0);
    if (eatw(W_TRUE)) return fval(GT_BOOL, kbit(TRUE_));
    if (eatw(W_FALSE)) return fval(GT_BOOL, ki(0));
    if (istype()) { struct gty y = type_(); dims(&y); want('('); return construct(y); }
    int id = ident();
    if (!isp('(')) { struct var *v = find(id); if (!v) fail("undeclared identifier", c->sym[id]); return ref(v); }
    c->pos++; struct val a[24]; int n = args(a, 24), known = 0; struct fn *f = 0;
    for (int loose = 0; loose < 2 && !f; loose++) for (int i = 0; i < c->nfn && !f; i++) {
        struct fn *q = &c->fn[i]; if (q->name != id) continue;
        known = 1; if (q->np != n) continue;
        int ok = 1; for (int k = 0; k < n; k++) ok &= loose ? comps(&q->p[k].t) == a[k].n : same(q->p[k].t, a[k].t);
        if (ok) f = q;
    }
    if (f) return call(f, a);
    if (id >= B_FIRST && id < B_LAST) return builtin(id, a, n);
    fail(known ? "no version of this function takes these arguments" : "no such function", c->sym[id]);
}
static struct val postfix(void) {
    struct val v = primary();
    for (;;) {
        if (eat('[')) { struct val i = expr(); want(']'); v = subscript(v, i); }
        else if (eat('.')) { int id = ident(); if (v.t.arr && !strcmp(c->sym[id], "length") && eat('(')) { want(')'); v = fval(GT_INT, ki(v.t.arr)); } else v = field(v, id); }
        else if (isp(P2('+', '+')) || isp(P2('-', '-'))) { int p = cur_()->id & 255; c->pos++; struct val o = rval(v); store(v, arith(p, v, fval(v.t.base, v.t.base == GT_FLOAT ? kf(1) : ki(1)))); v = o; }
        else return v;
    }
}
static struct val unary(void) {
    if (++c->depth > 200) fail("an expression is nested too deep", 0);
    struct val v;
    if (eat('-')) { v = rval(unary()); if (v.t.base == GT_FLOAT) v = map1(O_FNEG, v); else { struct gty t = v.t; v = map2(O_ISUB, fval(t.base, ki(0)), v); v.t = t; } }
    else if (eat('+')) v = rval(unary());
    else if (eat('!')) v = map1(O_NOT, conv(unary(), GT_BOOL));
    else if (eat('~')) v = map1(O_NOT, unary());
    else if (isp(P2('+', '+')) || isp(P2('-', '-'))) { int p = cur_()->id & 255; c->pos++; v = unary(); struct val o = arith(p, v, fval(v.t.base, v.t.base == GT_FLOAT ? kf(1) : ki(1))); store(v, o); v = o; }
    else v = postfix();
    c->depth--; return v;
}
static int prec(void) {
    struct tok *t = cur_(); if (t->k != K_P) return 0;
    switch (t->id) { case P2('|', '|'): return 1; case P2('^', '^'): return 2; case P2('&', '&'): return 3; case '|': return 4; case '^': return 5; case '&': return 6; case P2('=', '='): case P2('!', '='): return 7; case '<': case '>': case P2('<', '='): case P2('>', '='): return 8; case P2('<', '<'): case P2('>', '>'): return 9; case '+': case '-': return 10; case '*': case '/': case '%': return 11; }
    return 0;
}
static struct val binary(int min) {
    struct val a = unary();
    for (int p; (p = prec()) >= min && p;) {
        int o = cur_()->id; c->pos++; struct val b = binary(p + 1);         /* both sides of && and || are worked out: only an assignment inside one could tell */
        if (p <= 3) { a = conv(a, GT_BOOL); b = conv(b, GT_BOOL); a = fval(GT_BOOL, E2(p == 1 ? O_OR : p == 2 ? O_XOR : O_AND, a.r[0], b.r[0])); }
        else if (p == 7) { if (a.n != b.n) fail("sizes do not match in a comparison", 0); a = compare(o, rval(a), rval(b)); a = any_all(a, o == P2('=', '=') ? O_AND : O_OR); }
        else if (p == 8) { if (a.n != 1 || b.n != 1) fail("< and > need single numbers", 0); a = compare(o, rval(a), rval(b)); }
        else a = arith(o, a, b);
    }
    return a;
}
static struct val ternary(void) {
    struct val q = binary(1); if (!eat('?')) return q;
    int m = conv(q, GT_BOOL).r[0]; struct val a = ternary(); want(':'); struct val b = ternary();
    if (a.n != b.n) fail("the two sides of ?: differ", 0);
    if (a.t.base != b.t.base) { if (a.t.base == GT_INT) a = conv(a, b.t.base); else b = conv(b, a.t.base); }
    if (isk(m) && a.t.base >= GT_S2D) return ku(m) ? a : b;
    struct val o = mk(a.t); for (int i = 0; i < a.n; i++) o.r[i] = SEL(m, a.r[i], b.r[i]); return o;
}
static struct val assignment(void) {
    struct val l = ternary(); struct tok *t = cur_(); if (t->k != K_P) return l;
    int p = t->id; if (p == '=') { c->pos++; struct val r = rval(assignment()); store(l, r); return r; }
    int hi = p > 65535 ? p >> 16 : p >> 8, lo = p > 65535 ? p & 65535 : p & 255;
    if (hi == '=' && strchr("+-*/%&|^", lo & 255) && p != P2('=', '=')) { c->pos++; struct val r = arith(lo, l, assignment()); store(l, r); return r; }
    if (hi == '=' && (lo == P2('<', '<') || lo == P2('>', '>'))) { c->pos++; struct val r = arith(lo, l, assignment()); store(l, r); return r; }
    return l;
}
static struct val expr(void) { struct val v = assignment(); while (eat(',')) v = assignment(); return v; }

/* ---------------------------------------------------------------- 6. statements ---- */
static void skip(void) {                                             /* past one statement, writing nothing */
    int d = 0; struct tok *t = cur_();
    if (t->k == K_END) fail("the shader ends too soon", 0);
    if (isp('{')) { do { t = cur_(); if (t->k == K_END) fail("a { is not closed", 0); if (isp('{')) d++; if (isp('}')) d--; c->pos++; } while (d); return; }
    if (isw(W_IF) || isw(W_FOR) || isw(W_WHILE) || isw(W_SWITCH)) {
        int w = t->id; c->pos++; want('('); for (d = 1; d; c->pos++) { if (cur_()->k == K_END) fail("a ( is not closed", 0); if (isp('(')) d++; if (isp(')')) d--; }
        skip(); if (w == W_IF && eatw(W_ELSE)) skip();
        return;
    }
    if (eatw(W_DO)) { skip(); while (!isp(';')) { if (cur_()->k == K_END) fail("the shader ends too soon", 0); c->pos++; } c->pos++; return; }
    while (!isp(';')) { if (cur_()->k == K_END || isp('}')) fail("syntax error, expected ;", 0); c->pos++; }
    c->pos++;
}
static int quals(int *loc) {                                         /* the one that matters of const, in, out, uniform..., or 0 */
    int q = 0;
    for (;;) {
        struct tok *t = cur_(); if (t->k != K_ID || t->id < W_CONST || t->id > W_LAYOUT) return q;
        c->pos++;
        if (t->id == W_LAYOUT) { want('('); while (!eat(')')) { if (cur_()->k == K_END) fail("a ( is not closed", 0); if (eatw(W_LOCATION)) { want('='); int k = constint(); if (loc) *loc = k; } else c->pos++; } }
        else if (t->id <= W_VARYING && !(q && t->id == W_IN)) q = q == W_CONST ? W_CONST : t->id;
    }
}
static void decl(int global);
static void block(void) {
    int nv = c->nvar; if (++c->depth > 200) fail("blocks nested too deep", 0);
    want('{');
    while (!eat('}')) {
        if (cur_()->k == K_END) fail("a { is not closed", 0);
        int dead = 0; for (int k = c->nlive - 1; k >= 0; k--) { dead |= isb(c->live[k].act.cur[0], 0) || isb(c->live[k].cont.cur[0], 0); if (c->live[k].fn) break; }
        if (dead) skip(); else stmt();
    }
    c->nvar = nv; c->depth--;
}
static void arm(int m) {                                             /* one side of an if: what it changed is chosen where m holds */
    int mark = c->nj, ser = c->ser, cs = c->ncse, j = raw(O_JNONE, -1, m, -1, -1, 0), nv = c->nvar; struct chg *g;
    stmt(); c->nvar = nv; c->op[j].b = c->nop; cse_cut(cs);
    int n = changes(mark, ser, &g); for (int i = 0; i < n; i++) setreg(g[i].v, g[i].ix, SEL(m, g[i].r, g[i].v->cur[g[i].ix]));
}
/* A loop whose count is not known: head() is the test, tail() the step, both token positions (0 for none). */
static int live_loop(int body, int cond, int post, int dowhile, struct chg *home, int nh, int dry) {
    struct live *l = &c->live[c->nlive - 1]; int start = c->nop, mark = c->nj, ser = c->ser, cs = c->ncse, jend = -1, nv = c->nvar; struct chg *g; int n;
    for (int pass = 0; pass < 2; pass++) {
        if (pass == dowhile) {
            if (cond) { c->pos = cond; struct val v = ternary(); l->cont.cur[0] = kbit(TRUE_); setreg(&l->act, 0, E2(O_AND, l->act.cur[0], conv(v, GT_BOOL).r[0])); }
            if (!dry && !dowhile) { jend = raw(O_JNONE, -1, l->act.cur[0], -1, -1, 0); }
        } else { c->pos = body; stmt(); c->nvar = nv; l->cont.cur[0] = kbit(TRUE_); if (post) { c->pos = post; expr(); } }
    }
    int end = c->pos;
    if (dry) return end;
    n = changes(mark, ser, &g);
    { int m = 0; for (int i = 0; i < n; i++) if (g[i].v != &l->cont) g[m++] = g[i]; n = m; }
    for (int i = 0; i < n; i++) { int k = 0; while (k < nh && !(home[k].v == g[i].v && home[k].ix == g[i].ix)) k++; if (k == nh) fail("a loop is too tangled", 0); if (!isk(g[i].r)) { int t = newreg(0); raw(O_MOV, t, g[i].r, -1, -1, 0); g[i].r = t; } }
    for (int i = 0; i < n; i++) for (int k = 0; k < nh; k++) if (home[k].v == g[i].v && home[k].ix == g[i].ix) raw(O_MOV, home[k].r, g[i].r, -1, -1, 0);
    if (dowhile) { int a = -1; for (int k = 0; k < nh; k++) if (home[k].v == &l->act) a = home[k].r; raw(O_JANY, -1, a, start, -1, 0); } else raw(O_JMP, -1, -1, start, -1, 0);
    if (jend >= 0) c->op[jend].b = c->nop;
    cse_cut(cs); c->loop = grow_(c->loop, c->nloop, &c->cloop, sizeof *c->loop); c->loop[c->nloop][0] = start; c->loop[c->nloop++][1] = c->nop;
    return end;
}
static void loop_(int body, int cond, int post, int dowhile) {
    struct chg *home = 0; int nh = 0, end = 0; enter(0, 0); struct live *l = &c->live[c->nlive - 1];
    for (int round = 0;; round++) {                                   /* which variables does it change? ask again with those unknown, until no more turn up */
        if (round == 12) fail("a loop is too tangled", 0);
        struct snap s = snapshot(); int serin = c->ser; for (int i = 0; i < nh; i++) setreg(home[i].v, home[i].ix, newreg(0));
        if (!nh) setreg(&l->act, 0, newreg(0));
        int mark = c->nj; end = live_loop(body, cond, post, dowhile, 0, 0, 1); struct chg *g; int n = changes(mark, serin, &g), was = nh;
        struct chg *m = al((size_t)(nh + n + 1) * sizeof *m); if (nh) memcpy(m, home, (size_t)nh * sizeof *m); else { m[0] = (struct chg){ &l->act, 0, 0 }; nh = 1; }
        for (int i = 0; i < n; i++) { if (g[i].v == &l->cont) continue; int k = 0; while (k < nh && !(m[k].v == g[i].v && m[k].ix == g[i].ix)) k++; if (k == nh) m[nh++] = g[i]; }
        home = m; rollback(s); if (nh == was) break;
    }
    for (int i = 0; i < nh; i++) { int h = newreg(0); raw(O_MOV, h, home[i].v->cur[home[i].ix], -1, -1, 0); home[i].r = h; }
    for (int i = 0; i < nh; i++) setreg(home[i].v, home[i].ix, home[i].r);
    live_loop(body, cond, post, dowhile, home, nh, 0); c->pos = end; c->nlive--;
}
static int has_jump(int a, int b) { for (; a < b; a++) if (c->t[a].k == K_ID && (c->t[a].id == W_BREAK || c->t[a].id == W_CONTINUE || c->t[a].id == W_RETURN || c->t[a].id == W_DISCARD)) return 1; return 0; }
static void for_(void) {
    int nv = c->nvar; want('('); if (!eat(';')) { if (istype() || isw(W_CONST) || (cur_()->k == K_ID && cur_()->id >= W_HIGHP && cur_()->id <= W_LOWP)) decl(0); else { expr(); want(';'); } }
    int cond = isp(';') ? 0 : c->pos; while (!isp(';')) { if (cur_()->k == K_END) fail("the shader ends too soon", 0); c->pos++; } c->pos++;
    int post = isp(')') ? 0 : c->pos, d = 0; while (d || !isp(')')) { if (cur_()->k == K_END) fail("a ( is not closed", 0); if (isp('(')) d++; if (isp(')')) d--; c->pos++; } c->pos++;
    int body = c->pos; skip(); int end = c->pos;
    if (cond && !has_jump(body, end)) {                               /* a count known now: write it out */
        struct snap s = snapshot(); int ok = 1;
        for (int k = 0;; k++) {
            c->pos = cond; struct val v = conv(ternary(), GT_BOOL); if (!isk(v.r[0]) || k > 256 || c->nop - s.nop > 6000) { ok = 0; break; }
            if (!ku(v.r[0])) break;
            int in = c->nvar; c->pos = body; stmt(); c->nvar = in; if (post) { c->pos = post; expr(); }
        }
        if (ok) { c->pos = end; c->nvar = nv; return; }
        rollback(s);
    }
    loop_(body, cond, post, 0); c->pos = end; c->nvar = nv;
}
static void leave(int cont, int fn) {                                 /* break, continue or return: these lanes are done here */
    int k = c->nlive - 1; if (fn) while (k > 0 && !c->live[k].fn) k--; else if (c->live[k].fn) fail("break or continue outside a loop", 0);
    if (cont && c->live[k].once) { while (k >= 0 && c->live[k].once) k--; if (k < 0 || c->live[k].fn) fail("continue outside a loop", 0); }
    for (int i = k; i < c->nlive; i++) assign1(cont && i == k ? &c->live[i].cont : &c->live[i].act, 0, ki(0));      /* outermost first: each is masked by the ones inside it */
}
static void switch_(void) {                                           /* a loop that runs once, each case entered by its value or from the one above */
    want('('); struct val s = conv(expr(), GT_INT); want(')'); want('{'); int nv = c->nvar, v = s.r[0], start = c->pos, hit = ki(0), all = ki(0), d = 0, p;
    enter(0, 0); c->live[c->nlive - 1].once = 1;
    for (p = start; d || !(c->t[p].k == K_P && c->t[p].id == '}'); p++) { if (c->t[p].k == K_END) fail("a { is not closed", 0); if (c->t[p].k == K_P) d += c->t[p].id == '{' ? 1 : c->t[p].id == '}' ? -1 : 0; if (!d && c->t[p].k == K_ID && c->t[p].id == W_CASE) { c->pos = p + 1; all = E2(O_OR, all, E2(O_IEQ, v, conv(ternary(), GT_INT).r[0])); } }
    c->pos = start;
    while (!eat('}')) {
        if (eatw(W_CASE)) { hit = E2(O_OR, hit, E2(O_IEQ, v, conv(ternary(), GT_INT).r[0])); want(':'); }
        else if (eatw(W_DEFAULT)) { hit = E2(O_OR, hit, E1(O_NOT, all)); want(':'); }
        else if (isb(hit, 0)) skip(); else if (isk(hit)) stmt(); else arm(hit);
    }
    c->nlive--; c->nvar = nv;
}
static void stmt(void) {
    struct tok *t = cur_();
    if (isp('{')) { block(); return; }
    if (eat(';')) return;
    if (t->k == K_ID) switch (t->id) {
    case W_IF: {
        c->pos++; want('('); int m = conv(expr(), GT_BOOL).r[0]; want(')');
        if (isk(m)) { if (ku(m)) stmt(); else skip(); if (eatw(W_ELSE)) { if (ku(m)) skip(); else stmt(); } return; }
        arm(m); if (eatw(W_ELSE)) arm(E1(O_NOT, m));
        return;
    }
    case W_FOR: c->pos++; for_(); return;
    case W_WHILE: { c->pos++; want('('); int q = c->pos, d = 0; while (d || !isp(')')) { if (cur_()->k == K_END) fail("a ( is not closed", 0); if (isp('(')) d++; if (isp(')')) d--; c->pos++; } c->pos++; int b = c->pos; skip(); int e = c->pos; loop_(b, q, 0, 0); c->pos = e; return; }
    case W_DO: { c->pos++; int b = c->pos; skip(); if (!eatw(W_WHILE)) fail("do without while", 0); want('('); int q = c->pos, d = 0; while (d || !isp(')')) { if (cur_()->k == K_END) fail("a ( is not closed", 0); if (isp('(')) d++; if (isp(')')) d--; c->pos++; } c->pos++; want(';'); int e = c->pos; loop_(b, q, 0, 1); c->pos = e; return; }
    case W_SWITCH: c->pos++; switch_(); return;
    case W_RETURN: {
        c->pos++; struct var *r = 0; for (int k = c->nlive - 1; k >= 0 && !r; k--) if (c->live[k].fn) { r = c->live[k].ret; break; }
        if (!isp(';')) { struct val v = expr(); if (!r || r->n != v.n) fail("return gives the wrong type", 0); if (v.t.base != r->t.base && r->t.base < GT_S2D) v = conv(v, r->t.base); for (int i = 0; i < v.n; i++) assign1(r, i, v.r[i]); }
        want(';'); leave(0, 1); return;
    }
    case W_BREAK: c->pos++; want(';'); leave(0, 0); return;
    case W_CONTINUE: c->pos++; want(';'); leave(1, 0); return;
    case W_DISCARD: c->pos++; want(';'); if (!c->frag) fail("discard is for fragment shaders", 0); assign1(c->kill, 0, kbit(TRUE_)); return;
    case W_PRECISION: while (!eat(';')) { if (cur_()->k == K_END) fail("syntax error", 0); c->pos++; } return;
    }
    if (t->k == K_ID && ((t->id >= W_CONST && t->id <= W_LAYOUT) || t->id == W_STRUCT || (istype() && !(c->t[c->pos + 1].k == K_P && (c->t[c->pos + 1].id == '(' || (c->t[c->pos + 1].id == '[')) && t->id < NTY)))) { decl(0); return; }
    expr(); want(';');
}

/* ---------------------------------------------------------------- 7. declarations ---- */
static struct gty struct_(void) {
    GROW(c->sd, c->nsd, c->csd); int id = c->nsd; struct sdef s; memset(&s, 0, sizeof s); s.name = isp('{') ? -1 : ident(); want('{');
    while (!eat('}')) {
        quals(0); struct gty b = type_(); dims(&b);
        do { struct gty t = b; if (s.nf == 40) fail("a struct has too many fields", 0); s.f[s.nf].name = ident(); if (isp('[')) dims(&t); if (t.arr < 0) fail("an array needs a size", 0); s.f[s.nf].t = t; s.f[s.nf].off = s.size; s.size += comps(&t); s.nf++; } while (eat(','));
        want(';');
    }
    c->sd[id] = s; c->nsd++; struct gty t = ty(GT_STRUCT, 1, 1); t.st = (short)id; return t;
}
static void io(struct glsl_io **l, int *n, int *cap, const char *name, struct gty t, int loc, const int *r, int nr) {
    *l = grow_(*l, *n, cap, sizeof **l); struct glsl_io *o = &(*l)[(*n)++]; memset(o, 0, sizeof *o); snprintf(o->name, sizeof o->name, "%s", name); o->t = t; o->loc = loc; o->n = nr;
    o->r = al((size_t)(nr ? nr : 1) * sizeof(int)); memcpy(o->r, r, (size_t)nr * sizeof(int));        /* ints until finish() makes them short */
}
static void uniform(const char *name, struct gty t, int *r) {        /* a struct or an array of them, down to what setUniform can name */
    if (t.base == GT_STRUCT) {
        struct sdef *s = &c->sd[t.st]; char b[96];
        for (int k = 0; k < (t.arr ? t.arr : 1); k++) for (int i = 0; i < s->nf; i++) { if (t.arr) snprintf(b, sizeof b, "%s[%d].%s", name, k, c->sym[s->f[i].name]); else snprintf(b, sizeof b, "%s.%s", name, c->sym[s->f[i].name]); uniform(b, s->f[i].t, r + k * s->size + s->f[i].off); }
        return;
    }
    if (sampler(&t)) { int n = t.arr ? t.arr : 1; for (int i = 0; i < n; i++) r[i] = ki(c->slots + i); io(&c->uni, &c->nuni, &c->cuni, name, t, c->slots, r, 0); c->slots += n; if (c->slots > 64) fail("too many samplers", 0); return; }
    io(&c->uni, &c->nuni, &c->cuni, name, t, -1, r, comps(&t));
}
static void decl(int global) {
    int loc = -1, q = quals(&loc); struct gty b;
    if (isw(W_STRUCT)) { c->pos++; b = struct_(); if (eat(';')) return; }
    else if (global && q && eat(';')) return;                        /* "invariant gl_Position;" and the like come below */
    else if (global && cur_()->k == K_ID && !istype() && (c->t[c->pos + 1].k == K_P && c->t[c->pos + 1].id == ';')) { c->pos += 2; return; }
    else if (q == W_UNIFORM && !istype()) fail("uniform blocks are not built yet", 0);
    else b = type_();
    dims(&b); if (eat(';')) return;
    if (global && c->t[c->pos].k == K_ID && c->t[c->pos + 1].k == K_P && c->t[c->pos + 1].id == '(') {
        struct fn f; memset(&f, 0, sizeof f); f.name = ident(); f.ret = b; c->pos++;
        if (isw(0) && c->t[c->pos + 1].k == K_P && c->t[c->pos + 1].id == ')') c->pos++;
        if (!eat(')')) { do { if (f.np == 24) fail("too many parameters", 0); struct fnp *p = &f.p[f.np++]; p->q = quals(0); if (eatw(W_CONST)) p->q = quals(0); p->t = type_(); dims(&p->t); p->name = cur_()->k == K_ID ? ident() : -1; if (isp('[')) dims(&p->t); } while (eat(',')); want(')'); }
        if (eat(';')) return;
        f.body = c->pos; skip();
        for (int i = 0; i < c->nfn; i++) if (c->fn[i].name == f.name && c->fn[i].np == f.np) { int eq = 1; for (int k = 0; k < f.np; k++) eq &= same(c->fn[i].p[k].t, f.p[k].t); if (eq) fail("a function has two bodies", c->sym[f.name]); }
        GROW(c->fn, c->nfn, c->cfn); c->fn[c->nfn++] = f; return;
    }
    do {
        struct gty t = b; int name = ident(); if (isp('[')) dims(&t);
        struct val v; int has = 0; if (eat('=')) { v = rval(ternary()); has = 1; if (t.arr < 0) t.arr = v.t.arr; }
        if (t.arr < 0) fail("an array needs a size", 0);
        struct var *x = newvar(name, t, comps(&t), global);
        if (has) { if (v.t.base != t.base && t.base < GT_S2D) v = conv(v, t.base); if (v.n != x->n) fail("sizes do not match in a declaration", c->sym[name]); memcpy(x->cur, v.r, (size_t)x->n * sizeof(int)); }
        if (!global) continue;
        c->nglob = c->nvar; const char *nm = c->sym[name];
        int in = q == W_ATTRIBUTE || (q == W_VARYING && c->frag) || q == W_IN, out = (q == W_VARYING && !c->frag) || q == W_OUT;
        if (q == W_UNIFORM) { if (!sampler(&t)) for (int i = 0; i < x->n; i++) x->cur[i] = newreg(2); uniform(nm, t, x->cur); }
        else if (in) { for (int i = 0; i < x->n; i++) x->cur[i] = newreg(0); io(&c->in, &c->nin, &c->cin, nm, t, loc, x->cur, x->n); }
        else if (out) { io(&c->out, &c->nout, &c->cout, nm, t, loc, x->cur, 0); c->out[c->nout - 1].n = -(c->nvar - 1) - 1; }   /* its registers are known when main has run */
    } while (eat(','));
    want(';');
}

/* ---------------------------------------------------------------- 8. finishing: drop, share out, pack ---- */
static int nops_in(const struct iop *o) { return o->op == O_SEL || o->op == O_FMAD || o->op == O_FNMS ? 3 : o->op == O_TEX || (o->op >= O_FADD && o->op <= O_FDIV) || (o->op >= O_FMOD && o->op <= O_FMAX) || o->op == O_ATAN2 || (o->op >= O_POW && o->op <= O_XOR) || (o->op >= O_ANDN && o->op <= O_USHR) ? 2 : 1; }
static int *uses(const struct iop *o, int *u, int *n) {              /* the registers an op reads */
    *n = 0; if (o->op == O_JMP) return u;
    if (o->op == O_NOP) { if (o->a >= 0) u[(*n)++] = o->a; if (o->b >= 0) u[(*n)++] = o->b; return u; }
    if (o->op == O_IDX) { u[(*n)++] = o->b; return u; }
    int k = nops_in(o); u[(*n)++] = o->a; if (k > 1) u[(*n)++] = o->b; if (k > 2) u[(*n)++] = o->c;
    return u;
}
static struct glsl_prog *finish(void) {
    int nr = c->nreg, u[4], n; char *need = al((size_t)nr + 1); int seeds[64], ns = 0;
    struct glsl_prog *p = calloc(1, sizeof *p); if (!p) fail("out of memory", 0);
    for (int i = 0; i < 4; i++) { p->pos[i] = p->fragcoord[i] = -1; for (int k = 0; k < 4; k++) p->color[i][k] = -1; } p->psize = p->fragz = p->kill = p->front = p->pcoord[0] = p->pcoord[1] = p->vid = p->iid = -1;
#define SEED(r) do { if (!isk(r)) need[r] = 1; } while (0)
    (void)seeds; (void)ns;
    if (!c->frag) { for (int i = 0; i < 4; i++) SEED(p->pos[i] = c->vpos->cur[i]); SEED(p->psize = c->vpsize->cur[0]); }
    else { SEED(p->kill = c->kill->cur[0]); p->kills = !isb(p->kill, 0); if (c->vfragz && c->vfragz->cur[0] != CB) SEED(p->fragz = c->vfragz->cur[0]); }
    for (int i = 0; i < c->nout; i++) {
        struct glsl_io *o = &c->out[i]; struct var *v = c->var[-o->n - 1]; o->n = v->n; o->r = al((size_t)v->n * sizeof(int) + 4); memcpy(o->r, v->cur, (size_t)v->n * sizeof(int)); for (int k = 0; k < v->n; k++) SEED(v->cur[k]);
        if (c->frag) for (int e = 0; e < (o->t.arr ? o->t.arr : 1); e++) { int at_ = (o->loc > 0 ? o->loc : 0) + e; if (at_ < 4) for (int k = 0; k < o->t.rows; k++) p->color[at_][k] = v->cur[e * o->t.rows + k]; }
    }
    if (c->frag && !c->es3) for (int e = 0; e < 4; e++) for (int k = 0; k < 4; k++) { int r = e ? c->vdata->cur[e * 4 + k] : c->vcolor->cur[k] != CB ? c->vcolor->cur[k] : c->vdata->cur[k]; p->color[e][k] = r; SEED(r); }
    for (int again = 1; again;) {                                     /* what is needed, backwards, until nothing new is */
        again = 0;
        for (int l = 0; l < 2; l++) { struct iop *op = l ? c->pro : c->op; for (int i = (l ? c->npro : c->nop) - 1; i >= 0; i--) {
            struct iop *o = &op[i]; int live = o->op >= O_JNONE || (o->d >= 0 && need[o->d]); if (o->op == O_TEX) live = need[o->d] | need[o->d + 1] | need[o->d + 2] | need[o->d + 3];
            if (o->op == O_NOP) { struct iop *t = i ? &op[i - 1] : 0; live = t && t->op == O_TEX && (need[t->d] | need[t->d + 1] | need[t->d + 2] | need[t->d + 3]); }
            if (!live) continue;
            uses(o, u, &n); for (int k = 0; k < n; k++) if (!isk(u[k]) && !need[u[k]]) { need[u[k]] = 1; again = 1; }
            if (o->op == O_IDX) for (int k = 0; k < (o->c & 65535); k++) { int r = o->a + k * (o->c >> 16); if (!isk(r) && !need[r]) { need[r] = 1; again = 1; } }
        } }
    }
    /* keep the needed ops; jumps over next to nothing go too */
    int *to = al((size_t)(c->nop + 1) * sizeof(int)), m = 0;
    for (int i = 0; i < c->nop; i++) {
        struct iop *o = &c->op[i]; int live = o->op >= O_JNONE || (o->d >= 0 && need[o->d]); to[i] = m;
        if (o->op == O_TEX) live = need[o->d] | need[o->d + 1] | need[o->d + 2] | need[o->d + 3];
        if (o->op == O_NOP) live = i && c->op[i - 1].op == O_TEX && to[i - 1] != m;
        if (o->op == O_JNONE) { int k = 0; for (int z = i + 1; z < o->b && k < 5; z++) { struct iop *y = &c->op[z]; k += y->op == O_TEX && (need[y->d] | need[y->d + 1] | need[y->d + 2] | need[y->d + 3]) ? 5 : y->op >= O_JNONE ? 5 : y->d >= 0 && need[y->d]; } if (k < 5) live = 0; }
        if (live) m++;
    }
    to[c->nop] = m; int mm = 0;
    for (int i = 0; i < c->nop; i++) if (to[i + 1] != to[i]) { struct iop o = c->op[i]; if (o.op >= O_JNONE) o.b = to[o.b]; c->op[mm++] = o; }
    c->nop = mm; for (int i = 0; i < c->nloop; i++) { c->loop[i][0] = to[c->loop[i][0]]; c->loop[i][1] = to[c->loop[i][1]]; }
    mm = 0; for (int i = 0; i < c->npro; i++) if (need[c->pro[i].d]) c->pro[mm++] = c->pro[i]; c->npro = mm;
    /* registers: constants, then what must stay put (uniforms, inputs, once-a-draw results, anything an index reaches), then the rest by when they are in use */
    int *map = al((size_t)(nr + 1) * sizeof(int)), next = c->nk; for (int i = 0; i < nr; i++) map[i] = -1;
#define FIX(r) do { int r_ = (r); if (!isk(r_) && map[r_] < 0) map[r_] = next++; } while (0)
    for (int i = 0; i < c->nop; i++) if (c->op[i].op == O_TEX) { int sl = c->tex[c->op[i].c].slot; for (int k = 0; k < c->nuni; k++) if (c->uni[k].loc >= 0 && sl >= c->uni[k].loc && sl < c->uni[k].loc + (c->uni[k].t.arr ? c->uni[k].t.arr : 1)) c->uni[k].used = 1; }
    for (int i = 0; i < c->nuni; i++) for (int k = 0; k < c->uni[i].n; k++) { int r0 = ((int *)c->uni[i].r)[k]; if (need[r0]) { c->uni[i].used = 1; FIX(r0); } }
    for (int l = 0; l < 2; l++) for (int i = 0; i < (l ? c->npro : c->nop); i++) { struct iop *o = l ? &c->pro[i] : &c->op[i]; if (o->op == O_IDX && map[o->a] < 0) { int st = o->c >> 16, k = st * (o->c & 65535), b0 = o->a; while (b0 > 0 && 0) b0--; for (int z = 0; z < k; z++) if (b0 + z < nr && map[b0 + z] < 0) map[b0 + z] = -2; } }
    for (int i = 0; i < nr; i++) if (map[i] == -2) map[i] = next++;   /* in order, so a block stays side by side */
    for (int i = 0; i < c->nin; i++) for (int k = 0; k < c->in[i].n; k++) { int r = ((int *)c->in[i].r)[k]; if (need[r]) FIX(r); }
    struct var *bi[5] = { c->vfc, c->vff, c->vpc, c->vvid, c->viid }; for (int i = 0; i < 5; i++) if (bi[i]) for (int k = 0; k < bi[i]->n; k++) if (need[bi[i]->cur[k]]) FIX(bi[i]->cur[k]);
    for (int i = 0; i < c->npro; i++) FIX(c->pro[i].d);
    int *first = al((size_t)(nr + 1) * sizeof(int)), *last = al((size_t)(nr + 1) * sizeof(int)); for (int i = 0; i < nr; i++) first[i] = -1;
    for (int i = 0; i < c->nop; i++) { struct iop *o = &c->op[i]; int w = o->op == O_TEX ? 4 : 1; if (o->op < O_JNONE && o->d >= 0) for (int k = 0; k < w; k++) { if (first[o->d + k] < 0) first[o->d + k] = i; last[o->d + k] = i + (o->op == O_TEX); } uses(o, u, &n); for (int k = 0; k < n; k++) if (!isk(u[k])) last[u[k]] = i; }
#define END(r) do { int r_ = (r); if (r_ >= 0 && !isk(r_)) last[r_] = c->nop; } while (0)
    for (int i = 0; i < 4; i++) { END(p->pos[i]); for (int k = 0; k < 4; k++) END(p->color[i][k]); } END(p->psize); END(p->kill); END(p->fragz); for (int i = 0; i < c->nout; i++) for (int k = 0; k < c->out[i].n; k++) END(((int *)c->out[i].r)[k]);
    for (int again = 1; again;) { again = 0; for (int i = 0; i < c->nloop; i++) { int s = c->loop[i][0], e = c->loop[i][1]; for (int r = 0; r < nr; r++) if (first[r] >= 0 && first[r] < s && last[r] >= s && last[r] < e) { last[r] = e; again = 1; } } }
    int *freel = al((size_t)(nr + 1) * sizeof(int)), nf = 0, *ends = al((size_t)(c->nop + 2) * sizeof(int)), *nx = al((size_t)(nr + 1) * sizeof(int)); for (int i = 0; i <= c->nop + 1; i++) ends[i] = -1;
    for (int r = 0; r < nr; r++) if (first[r] >= 0 && map[r] < 0) { nx[r] = ends[last[r]]; ends[last[r]] = r; }
    for (int i = 0; i < c->nop; i++) {
        struct iop *o = &c->op[i]; int w = o->op == O_TEX ? 4 : 1, tx = o->op == O_TEX;
        if (!tx) for (int r = ends[i]; r >= 0; r = nx[r]) if (map[r] >= 0 && first[r] < i) freel[nf++] = map[r];       /* read for the last time here: its place can take the result */
        if (o->op < O_JNONE && o->d >= 0) for (int k = 0; k < w; k++) { int r = o->d + k; if (map[r] < 0) map[r] = nf ? freel[--nf] : next++; }
        for (int r = ends[i]; r >= 0; r = nx[r]) if (first[r] == i || tx) freel[nf++] = map[r];
    }
    if (next > 65000) fail("the shader needs too many registers", 0);
#define R(r) ((r) < 0 ? -1 : isk(r) ? ((r) & ~CB) : map[r] < 0 ? 0 : map[r])
    p->nreg = next; p->nk = c->nk; p->kbits = malloc((size_t)(c->nk + 1) * 4); p->op = malloc((size_t)(c->nop + 1) * sizeof *p->op); p->pro = malloc((size_t)(c->npro + 1) * sizeof *p->pro); p->tex = malloc((size_t)(c->ntex + 1) * sizeof *p->tex);
    if (!p->kbits || !p->op || !p->pro || !p->tex) { glsl_free(p); fail("out of memory", 0); }
    if (c->nk) memcpy(p->kbits, c->kb, (size_t)c->nk * 4); if (c->ntex) memcpy(p->tex, c->tex, (size_t)c->ntex * sizeof *p->tex); p->ntex = c->ntex;
    for (int l = 0; l < 2; l++) for (int i = 0; i < (l ? c->npro : c->nop); i++) {
        struct iop *o = l ? &c->pro[i] : &c->op[i]; struct glsl_op q; q.op = (unsigned short)o->op; q.d = (unsigned short)(o->d < 0 ? 0 : R(o->d));
        if (o->op >= O_JNONE) { q.a = (unsigned short)(o->a < 0 ? 0 : R(o->a)); q.b = (unsigned short)(o->b & 65535); q.c = (unsigned short)(o->b >> 16); }
        else if (o->op == O_IDX) { q.a = (unsigned short)R(o->a); q.b = (unsigned short)R(o->b); int st = o->c >> 16, cn = o->c & 65535; q.c = (unsigned short)((st > 15 ? 15 : st) << 12 | (cn > 4095 ? 4095 : cn)); if (st > 15 || cn > 4095) { glsl_free(p); fail("an indexed array is too big", 0); } }
        else if (o->op == O_TEX) { struct glsl_tex *t = &p->tex[o->c]; for (int k = 0; k < 4; k++) t->out[k] = (unsigned short)R(o->d + k); struct iop *x = o + 1; t->in[0] = (unsigned short)R(o->a); t->in[1] = (unsigned short)R(o->b); t->in[2] = (unsigned short)(x->a < 0 ? 0 : R(x->a)); t->in[3] = (unsigned short)(x->b < 0 ? 0 : R(x->b)); q.c = (unsigned short)o->c; q.a = q.b = 0; }
        else { q.a = (unsigned short)(o->a < 0 ? 0 : R(o->a)); q.b = (unsigned short)(o->b < 0 ? 0 : R(o->b)); q.c = (unsigned short)(o->c < 0 ? 0 : R(o->c)); }
        if (l) p->pro[i] = q; else p->op[i] = q;
    }
    p->nop = c->nop; p->npro = c->npro;
    for (int i = 0; i < 4; i++) { p->pos[i] = R(p->pos[i]); for (int k = 0; k < 4; k++) p->color[i][k] = R(p->color[i][k]); } p->psize = R(p->psize); p->kill = R(p->kill); p->fragz = R(p->fragz);
#define IN(v, i) ((v) && need[(v)->cur[i]] ? map[(v)->cur[i]] : -1)
    for (int i = 0; i < 4; i++) p->fragcoord[i] = IN(c->vfc, i); p->front = IN(c->vff, 0); for (int i = 0; i < 2; i++) p->pcoord[i] = IN(c->vpc, i); p->vid = IN(c->vvid, 0); p->iid = IN(c->viid, 0);
    struct { struct glsl_io *s; int n; struct glsl_io **d; int *dn; } L[3] = { { c->uni, c->nuni, &p->uni, &p->nuni }, { c->in, c->nin, &p->in, &p->nin }, { c->out, c->nout, &p->out, &p->nout } };
    for (int l = 0; l < 3; l++) {
        *L[l].d = calloc((size_t)L[l].n + 1, sizeof **L[l].d); if (!*L[l].d) { glsl_free(p); fail("out of memory", 0); }
        for (int i = 0; i < L[l].n; i++) {
            struct glsl_io o = L[l].s[i]; int *r = (int *)o.r; o.r = malloc((size_t)(o.n + 1) * sizeof *o.r); if (!o.r) { glsl_free(p); fail("out of memory", 0); }
            for (int k = 0; k < o.n; k++) o.r[k] = (unsigned short)(l < 2 && !need[r[k]] ? 65535 : R(r[k]));       /* 65535: an input or uniform nothing reads */
            (*L[l].d)[(*L[l].dn)++] = o;
        }
    }
    return p;
}
void glsl_free(struct glsl_prog *p) {
    if (!p) return;
    struct glsl_io *l[3] = { p->uni, p->in, p->out }; int n[3] = { p->nuni, p->nin, p->nout };
    for (int k = 0; k < 3; k++) if (l[k]) { for (int i = 0; i < n[k]; i++) free(l[k][i].r); free(l[k]); }
    free(p->op); free(p->pro); free(p->tex); free(p->kbits); free(p);
}
static struct var *special(const char *name, struct gty t, int in) { struct var *v = newvar(intern(name, (int)strlen(name)), t, comps(&t), 1); if (in) for (int i = 0; i < v->n; i++) v->cur[i] = newreg(0); return v; }
struct glsl_prog *glsl_compile(const char *src, unsigned n, int fragment, char *err, unsigned errn) {
    struct C *volatile keep = calloc(1, sizeof *c); struct glsl_prog *volatile p = 0; if (errn) err[0] = 0;
    if (!keep) { snprintf(err, errn, "ERROR: 0:0: out of memory"); return 0; }
    c = keep; c->err = err; c->errn = errn; c->frag = fragment;
    if (n > 1u << 20) { snprintf(err, errn, "ERROR: 0:0: the shader is too long"); free(c); return 0; }
    if (!setjmp(c->jb)) {
        c->shash = al(8192 * sizeof(int)); c->chash = al(16384 * sizeof(int));
        for (int i = 0; TY[i]; i++) intern(TY[i], (int)strlen(TY[i]));
        for (int i = 0; WORDS[i]; i++) intern(WORDS[i], (int)strlen(WORDS[i]));
        for (int i = 0; BUILT[i]; i++) intern(BUILT[i], (int)strlen(BUILT[i]));
        if (c->nsym != B_LAST) fail_at(0, "the word tables disagree", 0);
        unsigned s = 0; while (s < n && (src[s] == ' ' || src[s] == '\n' || src[s] == '\r' || src[s] == '\t')) s++;
        c->es3 = n - s > 12 && !strncmp(src + s, "#version 300", 12);
        define("GL_ES", 1); define("__VERSION__", c->es3 ? 300 : 100); define("GL_FRAGMENT_PRECISION_HIGH", 1); define("GL_OES_standard_derivatives", 1); define("GL_EXT_shader_texture_lod", 1); define("GL_EXT_frag_depth", 1); define("GL_EXT_draw_buffers", 1);
        preprocess(src, (int)n);
        c->kb = 0; kbit(0);                                           /* constant 0 is what a variable holds before it is set */
        static const struct { const char *n; int v; } K[] = { { "gl_MaxVertexAttribs", 16 }, { "gl_MaxVertexUniformVectors", 1024 }, { "gl_MaxVaryingVectors", 16 }, { "gl_MaxVertexTextureImageUnits", 16 }, { "gl_MaxCombinedTextureImageUnits", 32 }, { "gl_MaxTextureImageUnits", 16 }, { "gl_MaxFragmentUniformVectors", 1024 }, { "gl_MaxDrawBuffers", 4 } };
        for (unsigned i = 0; i < sizeof K / sizeof *K; i++) special(K[i].n, ty(GT_INT, 1, 1), 0)->cur[0] = ki(K[i].v);
        c->kill = special("gl_kill ", ty(GT_BOOL, 1, 1), 0); struct gty v4 = ty(GT_FLOAT, 4, 1), f1 = ty(GT_FLOAT, 1, 1);
        if (fragment) {
            c->vfc = special("gl_FragCoord", v4, 1); c->vff = special("gl_FrontFacing", ty(GT_BOOL, 1, 1), 1); c->vpc = special("gl_PointCoord", ty(GT_FLOAT, 2, 1), 1);
            c->vcolor = special("gl_FragColor", v4, 0); v4.arr = 4; c->vdata = special("gl_FragData", v4, 0); c->vfragz = special(c->es3 ? "gl_FragDepth" : "gl_FragDepthEXT", f1, 0);
        } else { c->vpos = special("gl_Position", v4, 0); c->vpsize = special("gl_PointSize", f1, 0); c->vpsize->cur[0] = kf(1); c->vvid = special("gl_VertexID", ty(GT_INT, 1, 1), 1); c->viid = special("gl_InstanceID", ty(GT_INT, 1, 1), 1); }
        c->nglob = c->nvar;
        while (cur_()->k != K_END) { if (eat(';')) continue; if (isw(W_PRECISION)) { while (!eat(';')) { if (cur_()->k == K_END) fail("syntax error", 0); c->pos++; } continue; } decl(1); }
        struct fn *m = 0; for (int i = 0; i < c->nfn; i++) if (c->fn[i].name == W_MAIN) m = &c->fn[i];
        if (!m) fail("there is no main()", 0);
        c->nlive = 0; enter(1, c->nvar); c->live[0].ret = 0; struct var none; memset(&none, 0, sizeof none); none.level = -1; c->live[0].ret = &none; c->pos = m->body; block();
        p = finish();
    }
    c = keep; for (struct blk *b = c->mem, *q; b; b = q) { q = b->next; free(b); }
    free(c); c = 0; return p;
}

/* ---------------------------------------------------------------- 9. running it ---- */
#define L _Pragma("clang loop vectorize(assume_safety)") for (int l = 0; l < N; l++)
#define F1(e) { L { float x = a->f[l]; d->f[l] = (e); } } break
#define F2(e) { L { float x = a->f[l], y = b->f[l]; d->f[l] = (e); } } break
#define I2(e) { L { int x = a->i[l], y = b->i[l]; d->i[l] = (int)(e); } } break
#define U2(e) { L { unsigned x = a->u[l], y = b->u[l]; d->u[l] = (unsigned)(e); } } break
static inline float fl(float x) { float t = (float)(int)x; t = t > x ? t - 1.0f : t; return x < 8388608.0f && x > -8388608.0f ? t : x; }
static inline float tr(float x) { return x < 8388608.0f && x > -8388608.0f ? (float)(int)x : x; }
static inline float rn(float x) { float t = fl(x + 0.5f); return t; }
static inline float ab(float x) { return __builtin_fabsf(x); }
static inline float bits_f(int i) { union { int i; float f; } v; v.i = i; return v.f; }
static inline int f_bits(float f) { union { int i; float f; } v; v.f = f; return v.i; }
static inline float sin_(float x) {                                   /* to the nearest half turn, then a polynomial: about 1e-6 off at worst for small x */
    float k = rn(x * 0.3183098861837907f); int odd = (int)k & 1; x = (x - k * 3.140625f) - k * 9.67653589793e-4f; float s = x * x;
    float r = x + x * s * (-0.16666654611f + s * (8.3321608736e-3f + s * (-1.9515295891e-4f + s * 2.6e-6f))); return odd ? -r : r;
}
static inline float exp2_(float x) {
    x = x > 127.999f ? 127.999f : x; x = x > -126.0f ? x : -126.0f; float k = fl(x), f = x - k;
    float p = 1.0f + f * (0.6931471806f + f * (0.2402265070f + f * (0.0555041087f + f * (0.0096181291f + f * (0.0013333558f + f * 0.000154353f))))); return p * bits_f((int)((unsigned)((int)k + 127) << 23));
}
static inline float log2_(float x) {
    int i = f_bits(x), e = (int)((unsigned)i - 0x3F3504F3u) >> 23; float m = bits_f((int)((unsigned)i - ((unsigned)e << 23))), t = (m - 1.0f) / (m + 1.0f), s = t * t;
    float r = (float)e + t * (2.8853900817779268f + s * (0.9617966939f + s * (0.5770780163f + s * (0.4121985831f + s * 0.3205988979f)))); return x > 0.0f ? r : bits_f((int)0xFF800000);
}
static inline float atan_(float x) {
    float a = ab(x), big = a > 1.0f ? 1.0f : 0.0f, t = a > 1.0f ? 1.0f / a : a, s = t * t;
    float r = t + t * s * (-0.3333314528f + s * (0.1999355085f + s * (-0.1420889944f + s * (0.1065626393f + s * (-0.0752896400f + s * (0.0429096138f + s * (-0.0161657367f + s * 0.0028662257f))))))); r = big > 0.0f ? 1.5707963267948966f - r : r; return x < 0.0f ? -r : r;
}
static inline float asin_(float x) {
    float a = ab(x); a = a > 1.0f ? 1.0f : a; float big = a > 0.5f ? 1.0f : 0.0f, z = a > 0.5f ? (1.0f - a) * 0.5f : a * a, s = a > 0.5f ? __builtin_sqrtf(z) : a;
    float r = s + s * z * (1.6666752422e-1f + z * (7.4953002686e-2f + z * (4.5470025998e-2f + z * (2.4181311049e-2f + z * 4.2163199048e-2f)))); r = big > 0.0f ? 1.5707963267948966f - 2.0f * r : r; return x < 0.0f ? -r : r;
}
static void run1(const struct glsl_op *op, int n, glane *R, glsl_sample fn, const struct glsl_tex *tex, void *u) {
    static const glane zero; unsigned long steps = 0;
    for (int pc = 0; pc < n; pc++) {
        const struct glsl_op *o = &op[pc]; glane *d = &R[o->d]; const glane *a = &R[o->a], *b = &R[o->b], *c_ = &R[o->c];
        switch (o->op) {
        case O_NOP: break;
        case O_MOV: *d = *a; break;
        case O_FADD: F2(x + y); case O_FSUB: F2(x - y); case O_FMUL: F2(x * y); case O_FDIV: F2(x / y);
        case O_FMAD: { L d->f[l] = a->f[l] * b->f[l] + c_->f[l]; } break;
        case O_FNMS: { L d->f[l] = c_->f[l] - a->f[l] * b->f[l]; } break;
        case O_FNEG: F1(-x); case O_FABS: F1(ab(x)); case O_FSIGN: F1((x > 0.0f ? 1.0f : 0.0f) - (x < 0.0f ? 1.0f : 0.0f));
        case O_FLOOR: F1(fl(x)); case O_CEIL: F1(-fl(-x)); case O_TRUNC: F1(tr(x)); case O_ROUND: F1(rn(x)); case O_FRACT: F1(x - fl(x)); case O_FMOD: F2(x - y * fl(x / y));
        case O_FMIN: F2(y < x ? y : x); case O_FMAX: F2(x < y ? y : x);
        case O_SQRT: F1(__builtin_sqrtf(x)); case O_RSQ: F1(1.0f / __builtin_sqrtf(x));
        case O_SIN: F1(sin_(x)); case O_COS: F1(sin_(x + 1.5707963267948966f)); case O_ASIN: F1(asin_(x)); case O_ATAN: F1(atan_(x));
        case O_ATAN2: { L { float y = a->f[l], x = b->f[l], r = atan_(y / (x == 0.0f ? 1e-30f : x)); float pi = y < 0.0f ? -3.1415926535897932f : 3.1415926535897932f; d->f[l] = x < 0.0f ? r + pi : r; } } break;
        case O_EXP2: F1(exp2_(x)); case O_LOG2: F1(log2_(x));
        case O_POW: { L { float x = a->f[l], y = b->f[l], r = exp2_(y * log2_(x > 1e-37f ? x : 1e-37f)); d->f[l] = x > 0.0f ? r : y == 0.0f ? 1.0f : 0.0f; } } break;
        case O_FLT: { L d->i[l] = -(a->f[l] < b->f[l]); } break; case O_FLE: { L d->i[l] = -(a->f[l] <= b->f[l]); } break; case O_FEQ: { L d->i[l] = -(a->f[l] == b->f[l]); } break; case O_FNE: { L d->i[l] = -(a->f[l] != b->f[l]); } break;
        case O_IADD: U2(x + y); case O_ISUB: U2(x - y); case O_IMUL: U2(x * y);
        case O_IDIV: for (int l = 0; l < N; l++) { int x = a->i[l], y = b->i[l]; d->i[l] = y == 0 ? 0 : y == -1 ? (int)(0u - (unsigned)x) : x / y; } break;
        case O_IMOD: for (int l = 0; l < N; l++) { int x = a->i[l], y = b->i[l]; d->i[l] = y == 0 || y == -1 ? 0 : x % y; } break;
        case O_UDIV: for (int l = 0; l < N; l++) { unsigned y = b->u[l]; d->u[l] = y ? a->u[l] / y : 0; } break; case O_UMOD: for (int l = 0; l < N; l++) { unsigned y = b->u[l]; d->u[l] = y ? a->u[l] % y : 0; } break;
        case O_ILT: I2(-(x < y)); case O_ILE: I2(-(x <= y)); case O_ULT: U2(-(x < y)); case O_ULE: U2(-(x <= y)); case O_IEQ: I2(-(x == y));
        case O_AND: U2(x & y); case O_OR: U2(x | y); case O_XOR: U2(x ^ y); case O_NOT: { L d->u[l] = ~a->u[l]; } break; case O_ANDN: U2(x & ~y);
        case O_SHL: U2(x << (y & 31)); case O_SHR: I2(x >> (y & 31)); case O_USHR: U2(x >> (y & 31));
        case O_F2I: { L { float x = a->f[l]; x = x > 2147483520.0f ? 2147483520.0f : x > -2147483520.0f ? x : -2147483520.0f; d->i[l] = (int)x; } } break;
        case O_F2U: { L { float x = a->f[l]; x = x > 4294967040.0f ? 4294967040.0f : x > 0.0f ? x : 0.0f; d->u[l] = (unsigned)x; } } break;
        case O_I2F: { L d->f[l] = (float)a->i[l]; } break; case O_U2F: { L d->f[l] = (float)a->u[l]; } break;
        case O_SEL: { L d->u[l] = (b->u[l] & a->u[l]) | (c_->u[l] & ~a->u[l]); } break;
        case O_DDX: for (int q = 0; q < N; q += 4) { float p = a->f[q + 1] - a->f[q], r = a->f[q + 3] - a->f[q + 2]; d->f[q] = d->f[q + 1] = p; d->f[q + 2] = d->f[q + 3] = r; } break;
        case O_DDY: for (int q = 0; q < N; q += 4) { float p = a->f[q + 2] - a->f[q], r = a->f[q + 3] - a->f[q + 1]; d->f[q] = d->f[q + 2] = p; d->f[q + 1] = d->f[q + 3] = r; } break;
        case O_IDX: { unsigned st = o->c >> 12, cn = o->c & 4095; glane t; for (int l = 0; l < N; l++) { unsigned k = b->u[l]; t.u[l] = a[(k < cn ? k : (int)k < 0 ? 0 : cn - 1) * st].u[l]; } *d = t; } break;
        case O_TEX: { const struct glsl_tex *t = &tex[o->c]; glane *out[4] = { &R[t->out[0]], &R[t->out[1]], &R[t->out[2]], &R[t->out[3]] }; if (fn) fn(u, t, &R[t->in[0]], &R[t->in[1]], &R[t->in[2]], t->mode ? &R[t->in[3]] : 0, out); else for (int k = 0; k < 4; k++) *out[k] = zero; } break;
        case O_JNONE: { unsigned m = 0; L m |= a->u[l]; if (!m) pc = (int)(o->b | (unsigned)o->c << 16) - 1; } break;
        case O_JANY: { unsigned m = 0; L m |= a->u[l]; if (m && ++steps < 100000) pc = (int)(o->b | (unsigned)o->c << 16) - 1; } break;
        case O_JMP: if (++steps < 100000) pc = (int)(o->b | (unsigned)o->c << 16) - 1; break;      /* a page's loop that never ends stops here */
        }
    }
}
void glsl_run(const struct glsl_prog *p, const struct glsl_op *op, int n, glane *r, glsl_sample fn, void *u) { run1(op, n, r, fn, p->tex, u); }
