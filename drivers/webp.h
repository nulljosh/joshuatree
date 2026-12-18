/* 26.26.0: WebP pictures for Blackcomb: lossy (VP8 key frames, RFC 6386), lossless (VP8L) and lossy with an alpha plane.
   Integer only, no static state. *px is 4 bytes a pixel, red green blue alpha, from kmalloc: the caller kfree()s it. */
#ifndef WEBP_H
#define WEBP_H
#define WEBP_MOST (4096u * 4096u)   /* pixels: more is refused */
int webp_size(const unsigned char *d, unsigned n, unsigned *w, unsigned *h);   /* 1 when d is a WebP file this can read */
int webp_decode(const unsigned char *d, unsigned n, unsigned char **px, unsigned *w, unsigned *h);   /* 0, or a number below 0 */
#endif
