/* jsdom.h (26.2.0, toward 27's browser, part two): a page's scripts run over a DOM, and the page they leave comes back
   as HTML. One call, the same on the Pi (user/qjs_pi.c's `qjs --page IN OUT`, at EL0) and on the host
   (tools/web/jtlayout.c --js), so the host can hold what scripts make to Chrome's pictures. See user/jsdom.c. */
#ifndef JSDOM_H
#define JSDOM_H
#include "../third_party/quickjs/quickjs.h"
/* Parses html[0..n) (drivers/dom.c), runs its inline scripts in order (each sees the page only as far as itself, as a parser would), fires
   DOMContentLoaded and load, runs promise jobs and timers (at most 1000), and serialises the document. url is the page's
   address for location. Returns a malloc'd NUL-terminated page and its length in *outn, or 0 (out of memory, or the
   page did not parse). Script errors do not stop the page: each is reported through log ("jsdom: " lines). */
char *jsdom_run(const char *html, unsigned n, const char *url, unsigned *outn, void (*log)(const char *line));
#endif
