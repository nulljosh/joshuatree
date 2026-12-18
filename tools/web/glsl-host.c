#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "glsl.h"
/* glsl-host.c (26.23.0): the shader compiler's number tests, run by tools/checks/webgl-host-check.py. "frag|vert FILE" compiles
   and prints one shader. */
static int bad;
static void num(const char *expr, float want) {
    char s[4096], e[256]; snprintf(s, sizeof s, "precision highp float; uniform float one; uniform vec3 v; uniform mat3 m;\n%s", expr);
    struct glsl_prog *p = glsl_compile(s, strlen(s), 1, e, sizeof e); if (!p) { printf("FAIL %s\n   %s\n", expr, e); bad++; return; }
    glane *r = aligned_alloc(128, (sizeof(glane) * (p->nreg + 1) + 127) & ~(size_t)127); memset(r, 0, sizeof(glane) * p->nreg);
    for (int i = 0; i < p->nk; i++) for (int l = 0; l < GLSL_N; l++) r[i].u[l] = p->kbits[i];
    for (int i = 0; i < p->nuni; i++) for (int k = 0; k < p->uni[i].n; k++) if (p->uni[i].r[k] != 65535) for (int l = 0; l < GLSL_N; l++) r[p->uni[i].r[k]].f[l] = !strcmp(p->uni[i].name, "one") ? 1 : !strcmp(p->uni[i].name, "v") ? k + 1 : (float[]){2,0,1, 0,3,0, 1,0,4}[k];
    for (int k = 0; k < 4; k++) if (p->fragcoord[k] >= 0) for (int l = 0; l < GLSL_N; l++) r[p->fragcoord[k]].f[l] = k ? 0 : l;
    glsl_run(p, p->pro, p->npro, r, 0, 0); glsl_run(p, p->op, p->nop, r, 0, 0);
    float g = r[p->color[0][0]].f[5]; if (!(fabsf(g - want) <= 1e-4f * (1 + fabsf(want)))) { printf("FAIL %s\n   got %g, want %g\n", expr, g, want); bad++; }
    free(r); glsl_free(p);
}
int main(int c, char **v) {
    if (c > 2) { static char s[1 << 20]; FILE *f = fopen(v[2], "r"); size_t n = fread(s, 1, sizeof s - 1, f); char e[256]; struct glsl_prog *p = glsl_compile(s, n, v[1][0] == 'f', e, sizeof e); if (!p) { printf("%s: %s\n", v[2], e); return 1; } printf("%s: ops %d, once %d, regs %d, consts %d, tex %d, uni %d in %d out %d\n", v[2], p->nop, p->npro, p->nreg, p->nk, p->ntex, p->nuni, p->nin, p->nout); glsl_free(p); return 0; }
#define M(b) "void main(){ float x=gl_FragCoord.x; " b " }"
#define O(e) M("gl_FragColor=vec4(" e ");")
    num(O("x"), 5); num(O("sin(x)"), sinf(5)); num(O("cos(x*100.)"), cosf(500)); num(O("exp(x)"), expf(5)); num(O("log(x)"), logf(5)); num(O("pow(x,2.5)"), powf(5, 2.5)); num(O("sqrt(x)"), sqrtf(5)); num(O("atan(x)"), atanf(5)); num(O("atan(-x,-1.)"), atan2f(-5, -1)); num(O("asin(x/6.)"), asinf(5 / 6.f)); num(O("acos(x/6.)"), acosf(5 / 6.f)); num(O("acos(-x/20.)"), acosf(-.25)); num(O("tan(x)"), tanf(5)); num(O("exp2(-x)"), 1 / 32.f); num(O("mod(-x,3.)"), 1); num(O("fract(-x*.3)"), .5); num(O("inversesqrt(x)"), 1 / sqrtf(5)); num(O("sign(-x)"), -1);
    num(O("smoothstep(0.,10.,x)"), .5); num(O("mix(1.,x,.5)"), 3); num(O("clamp(x,0.,2.)"), 2); num(O("step(3.,x)"), 1); num(O("length(v)"), sqrtf(14)); num(O("dot(v,v.zyx)"), 10); num(O("cross(v,v.yzx).x"), -1 + 0.f + (2 * 1 - 3 * 3 + 1)); 
    num(O("(m*v).x"), 5); num(O("(v*m).x"), 5); num(O("(m*m)[2].y"), 0); num(O("m[1][1]"), 3); num(O("mat3(m)[0].x"), 2); num(O("(m*vec3(x)).z"), 25); num(O("normalize(v).y"), 2 / sqrtf(14)); num(O("reflect(vec3(x,1,0),vec3(0,1,0)).y"), -1);
    num(M("float s=0.; for(int i=0;i<4;i++){ s+=float(i)*x; } gl_FragColor=vec4(s);"), 30); num(M("float s=0.; for(int i=0;i<100;i++){ if(float(i)>=x) break; s+=1.; } gl_FragColor=vec4(s);"), 5); num(M("float s=0.; for(int i=0;i<10;i++){ if(i==2) continue; if(float(i)>x) break; s+=float(i); } gl_FragColor=vec4(s);"), 13);
    num(M("float s=x; while(s<100.) s*=2.; gl_FragColor=vec4(s);"), 160); num(M("int n=0; float s=x; do { n++; s-=1.; } while(s>0.); gl_FragColor=vec4(float(n));"), 5);
    num("float f(float a){ if(a>3.) return 7.; a+=1.; return a; }" O("f(x)+f(2.)"), 10); num("void g(inout vec3 a,out float b){ a.y+=1.; b=a.y; }" M("vec3 q=v; float b; g(q,b); gl_FragColor=vec4(b*10.+q.y);"), 33); num("float fac(float n){ float r=1.; for(int i=0;i<20;i++){ if(n<=1.) return r; r*=n; n-=1.; } return -1.; }" O("fac(x)"), 120);
    num("struct L{ vec3 d; float k; }; struct P{ L l[2]; };" M("P p; p.l[1].k=x; p.l[0].d=v; L z=p.l[1]; z.k+=p.l[0].d.z; gl_FragColor=vec4(z.k);"), 8);
    num(M("float a[4]; for(int i=0;i<4;i++) a[i]=float(i*i); int k=int(x)-2; gl_FragColor=vec4(a[k]);"), 9); num(M("float a[4]; for(int i=0;i<4;i++) a[i]=0.; int k=int(x)-2; a[k]=4.; a[0]=1.; gl_FragColor=vec4(a[3]+a[0]);"), 5); num(M("vec3 q=v; q[int(x)-4]=9.; gl_FragColor=vec4(q.y);"), 9);
    num("#define A(x,y) ((x)*(y))\n#define B A(2.,3.)\n#if defined(GL_ES) && !defined(ZZ) && (3 > 2)\n#define K B\n#else\n#error no\n#endif\n" O("K"), 6); num("#define U 3\n#if U == 1\nfoo bar\n#elif U == 3\nconst float q = 4.;\n#else\nzzz\n#endif\n" O("q"), 4);
    num(O("x>3. ? 1. : 2."), 1); num(O("any(greaterThan(v,vec3(2.5))) ? 1. : 0."), 1); num(O("all(lessThan(v,vec3(2.5))) ? 1. : 0."), 0); num(M("int a=7; a/=2; a=a*3-1; gl_FragColor=vec4(float(a));"), 8); num(M("int i=int(x); i=i%3; gl_FragColor=vec4(i==2);") , 1);
    num(M("float s=1.; if(x>4.){ if(x<4.5) s=2.; else s=3.; } else s=4.; gl_FragColor=vec4(s);"), 3); num(M("float s=1.; { float s=2.; s+=1.; } gl_FragColor=vec4(s);"), 1); num(O("dFdx(gl_FragCoord.x)"), 1); num(M("if(x>7.) discard; gl_FragColor=vec4(x);"), 5);
    num("#extension GL_OES_standard_derivatives : enable\nconst vec3 c=vec3(1.,2.,3.); const mat3 I=mat3(2.); float w=c.y;" O("w+I[1][1]+c[2]"), 7); num(M("vec4 c=vec4(v,x); c.rgb*=2.; c.xy=c.yx; gl_FragColor=c;"), 4);
    num(M("float s=0.; for(int i=0;i<3;i++) for(int j=0;j<50;j++){ if(float(j)>=x) break; s+=1.; } gl_FragColor=vec4(s);"), 15); num(M("float a=x,b=1.; for(int i=0;i<300;i++){ float t=a; a=b; b=t; if(float(i)>x*2.) break; } gl_FragColor=vec4(a);"), 5);
    num(M("float s=0.; for(int i=0;i<6;i++){ if(i<3) continue; if(x>0.) break; s=9.; } gl_FragColor=vec4(s+1.);"), 1); num("uniform int q;" M("float s=0.; switch(int(x)){ case 1: s=1.; break; case 5: s=2.; case 6: s+=1.; break; default: s=9.; } gl_FragColor=vec4(s);"), 3); num(M("float s=0.; for(int i=0;i<4;i++){ switch(i){ case 1: continue; default: s+=float(i); } s+=x*.0; } gl_FragColor=vec4(s);"), 5);
    num("float g(float a){ for(int i=0;i<9;i++){ for(int j=0;j<9;j++){ if(float(i*j)>a) return float(i*10+j); } } return 0.; }" O("g(x)"), 16);
    /* a broken shader must say so, not crash */
    const char *z[] = { "", "void main(){", "void main(){ gl_FragColor=vec4(1.0,2.0); }", "void main(){ foo(); }", "float f(){ return f(); } void main(){ f(); }", "#if 1\nvoid main(){}", "void main(){ vec3 a=vec2(1.); }", "void main(){ a=1.; }", "}}}}", "#define A A(\nA", "struct {", "void main(){ float a[-1]; }", "void main(){ if(", "uniform", "void main(){ 1.=2.; }" };
    for (unsigned i = 0; i < sizeof z / sizeof *z; i++) { char e[256]; struct glsl_prog *p = glsl_compile(z[i], strlen(z[i]), 1, e, sizeof e); if (p || strncmp(e, "ERROR: 0:", 9)) { printf("FAIL accepted: %s (%s)\n", z[i], e); bad++; glsl_free(p); } }
    printf(bad ? "%d wrong\n" : "all right\n", bad); return bad != 0;
}
