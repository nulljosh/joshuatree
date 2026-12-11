/* web.h (26.7.0): what browser.c and browser_ui.h ask web.c, the engine's side of Blackcomb, about the page it drew. */
#ifndef WEB_H
#define WEB_H
struct web_field { int node, el, form, secret; unsigned nth; char name[32]; };   /* see web_field_at */
int web_field_at(int px, int py, struct web_field *f);   /* 1 a text field, 2 a submit button, 0 neither */
void web_set_text(int node, const char *t, unsigned n);   /* typed text drawn in a field of a page with no scripts */
int web_click_at(int px, int py); int web_prevented(void); int web_go(char *out, unsigned cap);
#endif
