/* web.h (26.7.0): what browser.c and browser_ui.h ask web.c, the engine's side of Blackcomb, about the page it drew. */
#ifndef WEB_H
#define WEB_H
struct web_field { int node, el, form, secret; unsigned nth; char name[32]; };   /* see web_field_at; form: its number among every <form>, hidden ones too, -1 for none; nth: among its form's fields of that name (26.9.0) */
int web_field_at(int px, int py, struct web_field *f);   /* 1 a text field, 2 a submit button, 3 a checkbox, radio or select (26.8.0), 0 none */
void web_toggle(int node);   /* 26.8.0: a click on a checkbox, radio or select of a page with no scripts */
int web_next_value(int node, char *out, unsigned cap);   /* 26.8.0: a select's next option's value, -1 for another control */
int web_modal(void);   /* 26.25.0: the page has a dialog open over it, drawn at its top (data-jt-modal) */
int web_listens(void);   /* 26.8.0: the page's scripts listen for clicks or fields (data-jt-click) */
void web_set_text(int node, const char *t, unsigned n);   /* typed text drawn in a field of a page with no scripts */
int web_click_at(int px, int py); int web_prevented(void); int web_go(char *out, unsigned cap);
int web_load(const char *h, unsigned n);
/* 26.23.0: a running page's pictures (web.c) */
int web_frame(unsigned *fb, unsigned pitch, int x, int y, int w, int h, int scroll, int zoom2, int *r);
int web_canvas_at(int px, int py); int web_wheels(void);
int page_live(void); int page_due(void); void page_drawn(void); void page_tell(const char *s, unsigned n); void page_end(void);   /* appwin.c */
const char *page_text(unsigned *n); void page_text_read(void);
#endif
