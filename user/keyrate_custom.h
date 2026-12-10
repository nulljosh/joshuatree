/* 18.11.0: Keyrate's custom text, the real app's custom mode (nulljosh/keyrate web/app: tidy = t.replace(/\s+/g, ' ')
 * .trim(), and it never sets a best). Here the text comes from the clipboard, Ctrl+V before the first key, and must fit
 * the 256-byte target: every run of whitespace becomes one space, the ends are trimmed, anything but printable ASCII is
 * dropped (a pasted accent or emoji would be a key nobody can type here), and a longer text is cut at its last whole
 * word inside 255 characters. Pure, so tools/checks/keyrate-custom-check.py runs it on the host. */
#ifndef KEYRATE_CUSTOM_H
#define KEYRATE_CUSTOM_H

#define KR_CUSTOM_MAX 255   /* the target's 256 bytes, its NUL aside */
#define KR_CUSTOM_READ 1024 /* how much of the clipboard is read: enough to fill 255 after tidying most pastes */

static inline int kr_space(unsigned char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }

/* n bytes of in, tidied into out (cap bytes, cap - 1 characters at most). Returns the length; 0 when nothing typeable. */
static inline int kr_tidy(const char *in, int n, char *out, int cap) {
    int k = 0, gap = 0, cut = 0;
    for (int i = 0; i < n; i++) {
        unsigned char c = (unsigned char)in[i];
        if (kr_space(c)) { gap = k > 0; continue; }
        if (c < 33 || c > 126) continue;   /* controls, NUL, and every byte of UTF-8 past ASCII */
        if (k + (gap ? 2 : 1) > cap - 1) { cut = !gap; break; }   /* full: mid-word unless this starts a new one */
        if (gap) { out[k++] = ' '; gap = 0; }
        out[k++] = (char)c;
    }
    if (cut) {   /* back to the last whole word, if there is a space to go back to */
        int s = k; while (s > 0 && out[s - 1] != ' ') s--;
        if (s > 0) k = s - 1;
    }
    out[k] = 0;
    return k;
}

#endif
