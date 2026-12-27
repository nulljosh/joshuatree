/* davey_sim.h, 30.61.0: Davey's typed syntax with no drawing, so a check can read it on the Mac.
 *
 * Ported from Joshua's Davey (nulljosh/davey, src/lib/syntax.js): one line per row; "# Title" a banner, "Email" an input, [Sign in] a
 * button, [x] and [ ] checkboxes, (o) and ( ) radios, [v Country] a select, --- a divider, | a | b | table rows, anything else text.
 * Two or more spaces put parts side by side. Flowcharts, sequence diagrams and trees stay in the full app. */
#ifndef DAVEY_SIM_H
#define DAVEY_SIM_H

#define DV_DOC   4096
#define DV_PARTS 96
#define DV_WORDS 96
enum { DV_TEXT, DV_BANNER, DV_INPUT, DV_BUTTON, DV_CHECK, DV_RADIO, DV_SELECT, DV_DIVIDER, DV_TABLE };
struct dv_part { short kind, on, row, at; char s[DV_WORDS]; };   /* at: where the x or o of a box is in the text, to tick it */

static const char *const dv_template[5] = {
    "# Sign in\n\"Email\"\n\"Password\"\n[x] Remember me\n[Sign in]  [Create account]",
    "# Settings\n[x] Notifications\n[ ] Dark mode\n[v English]\n---\n[Sign out]",
    "# Inbox\n\"Search\"\n| From | Subject |\n| Ada | Lunch? |\n| Grace | The build |\n| Alan | Notes |",
    "# Lunch\nFrom Ada, 12:04\n---\nAre you free at one?\nThe usual place.\n[Reply]  [Archive]",
    "# Inbox\n\n\nNothing here yet.\nNew mail shows up here.\n\n[Compose]",
};

static void dv_words(struct dv_part *p, int kind, const char *s, int n) {
    p->kind = (short)kind; p->on = 0; p->at = -1;
    while (n && (*s == ' ' || *s == '\t')) s++, n--;
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t')) n--;
    if (n > DV_WORDS - 1) n = DV_WORDS - 1;
    for (int i = 0; i < n; i++) p->s[i] = s[i];
    p->s[n] = 0;
}
/* one part from doc[a..b), a line or a piece of one */
static void dv_chunk(const char *d, int a, int b, struct dv_part *p) {
    const char *s = d + a; int n = b - a;
    if (n > 4 && s[0] == '[' && (s[1] == ' ' || s[1] == 'x' || s[1] == 'X') && s[2] == ']' && s[3] == ' ') { dv_words(p, DV_CHECK, s + 4, n - 4); p->on = s[1] != ' '; p->at = (short)(a + 1); }
    else if (n > 4 && s[0] == '(' && (s[1] == ' ' || s[1] == 'o' || s[1] == 'O') && s[2] == ')' && s[3] == ' ') { dv_words(p, DV_RADIO, s + 4, n - 4); p->on = s[1] != ' '; p->at = (short)(a + 1); }
    else if (n > 3 && s[0] == '[' && s[1] == 'v' && s[2] == ' ' && s[n - 1] == ']') dv_words(p, DV_SELECT, s + 3, n - 4);
    else if (n >= 2 && s[0] == '"' && s[n - 1] == '"') dv_words(p, DV_INPUT, s + 1, n - 2);
    else if (n > 2 && s[0] == '[' && s[n - 1] == ']') dv_words(p, DV_BUTTON, s + 1, n - 2);
    else dv_words(p, DV_TEXT, s, n);
}
/* The parts of the screen, in order, each with its row. Returns how many. */
static int dv_parse(const char *d, struct dv_part *out, int max) {
    int n = 0, row = 0;
    for (int i = 0; d[i] && n < max;) {
        int e = i; while (d[e] && d[e] != '\n') e++;
        int a = i, b = e;
        while (a < b && (d[a] == ' ' || d[a] == '\t' || d[a] == '\r')) a++;
        while (b > a && (d[b - 1] == ' ' || d[b - 1] == '\t' || d[b - 1] == '\r')) b--;
        i = d[e] ? e + 1 : e;
        if (a == b) { if (n) row++; continue; }
        int dashes = a; while (dashes < b && d[dashes] == '-') dashes++;
        if (dashes == b && b - a >= 3) { dv_words(&out[n], DV_DIVIDER, "", 0); out[n++].row = (short)row; }
        else if (b - a > 2 && d[a] == '#' && d[a + 1] == ' ') { dv_words(&out[n], DV_BANNER, d + a + 2, b - a - 2); out[n++].row = (short)row; }
        else if (b - a >= 2 && d[a] == '|' && d[b - 1] == '|') { dv_words(&out[n], DV_TABLE, d + a, b - a); out[n++].row = (short)row; }
        else for (int s = a; s < b && n < max;) {   /* side by side where two or more spaces part them */
            int t = s; while (t < b && !(d[t] == ' ' && t + 1 < b && d[t + 1] == ' ')) t++;
            dv_chunk(d, s, t, &out[n]); out[n++].row = (short)row;
            s = t; while (s < b && d[s] == ' ') s++;
        }
        row++;
    }
    return n;
}

/* ---- the character grid, to paste anywhere ---- */
struct dv_out { char *s; int n, cap; };
static void dv_put(struct dv_out *o, const char *s) { while (*s && o->n < o->cap - 1) o->s[o->n++] = *s++; o->s[o->n] = 0; }
static void dv_rep(struct dv_out *o, char c, int k) { char t[2] = {c, 0}; while (k-- > 0) dv_put(o, t); }
static int dv_len(const char *s) { int n = 0; while (s[n]) n++; return n; }
/* cell k of a "| a | b |" line into out; 0 when there is no such cell */
static int dv_cell(const char *line, int k, char *out, int cap) {
    const char *p = line;
    if (*p == '|') p++;
    for (; k > 0; k--) { while (*p && *p != '|') p++; if (!*p) return 0; p++; }
    if (!*p) return 0;
    while (*p == ' ') p++;
    int n = 0; while (*p && *p != '|' && n < cap - 1) out[n++] = *p++;
    while (n && out[n - 1] == ' ') n--;
    out[n] = 0;
    return 1;
}
static int dv_wide(const struct dv_part *p) {
    int l = dv_len(p->s);
    switch (p->kind) {
    case DV_INPUT: return 4 + l + (14 - l > 2 ? 14 - l : 2);
    case DV_BUTTON: return l + 4;
    case DV_CHECK: case DV_RADIO: return l + 4;
    case DV_SELECT: return (l > 12 ? l : 12) + 4;
    case DV_BANNER: return l + 4;
    case DV_DIVIDER: return 40;
    default: return l;
    }
}
static void dv_line(struct dv_out *o, const struct dv_part *p, int k) {   /* line k of the part, padded to its width */
    int l = dv_len(p->s), w = dv_wide(p);
    if (p->kind == DV_BANNER) { if (k == 1) { dv_put(o, "| "); dv_put(o, p->s); dv_put(o, " |"); } else { dv_put(o, "+"); dv_rep(o, '-', w - 2); dv_put(o, "+"); } return; }
    if (k) { dv_rep(o, ' ', w); return; }
    switch (p->kind) {
    case DV_INPUT: dv_put(o, "[ "); dv_put(o, p->s); dv_rep(o, '_', 14 - l > 2 ? 14 - l : 2); dv_put(o, " ]"); break;
    case DV_BUTTON: dv_put(o, "[ "); dv_put(o, p->s); dv_put(o, " ]"); break;
    case DV_CHECK: dv_put(o, p->on ? "[x] " : "[ ] "); dv_put(o, p->s); break;
    case DV_RADIO: dv_put(o, p->on ? "(o) " : "( ) "); dv_put(o, p->s); break;
    case DV_SELECT: dv_put(o, "[v "); dv_put(o, p->s); dv_rep(o, ' ', 12 - l); dv_put(o, "]"); break;
    case DV_DIVIDER: dv_rep(o, '-', 40); break;
    default: dv_put(o, p->s);
    }
}
/* The whole screen as text. parts: room for DV_PARTS. Returns the length. */
static int dv_art(const char *d, struct dv_part *parts, char *out, int cap) {
    struct dv_out o = {out, 0, cap}; out[0] = 0;
    int n = dv_parse(d, parts, DV_PARTS);
    for (int i = 0; i < n;) {
        if (parts[i].kind == DV_TABLE) {   /* the lines of one table share their columns */
            int e = i; while (e < n && parts[e].kind == DV_TABLE && parts[e].row == parts[i].row + (e - i)) e++;
            int wide[8] = {0}, cols = 0; char c[DV_WORDS];
            for (int r = i; r < e; r++) for (int k = 0; k < 8 && dv_cell(parts[r].s, k, c, sizeof c); k++) { if (dv_len(c) > wide[k]) wide[k] = dv_len(c); if (k + 1 > cols) cols = k + 1; }
            for (int r = i; r <= e; r++) {
                if (r == i || r == i + 1 || r == e) { for (int k = 0; k < cols; k++) { dv_put(&o, "+"); dv_rep(&o, '-', wide[k] + 2); } dv_put(&o, "+\n"); }
                if (r == e) break;
                for (int k = 0; k < cols; k++) { c[0] = 0; dv_cell(parts[r].s, k, c, sizeof c); dv_put(&o, "| "); dv_put(&o, c); dv_rep(&o, ' ', wide[k] - dv_len(c) + 1); }
                dv_put(&o, "|\n");
            }
            i = e;
        } else {
            int e = i, tall = 1; while (e < n && parts[e].row == parts[i].row) { if (parts[e].kind == DV_BANNER) tall = 3; e++; }
            for (int k = 0; k < tall; k++) {
                for (int j = i; j < e; j++) { if (j > i) dv_put(&o, "  "); dv_line(&o, &parts[j], k); }
                while (o.n && o.s[o.n - 1] == ' ') o.s[--o.n] = 0;
                dv_put(&o, "\n");
            }
            i = e;
        }
        if (i < n) dv_put(&o, "\n");
    }
    return o.n;
}
/* "/api/davey?q=..." into path (128 at most, what the Pi may ask for). 0 when the words do not fit. */
static int dv_path(const char *q, char *path, int cap) {
    static const char *const hex = "0123456789ABCDEF";
    struct dv_out o = {path, 0, cap}; dv_put(&o, "/api/davey?q=");
    for (; *q; q++) {
        unsigned char c = (unsigned char)*q; char t[4] = {(char)c, 0, 0, 0};
        if (c == ' ') t[0] = '+';
        else if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_' || c == ',')) { t[0] = '%'; t[1] = hex[c >> 4]; t[2] = hex[c & 15]; }
        if (o.n + dv_len(t) >= cap) return 0;
        dv_put(&o, t);
    }
    return o.n;
}
#endif
