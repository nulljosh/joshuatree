/* glsl.h (27, WebGL in Blackcomb): a page's shaders, GLSL ES 1.00 and the 3.00 that WebGL 2 pages use, turned into a short
   list of operations that run on GLSL_N pixels or corners at a time. No graphics chip and no machine code made at run time
   (an app's pages are never both writable and executable): an operation is one loop over N floats, which the compiler makes
   NEON, so the cost of picking the operation is shared by all N. See user/glsl.c. */
#ifndef GLSL_H
#define GLSL_H
#define GLSL_N 32                  /* lanes: eight 2 x 2 pixel blocks, or 32 corners */
typedef union { float f[GLSL_N]; int i[GLSL_N]; unsigned u[GLSL_N]; } glane __attribute__((aligned(16)));
enum { GT_VOID, GT_FLOAT, GT_INT, GT_UINT, GT_BOOL, GT_S2D, GT_SCUBE, GT_S3D, GT_S2DSH, GT_S2DA, GT_STRUCT };
struct gty { unsigned char base, rows, cols; short st; int arr; };   /* arr 0: not an array */
struct glsl_op { unsigned short op; unsigned short d, a, b, c; };
struct glsl_tex { int slot, kind, mode; unsigned short in[6], out[4]; };   /* mode: 0 implicit lod, 1 bias, 2 lod, 3 texel fetch */
struct glsl_io { char name[96]; struct gty t; int n, loc, used; unsigned short *r; };   /* an input, output or uniform and its registers */
struct glsl_prog {
    struct glsl_op *pro, *op; int npro, nop;            /* pro runs once a draw: all that depends only on uniforms and constants */
    struct glsl_tex *tex; int ntex;
    struct glsl_io *uni, *in, *out; int nuni, nin, nout;
    unsigned *kbits; int nk;                            /* constants, registers 0 to nk - 1 */
    int nreg, kills;                                    /* registers in all; whether it can discard */
    int pos[4], psize, color[4][4], fragz, kill;        /* registers, -1 for none */
    int fragcoord[4], front, pcoord[2], vid, iid;
};
/* One texture read for N lanes: s, t, r (or the face direction), lod when the caller gave one. out[4] are lanes. */
typedef void (*glsl_sample)(void *u, const struct glsl_tex *t, const glane *s, const glane *tt, const glane *r, const glane *lod, glane *out[4]);
struct glsl_prog *glsl_compile(const char *src, unsigned n, int fragment, char *err, unsigned errn);   /* 0 and a message like a browser's */
void glsl_free(struct glsl_prog *p);
void glsl_run(const struct glsl_prog *p, const struct glsl_op *op, int n, glane *r, glsl_sample fn, void *u);
int glsl_comps(const struct gty *t);                    /* floats in a type that is not a struct */
#endif
