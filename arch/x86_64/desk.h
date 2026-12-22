/* arch/x86_64/desk.h: what main.c and desk.c share. Both include it, so each name is checked against its definition. */
#ifndef X64_DESK_H
#define X64_DESK_H
extern volatile unsigned int *fb;          /* main.c: the Bochs linear framebuffer, 0x00RRGGBB, or GOP's */
extern unsigned int fb_w, fb_h, fb_pitch;  /* fb_pitch: pixels from one row to the next, more than fb_w when rows are padded */
#define BOOT_LOG_SIZE 8192
extern char boot_log[BOOT_LOG_SIZE];       /* main.c: every serial byte since boot, for the Console */
extern unsigned int boot_log_len;
void ser_puts(const char *s);
void ser_dec(unsigned long long v);
unsigned long heap_mark(void);             /* main.c: the Pi's bump-heap pair, which arch/arm64/text.c calls around each glyph */
void heap_release(unsigned long mark);
void desk_paint(int px, int py, int pointer);   /* desk.c: the whole desktop, once; the arrow at (px, py) when there is a mouse */
void desk_pointer(int x, int y);                /* desk.c: the mouse moved to (x, y) */
void desk_scancode(unsigned char sc);           /* desk.c: one PS/2 set 1 scancode from the keyboard */
#endif
