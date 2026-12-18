#ifndef DOM_H
#define DOM_H
/* 25.1.0, toward 26 (a real browser, part one): HTML to a tree, the first stage of the layout engine (dom.c, then css.c's
   cascade over it). Tag soup is parsed the way browsers do it in spirit, not to the letter of the HTML5 tree builder:
   tags and attributes (quoted, unquoted, bare) are read, comments and doctypes dropped, <script>, <style>, <textarea> and
   <title> read as raw text up to their own end tag, void elements never take children, a block tag closes an open <p>,
   <li> closes an open <li> (as <dt>/<dd>, <tr>, <td>/<th> and <option> do theirs), and an end tag closes everything above
   its match or is ignored when nothing matches. Entities in text and attribute values become UTF-8. A <script>'s and a <style>'s
   text is its one text child, raw (26.2.0, for user/jsdom.c); a <style>'s is also the page's sheet.
   Everything lives in one arena the caller hands over; nothing is allocated. Integer only (the kernel builds with
   -mgeneral-regs-only). Node 0 is the root; indices, -1 for none. tools/checks/dom-css-host-check.sh. */

#define DOM_ELEM 1
#define DOM_TEXT 2
#define DOM_COMMENT 8     /* only from dom_parse_keep: scripts find their places by comments */
#define DOM_TAG 48        /* a tag name is kept lowercase, cut to 47 characters: at 11, two custom elements such as MDN's mdn-search-button and mdn-search-modal were one */
#define DOM_SHEETS 16     /* <style> blocks and <link rel=stylesheet> hrefs the page names, in order */

struct dom_node {
    unsigned char type;
    char tag[DOM_TAG];
    int parent, child, last, next;
    const char *text; unsigned tlen;     /* a text node's decoded text (in the arena) */
    const char *attrs; unsigned alen;    /* an element's attributes, decoded, as name\0value\0 pairs */
    int style;                           /* css.c: its computed style, -1 before the cascade */
};

struct dom {
    struct dom_node *n; unsigned count, cap;
    char *buf; unsigned used, size;      /* the arena's byte half: decoded text and attributes */
    const char *sheet[DOM_SHEETS]; unsigned sheet_len[DOM_SHEETS]; unsigned char sheet_link[DOM_SHEETS]; unsigned nsheet;   /* a <style>'s text is in the
                                         arena; a link's href points into the page it was read from */
    int body;                            /* the <body> element, or the root when there is none */
    const char *title; unsigned title_len;
    unsigned truncated;                  /* 1 when the arena or the nesting limit ran out (the tree so far is still whole) */
};

/* Parses html[0..n) into d using arena[0..size). Returns 1, or 0 when the arena is too small for even the root. */
int dom_parse(struct dom *d, const char *html, unsigned n, void *arena, unsigned size);
int dom_parse_keep(struct dom *d, const char *html, unsigned n, void *arena, unsigned size);   /* the same, with each <!-- --> a DOM_COMMENT node, for user/jsdom.c */
/* An element's attribute (name lowercase): 1 and its value, or 0. A bare attribute has the value "". */
int dom_attr(const struct dom *d, int k, const char *name, const char **v, unsigned *vn);
/* 1 when the element's class attribute holds the word w[0..wn). */
int dom_has_class(const struct dom *d, int k, const char *w, unsigned wn);
/* The element's position among its parent's element children, from 1, and how many there are (for :first-child, :nth-child). */
unsigned dom_elem_index(const struct dom *d, int k, unsigned *of);
/* The previous element sibling, or -1 (for the + and ~ combinators). */
int dom_prev_elem(const struct dom *d, int k);
#endif
