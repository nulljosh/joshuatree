/* notes_md.h, 41: the Markdown a note is drawn with. The file stays the plain text that was typed; only the drawing changes.
   st[i]: 0 plain, 1 bold, 2 a marker (dim in the editor, left out of the preview), 3 a bullet's dash, drawn as a dot.
   ponytail: headings, **bold** and bullets. Italics wait for a slanted face, tables and links for a slice that needs them. */
static void md_style(const char *s, int n, unsigned char *st) {
    int first = 1;
    for (int a = 0, e; a <= n; a = e + 1) {
        for (e = a; e < n && s[e] != '\n'; e++) st[e] = 0;
        st[e] = 0;
        int h = 0; while (a + h < e && h < 3 && s[a + h] == '#') h++;
        int head = h && a + h < e && s[a + h] == ' ', from = a;
        if (head) { for (; from <= a + h; from++) st[from] = 2; }
        else if (e - a >= 2 && s[a] == '-' && s[a + 1] == ' ') { st[a] = 3; from = a + 2; }
        if (head || first) for (int i = from; i < e; i++) st[i] = 1;
        for (int i = from; i + 4 < e; i++) {
            if (s[i] != '*' || s[i + 1] != '*') continue;
            int j = i + 3; while (j + 1 < e && !(s[j] == '*' && s[j + 1] == '*')) j++;
            if (j + 1 >= e) break;
            st[i] = st[i + 1] = st[j] = st[j + 1] = 2;
            for (int k = i + 2; k < j; k++) st[k] = 1;
            i = j + 1;
        }
        first = 0;
    }
}
