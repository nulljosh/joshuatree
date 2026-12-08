#ifndef LIBJT_TEXT_H
#define LIBJT_TEXT_H
/* libjt: antialiased text for ring-3 apps. Draws DejaVu Sans glyphs
   (pre-rendered from the kernel's own font data by tools/gen/gen_user_text.c,
   see user/libjt/aafont.h) into the window framebuffer, alpha-blending each
   glyph's coverage over whatever pixel is already there, so text sits on any
   background with smooth edges. Text is bytes, Latin-1: ASCII plus 0xB0, the
   degree sign. DISPLAY has digits, '-', degree and space only. */
#include "jtsys.h"

enum { JT_FACE_BODY = 0, JT_FACE_BOLD = 1, JT_FACE_DISPLAY = 2 };

/* Pixel width of s in the given face. */
int jt_text_width(int face, const char *s);
/* Line box height, and the baseline's distance from the line top. */
int jt_text_height(int face);
int jt_text_ascent(int face);
/* Draws s with its line top at y and pen starting at x, colour 0x00RRGGBB.
   Clipped to the window. Returns the x after the last glyph. */
int jt_text_draw(struct jt_window_info *w, int face, int x, int y, unsigned rgb, const char *s);
/* Half the face's size, for a hi-res window only (hires.h): the small dates in Calendar's year view. Same pen rule as
   jt_text_draw, the 1x advances halved. Returns the logical x after the last glyph, or -1 when the window is not hi-res
   (the caller then keeps its own 1x way). */
int jt_text_draw_half(struct jt_window_info *w, int face, int x, int y, unsigned rgb, const char *s);

/* Like jt_text_draw but pct percent of the face's size (25 to 400), for a hi-res window only (the Hamurapi title): same pen rule,
   the 1x advances times pct/100. Returns the logical x after the last glyph, or -1 when the window is not hi-res. */
int jt_text_draw_pct(struct jt_window_info *w, int face, int x, int y, unsigned rgb, const char *s, int pct);

/* A line of hints, three spaces between them, cut to room pixels (16.0.0): whole hints go from the end until the rest fits, so
   put the one that matters first. The first always stays. Returns buf, 96 bytes. */
static inline const char *jt_text_hints(int face, const char *s, int room, char buf[96]) {
    int n = 0;
    while (s[n] && n < 95) { buf[n] = s[n]; n++; }
    buf[n] = 0;
    while (jt_text_width(face, buf) > room) {
        int i = n - 3;
        while (i > 0 && !(buf[i] == ' ' && buf[i + 1] == ' ' && buf[i + 2] == ' ')) i--;
        if (i <= 0) break;
        buf[n = i] = 0;
    }
    return buf;
}

/* Mono face: DejaVu Sans Mono, ASCII 0x20..0x7E only (anything else draws
   '?'), one size, every glyph the same 8 px advance. Lives in its own object
   (user/libjt/mono.c, own atlas) so only apps that call it pay for it; this
   is JT_FACE_MONO's role, kept out of the shared face table on purpose, since
   every ring-3 image has to fit the 128KB window (28KB until 2026-10-01). */
#define JT_MONO_ADV 8
int jt_mono_height(void);
/* Draws s at pen x, line top y; each glyph advances JT_MONO_ADV. Returns the x after the last glyph. */
int jt_mono_draw(struct jt_window_info *w, int x, int y, unsigned rgb, const char *s);

#endif
