/* json.h, 30.57.0: reading a server's JSON where it lies, for programs that only show it (temida.c, trippy.c). Nothing is
   built or copied: member() and first()/next() hand back where a value starts, text() copies one out as plain words the Pi
   can draw. A value that is not whole is not there, so a reply cut short shows the part that came. */
#ifndef JT_JSON_H
#define JT_JSON_H
#define TEXT 1200   /* the most text() hands back */

static const char *gap(const char *p) { while (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t' || *p == ',' || *p == ':') p++; return p; }
static const char *past(const char *p) {   /* just after the value at p, or 0 when it is not whole */
    int deep = 0;
    do {
        if (*p == '"') { for (p++; *p && *p != '"'; p++) if (*p == '\\' && p[1]) p++; if (!*p) return 0; p++; }
        else if (*p == '{' || *p == '[') { deep++; p++; }
        else if (*p == '}' || *p == ']') { deep--; p++; }
        else if (deep) { if (!*p) return 0; p++; }
        else { const char *s = p; while (*p && *p != ',' && *p != '}' && *p != ']' && *p > ' ') p++; return p > s ? p : 0; }   /* never nothing: a stray byte would be walked for ever */
    } while (deep > 0);
    return deep ? 0 : p;
}
static const char *member(const char *o, const char *name) {   /* where o's member of that name starts, or 0 */
    if (!o || *o != '{') return 0;
    for (const char *p = gap(o + 1); *p == '"'; ) {
        const char *k = p + 1, *e = past(p); if (!e) return 0;
        const char *v = gap(e); int i = 0; while (name[i] && k[i] == name[i]) i++;
        if (!name[i] && k[i] == '"') return v;
        if (!(p = past(v))) return 0;
        p = gap(p);
    }
    return 0;
}
static const char *first(const char *a) { if (!a || *a != '[') return 0; const char *p = gap(a + 1); return *p && *p != ']' && past(p) ? p : 0; }
static const char *next(const char *p) { const char *e = past(p); if (!e) return 0; p = gap(e); return *p && *p != ']' && past(p) ? p : 0; }
static int plain(char *o, int n, unsigned c) {   /* one letter of theirs as the Pi can draw it */
    const char *s = c == 0x2018 || c == 0x2019 ? "'" : c == 0x201C || c == 0x201D ? "\"" : c >= 0x2010 && c <= 0x2015 ? "-" : c == 0x2026 ? "..." : c == 0xA0 ? " " : c >= 0xE8 && c <= 0xEB ? "e" : c >= 0xE0 && c <= 0xE5 ? "a" : c == 0xE7 ? "c" : c >= 0xF2 && c <= 0xF6 ? "o" : 0;
    if (s) { while (*s) o[n++] = *s++; return n; }
    o[n++] = c == '\n' ? '\n' : c == '\t' ? ' ' : c >= 32 && c < 127 ? (char)c : '?'; return n;
}
static int hex(char c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; }
static const char *text(const char *v, char *o) {   /* a string, a number or a yes, as words: TEXT bytes at most */
    int n = 0; o[0] = 0;
    if (!v || *v == '{' || *v == '[') return o;
    if (*v != '"') { while (*v && *v != ',' && *v != '}' && *v != ']' && *v > ' ' && n < 40) o[n++] = *v++; o[n] = 0; if (n == 4 && o[0] == 'n' && o[1] == 'u') o[0] = 0; return o; }
    for (v++; *v && *v != '"' && n < TEXT - 4; ) {
        unsigned char c = (unsigned char)*v++;
        unsigned u = c;
        if (c == '\\' && *v) {
            char e = *v++;
            if (e == 'u') { u = 0; for (int i = 0; i < 4 && hex(*v) >= 0; i++) u = u * 16 + (unsigned)hex(*v++); }
            else u = e == 'n' ? '\n' : e == 't' || e == 'r' ? ' ' : (unsigned char)e;
        } else if (c >= 0x80) {   /* UTF-8 */
            int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1; u = c & (0x3F >> more);
            while (more-- && (*v & 0xC0) == 0x80) u = u << 6 | (*v++ & 0x3F);
        }
        n = plain(o, n, u);
    }
    o[n] = 0; return o;
}

/* One drawn line of s from *at into t (164 bytes), at most w wide: a new line in the text ends it, a word too long for
   the window is cut. 0 when s is done. */
static int wrap_line(const char *s, int *at, int face, int w, char *t) {
    int i = *at, k = 0, stop = 0;
    if (!s[i]) return 0;
    for (int j = i; s[j] && s[j] != '\n' && k < 160; ) { t[k++] = s[j++]; t[k] = 0; if (jt_text_width(face, t) > w) { k--; break; } if (!s[j] || s[j] == ' ' || s[j] == '\n') stop = k; }
    if (!stop) stop = k ? k : s[i] != '\n';
    t[stop] = 0; i += stop; while (s[i] == ' ') i++; if (s[i] == '\n') i++;
    *at = i; return 1;
}
#endif
