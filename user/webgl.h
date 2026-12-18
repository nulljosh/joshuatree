/* webgl.h (27, WebGL in Blackcomb): a page's 3D pictures, drawn by this computer's own processor. See user/webgl.c. */
#ifndef WEBGL_H
#define WEBGL_H
#include "../third_party/quickjs/quickjs.h"
void webgl_init(JSContext *ctx, JSValueConst global);      /* puts __gl, the calls user/jsdom_prelude.js builds WebGL from, on the page's global */
int webgl_picture(int canvas, int *w, int *h, unsigned char **rgba);   /* a canvas's picture, top row first, malloc'd; 0 when it has none */
int webgl_drew(int canvas);                                /* 1 when it has been drawn on since this was last asked */
void webgl_show(int canvas, unsigned *px, int w, int h, int pitch);   /* its picture stretched to w x h, 0xAARRGGBB */
void webgl_done(void);                                     /* frees every buffer, picture and program */
#endif
