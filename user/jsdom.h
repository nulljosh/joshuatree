/* jsdom.h (26.2.0, toward 27's browser, part two): a page's scripts run over a DOM, and the page they leave comes back
   as HTML. One call, the same on the Pi (user/qjs_pi.c's `qjs --page IN OUT`, at EL0) and on the host
   (tools/web/jtlayout.c --js), so the host can hold what scripts make to Chrome's pictures. See user/jsdom.c. */
#ifndef JSDOM_H
#define JSDOM_H
#include "../third_party/quickjs/quickjs.h"
/* Parses html[0..n) (drivers/dom.c), runs its scripts in order (external ones through load; defer and async ones after the page) (each sees the page only as far as itself, as a parser would), fires
   DOMContentLoaded and load, runs promise jobs and timers (at most 1000), and serialises the document. url is the page's
   address for location. Returns a malloc'd NUL-terminated page and its length in *outn, or 0 (out of memory, or the
   page did not parse). Script errors do not stop the page: each is reported through log ("jsdom: " lines). */
/* 26.3.0: a <script src>'s text, from whoever fetched it: k counts the page's <script src> elements in the order they
   are first parsed (0 for the first), src is the attribute as written. A malloc'd text and its length in *n, or 0 when
   it did not load (that script is skipped, as a browser skips one whose fetch failed). */
typedef char *(*jsdom_load)(void *u, int k, const char *src, unsigned *n);
/* 26.4.0: events is the clicks so far, one a line, each an element number (the data-jt-n the last run stamped) or a
   selector (the host's checks); each runs, with what it sets off, before the next. When anything listens for clicks the
   page comes back with every element numbered (data-jt-n), its root marked data-jt-click, and data-jt-prevented when the
   last click's default was prevented. 0 or "" for none. */
char *jsdom_run(const char *html, unsigned n, const char *url, const char *events, unsigned *outn, void (*log)(const char *line), jsdom_load load, void *u);
#endif
