/* gl.h - the IRIS GL calls of softgl.
 *
 * IRIS GL is the graphics library of Silicon Graphics that came before
 * OpenGL. softgl gives its calls as a layer on the OpenGL calls of
 * softgl. A program includes <gl/gl.h> (and <gl/device.h> for the
 * event queue) and adds include/irisgl to the include path.
 *
 * softgl wrote this header from the description of the IRIS GL calls.
 * The names and the values of the constants are those of IRIS GL, so
 * that programs compile without changes. docs/irisgl.md tells which
 * calls softgl gives and how they operate.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#ifndef IRISGL_GL_H
#define IRISGL_GL_H

#ifdef __cplusplus
extern "C" {
#endif

/* The types of IRIS GL. */
typedef unsigned char Byte;
typedef long Boolean;
typedef char *String;
typedef short Angle;          /* tenths of degrees */
typedef short Screencoord;    /* pixels */
typedef short Scoord;
typedef long Icoord;
typedef float Coord;
typedef float Matrix[4][4];
typedef unsigned short Colorindex;
typedef unsigned char RGBvalue;
typedef unsigned short Device;
typedef long Object;
typedef long Tag;
typedef long Offset;

#ifndef FALSE
#define FALSE 0
#endif
#ifndef TRUE
#define TRUE 1
#endif

#define ATTRIBSTACKDEPTH 10
#define VPSTACKDEPTH 8
#define MATRIXSTACKDEPTH 32

/* The first colors of the default color map. */
#define BLACK 0
#define RED 1
#define GREEN 2
#define YELLOW 3
#define BLUE 4
#define MAGENTA 5
#define CYAN 6
#define WHITE 7

/* readsource */
#define SRC_AUTO 0
#define SRC_FRONT 1
#define SRC_BACK 2
#define SRC_ZBUFFER 3

/* blendfunction */
#define BF_ZERO 0
#define BF_ONE 1
#define BF_DC 2
#define BF_SC 2
#define BF_MDC 3
#define BF_MSC 3
#define BF_SA 4
#define BF_MSA 5
#define BF_DA 6
#define BF_MDA 7
#define BF_MIN_SA_MDA 8

/* afunction */
#define AF_NEVER 0
#define AF_LESS 1
#define AF_EQUAL 2
#define AF_LEQUAL 3
#define AF_GREATER 4
#define AF_NOTEQUAL 5
#define AF_GEQUAL 6
#define AF_ALWAYS 7

/* zfunction */
#define ZF_NEVER 0
#define ZF_LESS 1
#define ZF_EQUAL 2
#define ZF_LEQUAL 3
#define ZF_GREATER 4
#define ZF_NOTEQUAL 5
#define ZF_GEQUAL 6
#define ZF_ALWAYS 7

/* pntsmooth and linesmooth */
#define SMP_OFF 0x0
#define SMP_ON 0x1
#define SMP_SMOOTHER 0x2
#define SML_OFF 0x0
#define SML_ON 0x1
#define SML_SMOOTHER 0x2
#define SML_END_CORRECT 0x4

/* shademodel */
#define FLAT 0
#define GOURAUD 1

/* logicop */
#define LO_ZERO 0x0
#define LO_AND 0x1
#define LO_ANDR 0x2
#define LO_SRC 0x3
#define LO_ANDI 0x4
#define LO_DST 0x5
#define LO_XOR 0x6
#define LO_OR 0x7
#define LO_NOR 0x8
#define LO_XNOR 0x9
#define LO_NDST 0xa
#define LO_ORR 0xb
#define LO_NSRC 0xc
#define LO_ORI 0xd
#define LO_NAND 0xe
#define LO_ONE 0xf

/* polymode */
#define PYM_FILL 1
#define PYM_POINT 2
#define PYM_LINE 3
#define PYM_HOLLOW 4
#define PYM_LINE_FAST 5

/* nmode */
#define NAUTO 0
#define NNORMALIZE 1

/* defpattern */
#define PATTERN_16 16
#define PATTERN_32 32

/* getgdesc */
#define GD_XPMAX 0
#define GD_YPMAX 1
#define GD_XMMAX 2
#define GD_YMMAX 3
#define GD_ZMIN 4
#define GD_ZMAX 5
#define GD_BITS_NORM_SNG_RED 6
#define GD_BITS_NORM_SNG_GREEN 7
#define GD_BITS_NORM_SNG_BLUE 8
#define GD_BITS_NORM_DBL_RED 9
#define GD_BITS_NORM_DBL_GREEN 10
#define GD_BITS_NORM_DBL_BLUE 11
#define GD_BITS_NORM_SNG_CMODE 12
#define GD_BITS_NORM_DBL_CMODE 13
#define GD_BITS_NORM_SNG_MMAP 14
#define GD_BITS_NORM_DBL_MMAP 15
#define GD_BITS_NORM_ZBUFFER 16
#define GD_BITS_OVER_SNG_CMODE 17
#define GD_BITS_UNDR_SNG_CMODE 18
#define GD_BITS_PUP_SNG_CMODE 19
#define GD_BITS_NORM_SNG_ALPHA 21
#define GD_BITS_NORM_DBL_ALPHA 22
#define GD_BITS_CURSOR 23
#define GD_BLEND 25
#define GD_DITHER 28
#define GD_LINESMOOTH_RGB 31
#define GD_LOGICOP 33
#define GD_NSCRNS 35
#define GD_NVERTEX_POLY 39
#define GD_PNTSMOOTH_RGB 42
#define GD_READSOURCE 44
#define GD_READSOURCE_ZBUFFER 48
#define GD_STEREO 50
#define GD_WSYS 55
#define GD_ZDRAW_GEOM 57
#define GD_ZDRAW_PIXELS 58
#define GD_SCRNTYPE 61
#define GD_AFUNCTION 68
#define GD_BITS_ACBUF 70
#define GD_BITS_STENCIL 72
#define GD_CLIPPLANES 73
#define GD_LIGHTING_TWOSIDE 76
#define GD_POLYMODE 77
#define GD_TEXTURE 80
#define GD_TEXTURE_PERSP 82
#define GD_TIMERHZ 66
#define GD_FOGVERTEX 74
#define GD_FOGPIXEL 81
#define GD_POLYSMOOTH 78
#define GD_NOLIMIT (-2)
#define GD_WSYS_NONE 0
#define GD_WSYS_4S 1
#define GD_SCRNTYPE_WM 0
#define GD_SCRNTYPE_NOWM 1

/* The display modes of getdisplaymode. */
#define DMRGB 0
#define DMSINGLE 1
#define DMDOUBLE 2
#define DMRGBDOUBLE 5

/* mmode */
#define MSINGLE 0
#define MPROJECTION 1
#define MVIEWING 2
#define MTEXTURE 3

/* lmdef and lmbind */
#define MAXLIGHTS 8
#define LMNULL 0.0
#define DEFMATERIAL 0
#define EMISSION 1
#define AMBIENT 2
#define DIFFUSE 3
#define SPECULAR 4
#define SHININESS 5
#define COLORINDEXES 6
#define ALPHA 7
#define DEFLIGHT 100
#define LCOLOR 101
#define POSITION 102
#define SPOTDIRECTION 103
#define SPOTLIGHT 104
#define DEFLMODEL 200
#define LOCALVIEWER 201
#define ATTENUATION 202
#define ATTENUATION2 203
#define TWOSIDE 204
#define MATERIAL 1000
#define BACKMATERIAL 1001
#define LIGHT0 1100
#define LIGHT1 1101
#define LIGHT2 1102
#define LIGHT3 1103
#define LIGHT4 1104
#define LIGHT5 1105
#define LIGHT6 1106
#define LIGHT7 1107
#define LMODEL 1200

/* lmcolor */
#define LMC_COLOR 0
#define LMC_EMISSION 1
#define LMC_AMBIENT 2
#define LMC_DIFFUSE 3
#define LMC_SPECULAR 4
#define LMC_AD 5
#define LMC_NULL 6

/* texdef2d, texbind, tevdef and tevbind */
#define TX_MINFILTER 0x100
#define TX_MAGFILTER 0x200
#define TX_WRAP 0x300
#define TX_WRAP_S 0x310
#define TX_WRAP_T 0x320
#define TX_NULL 0x000
#define TX_POINT 0x110
#define TX_BILINEAR 0x220
#define TX_MIPMAP 0x120
#define TX_MIPMAP_POINT 0x121
#define TX_MIPMAP_LINEAR 0x122
#define TX_MIPMAP_BILINEAR 0x123
#define TX_MIPMAP_TRILINEAR 0x124
#define TX_REPEAT 0x301
#define TX_CLAMP 0x302
#define TX_TEXTURE_0 0
#define TV_MODULATE 0x101
#define TV_BLEND 0x102
#define TV_DECAL 0x103
#define TV_COLOR 0x200
#define TV_NULL 0x000
#define TV_ENV0 0

/* drawmode */
#define NORMALDRAW 0x010
#define PUPDRAW 0x020
#define OVERDRAW 0x040
#define UNDERDRAW 0x080
#define CURSORDRAW 0x100

/* Pop-up menus */
#define PUP_NONE 0
#define PUP_GREY 0x1
#define PUP_BOX 0x2
#define PUP_CHECK 0x4

/* curstype */
#define C16X1 0
#define C16X2 1
#define C32X1 2
#define C32X2 3
#define CCROSS 4

/* Object editing */
#define STARTTAG (-2)
#define ENDTAG (-3)

/* stencil */
#define ST_KEEP 0
#define ST_ZERO 1
#define ST_REPLACE 2
#define ST_INCR 3
#define ST_DECR 4
#define ST_INVERT 5
#define SF_NEVER 0
#define SF_LESS 1
#define SF_EQUAL 2
#define SF_LEQUAL 3
#define SF_GREATER 4
#define SF_NOTEQUAL 5
#define SF_GEQUAL 6
#define SF_ALWAYS 7

/* polysmooth */
#define PYSM_OFF 0
#define PYSM_ON 1
#define PYSM_SHRINK 2

/* fogvertex */
#define FG_OFF 0
#define FG_ON 1
#define FG_DEFINE 2
#define FG_VTX_EXP 2
#define FG_VTX_LIN 3
#define FG_PIX_EXP 4
#define FG_PIX_LIN 5
#define FG_VTX_EXP2 6
#define FG_PIX_EXP2 7

/* acbuf */
#define AC_CLEAR 0
#define AC_ACCUMULATE 1
#define AC_CLEAR_ACCUMULATE 2
#define AC_RETURN 3
#define AC_MULT 4
#define AC_ADD 5

/* clipplane */
#define CP_OFF 0
#define CP_ON 1
#define CP_DEFINE 2

/* NURBS */
#define N_PIXEL_TOLERANCE 1
#define N_CULLING 2
#define N_DISPLAY 3
#define N_ERRORCHECKING 4
#define N_SUBDIVISIONS 5
#define N_S_STEPS 6
#define N_T_STEPS 7
#define N_TILES 8
#define N_FILL 1.0
#define N_OUTLINE_POLY 2.0
#define N_OUTLINE_PATCH 5.0
#define N_ISOLINE_S 12.0
#define N_ST 0x8
#define N_STW 0xd
#define N_XYZ 0x4c
#define N_XYZW 0x51
#define N_TEX 0x88
#define N_TEXW 0x8d
#define N_RGBA 0xd0
#define N_RGBAW 0xd5
#define N_P2D 0x8
#define N_P2DR 0xd
#define N_V3D 0x4c
#define N_V3DR 0x51
#define N_T2D 0x88
#define N_T2DR 0x8d
#define N_C4D 0xd0
#define N_C4DR 0xd5

/* The size of the screen of the first IRIS workstations. */
#define XMAXSCREEN 1279
#define YMAXSCREEN 1023

/* Windows and the frame buffer configuration. */
long winopen(const char *title);
void winclose(long gid);
void winset(long gid);
long winget(void);
void wintitle(const char *title);
void winpop(void);
void winpush(void);
void prefsize(long x, long y);
void prefposition(long x1, long x2, long y1, long y2);
void minsize(long x, long y);
void maxsize(long x, long y);
void keepaspect(long x, long y);
void stepunit(long x, long y);
void winconstraints(void);
void foreground(void);
void noport(void);
void getsize(long *x, long *y);
void getorigin(long *x, long *y);
void reshapeviewport(void);
void ginit(void);
void gexit(void);
void gconfig(void);
void doublebuffer(void);
void singlebuffer(void);
void RGBmode(void);
void cmode(void);
long getdisplaymode(void);
long getgdesc(long inquiry);
void swapbuffers(void);
void gflush(void);
void finish(void);

/* Clears and the depth buffer. */
void clear(void);
void zbuffer(Boolean b);
Boolean getzbuffer(void);
void zclear(void);
void czclear(unsigned long cval, long zval);
void lsetdepth(long near_, long far_);
void zfunction(long func);
void zwritemask(unsigned long mask);

/* Colors. */
void color(Colorindex c);
void colorf(float c);
long getcolor(void);
void mapcolor(Colorindex i, short r, short g, short b);
void getmcolor(Colorindex i, short *r, short *g, short *b);
void RGBcolor(short r, short g, short b);
void gRGBcolor(short *r, short *g, short *b);
void cpack(unsigned long abgr);
void c3s(const short c[3]);
void c3i(const long c[3]);
void c3f(const float c[3]);
void c4s(const short c[4]);
void c4i(const long c[4]);
void c4f(const float c[4]);
void writemask(Colorindex mask);
void RGBwritemask(short r, short g, short b);
void wmpack(unsigned long abgr);

/* Rendering modes. */
void shademodel(long model);
long getsm(void);
void backface(Boolean b);
void frontface(Boolean b);
void blendfunction(long sfactor, long dfactor);
void afunction(long ref, long func);
void logicop(long op);
void linewidth(short w);
void linewidthf(float w);
long getlwidth(void);
void pntsize(short n);
void pntsizef(float n);
void deflinestyle(short n, unsigned short ls);
void setlinestyle(short n);
void lsrepeat(long factor);
void defpattern(short n, short size, const unsigned short *mask);
void setpattern(short n);
void pntsmooth(unsigned long mode);
void linesmooth(unsigned long mode);
void polymode(long mode);
void nmode(long mode);
void subpixel(Boolean b);
void dither(long mode);

/* Primitives from vertices. */
void bgnpoint(void);
void endpoint(void);
void bgnline(void);
void endline(void);
void bgnclosedline(void);
void endclosedline(void);
void bgnpolygon(void);
void endpolygon(void);
void bgntmesh(void);
void endtmesh(void);
void swaptmesh(void);
void bgnqstrip(void);
void endqstrip(void);

void v2s(const short v[2]);
void v2i(const long v[2]);
void v2f(const float v[2]);
void v2d(const double v[2]);
void v3s(const short v[3]);
void v3i(const long v[3]);
void v3f(const float v[3]);
void v3d(const double v[3]);
void v4s(const short v[4]);
void v4i(const long v[4]);
void v4f(const float v[4]);
void v4d(const double v[4]);
void n3f(const float n[3]);
void t2s(const short t[2]);
void t2i(const long t[2]);
void t2f(const float t[2]);
void t2d(const double t[2]);
void t3s(const short t[3]);
void t3i(const long t[3]);
void t3f(const float t[3]);
void t3d(const double t[3]);
void t4s(const short t[4]);
void t4i(const long t[4]);
void t4f(const float t[4]);
void t4d(const double t[4]);

/* The old drawing calls: the current graphics position, points, lines,
 * rectangles, circles, arcs and polygons. */
void move(Coord x, Coord y, Coord z);
void movei(Icoord x, Icoord y, Icoord z);
void moves(Scoord x, Scoord y, Scoord z);
void move2(Coord x, Coord y);
void move2i(Icoord x, Icoord y);
void move2s(Scoord x, Scoord y);
void rmv(Coord dx, Coord dy, Coord dz);
void rmvi(Icoord dx, Icoord dy, Icoord dz);
void rmvs(Scoord dx, Scoord dy, Scoord dz);
void rmv2(Coord dx, Coord dy);
void rmv2i(Icoord dx, Icoord dy);
void rmv2s(Scoord dx, Scoord dy);
void draw(Coord x, Coord y, Coord z);
void drawi(Icoord x, Icoord y, Icoord z);
void draws(Scoord x, Scoord y, Scoord z);
void draw2(Coord x, Coord y);
void draw2i(Icoord x, Icoord y);
void draw2s(Scoord x, Scoord y);
void rdr(Coord dx, Coord dy, Coord dz);
void rdri(Icoord dx, Icoord dy, Icoord dz);
void rdrs(Scoord dx, Scoord dy, Scoord dz);
void rdr2(Coord dx, Coord dy);
void rdr2i(Icoord dx, Icoord dy);
void rdr2s(Scoord dx, Scoord dy);
void pnt(Coord x, Coord y, Coord z);
void pnti(Icoord x, Icoord y, Icoord z);
void pnts(Scoord x, Scoord y, Scoord z);
void pnt2(Coord x, Coord y);
void pnt2i(Icoord x, Icoord y);
void pnt2s(Scoord x, Scoord y);
void rect(Coord x1, Coord y1, Coord x2, Coord y2);
void recti(Icoord x1, Icoord y1, Icoord x2, Icoord y2);
void rects(Scoord x1, Scoord y1, Scoord x2, Scoord y2);
void rectf(Coord x1, Coord y1, Coord x2, Coord y2);
void rectfi(Icoord x1, Icoord y1, Icoord x2, Icoord y2);
void rectfs(Scoord x1, Scoord y1, Scoord x2, Scoord y2);
void sbox(Coord x1, Coord y1, Coord x2, Coord y2);
void sboxi(Icoord x1, Icoord y1, Icoord x2, Icoord y2);
void sboxs(Scoord x1, Scoord y1, Scoord x2, Scoord y2);
void sboxf(Coord x1, Coord y1, Coord x2, Coord y2);
void sboxfi(Icoord x1, Icoord y1, Icoord x2, Icoord y2);
void sboxfs(Scoord x1, Scoord y1, Scoord x2, Scoord y2);
void circ(Coord x, Coord y, Coord r);
void circi(Icoord x, Icoord y, Icoord r);
void circs(Scoord x, Scoord y, Scoord r);
void circf(Coord x, Coord y, Coord r);
void circfi(Icoord x, Icoord y, Icoord r);
void circfs(Scoord x, Scoord y, Scoord r);
void arc(Coord x, Coord y, Coord r, Angle start, Angle end);
void arci(Icoord x, Icoord y, Icoord r, Angle start, Angle end);
void arcs(Scoord x, Scoord y, Scoord r, Angle start, Angle end);
void arcf(Coord x, Coord y, Coord r, Angle start, Angle end);
void arcfi(Icoord x, Icoord y, Icoord r, Angle start, Angle end);
void arcfs(Scoord x, Scoord y, Scoord r, Angle start, Angle end);
void poly(long n, const Coord p[][3]);
void polyi(long n, const Icoord p[][3]);
void polys(long n, const Scoord p[][3]);
void poly2(long n, const Coord p[][2]);
void poly2i(long n, const Icoord p[][2]);
void poly2s(long n, const Scoord p[][2]);
void polf(long n, const Coord p[][3]);
void polfi(long n, const Icoord p[][3]);
void polfs(long n, const Scoord p[][3]);
void polf2(long n, const Coord p[][2]);
void polf2i(long n, const Icoord p[][2]);
void polf2s(long n, const Scoord p[][2]);
void pmv(Coord x, Coord y, Coord z);
void pmvi(Icoord x, Icoord y, Icoord z);
void pmvs(Scoord x, Scoord y, Scoord z);
void pmv2(Coord x, Coord y);
void pmv2i(Icoord x, Icoord y);
void pmv2s(Scoord x, Scoord y);
void pdr(Coord x, Coord y, Coord z);
void pdri(Icoord x, Icoord y, Icoord z);
void pdrs(Scoord x, Scoord y, Scoord z);
void pdr2(Coord x, Coord y);
void pdr2i(Icoord x, Icoord y);
void pdr2s(Scoord x, Scoord y);
void pclos(void);

/* Text in the built-in font. */
void cmov(Coord x, Coord y, Coord z);
void cmovi(Icoord x, Icoord y, Icoord z);
void cmovs(Scoord x, Scoord y, Scoord z);
void cmov2(Coord x, Coord y);
void cmov2i(Icoord x, Icoord y);
void cmov2s(Scoord x, Scoord y);
void charstr(const char *str);
long strwidth(const char *str);
long getheight(void);
long getdescender(void);
void getcpos(Screencoord *x, Screencoord *y);

/* Matrices and the viewport. */
void mmode(short mode);
long getmmode(void);
void ortho(Coord left, Coord right, Coord bottom, Coord top, Coord near_, Coord far_);
void ortho2(Coord left, Coord right, Coord bottom, Coord top);
void window(Coord left, Coord right, Coord bottom, Coord top, Coord near_, Coord far_);
void perspective(Angle fovy, float aspect, Coord near_, Coord far_);
void polarview(Coord dist, Angle azim, Angle inc, Angle twist);
void lookat(Coord vx, Coord vy, Coord vz, Coord px, Coord py, Coord pz, Angle twist);
void rot(float a, char axis);
void rotate(Angle a, char axis);
void translate(Coord x, Coord y, Coord z);
void scale(float x, float y, float z);
void pushmatrix(void);
void popmatrix(void);
void loadmatrix(const Matrix m);
void multmatrix(const Matrix m);
void getmatrix(Matrix m);
void viewport(Screencoord left, Screencoord right, Screencoord bottom, Screencoord top);
void getviewport(Screencoord *left, Screencoord *right, Screencoord *bottom, Screencoord *top);
void pushviewport(void);
void popviewport(void);
void scrmask(Screencoord left, Screencoord right, Screencoord bottom, Screencoord top);
void getscrmask(Screencoord *left, Screencoord *right, Screencoord *bottom, Screencoord *top);

/* Lighting. */
void lmdef(short deftype, short index, short np, const float props[]);
void lmbind(short target, short index);
void lmcolor(long mode);

/* Objects (display lists). */
void makeobj(Object obj);
void closeobj(void);
void callobj(Object obj);
void delobj(Object obj);
Object genobj(void);
Boolean isobj(Object obj);
Object getopenobj(void);

/* Textures. */
void texdef2d(long index, long nc, long width, long height, const unsigned long *image, long np,
              const float props[]);
void texbind(long target, long index);
void tevdef(long index, long np, const float props[]);
void tevbind(long target, long index);

/* Pixels. */
long lrectread(Screencoord x1, Screencoord y1, Screencoord x2, Screencoord y2, unsigned long *parray);
void lrectwrite(Screencoord x1, Screencoord y1, Screencoord x2, Screencoord y2, const unsigned long *parray);
void rectcopy(Screencoord x1, Screencoord y1, Screencoord x2, Screencoord y2, Screencoord newx,
              Screencoord newy);
void readsource(long src);
void rectzoom(float xfactor, float yfactor);

/* The event queue. The device numbers are in <gl/device.h>. */
void qdevice(Device dev);
void unqdevice(Device dev);
long qread(short *val);
long qtest(void);
void qreset(void);
void qenter(Device dev, short val);
Boolean isqueued(Device dev);
long getvaluator(Device dev);
Boolean getbutton(Device dev);

/* Fog, depthcue, stencil, accumulation and clip planes. */
void fogvertex(long mode, const float *params);
void depthcue(Boolean mode);
long getdcm(void);
void lRGBrange(short rmin, short gmin, short bmin, short rmax, short gmax, short bmax, long znear, long zfar);
void lshaderange(Colorindex lowindex, Colorindex highindex, long znear, long zfar);
void stencil(long enable, unsigned long ref, long func, unsigned long mask, long fail, long pass, long zpass);
void sclear(unsigned long sval);
void swritemask(unsigned long mask);
void stensize(long planes);
void acsize(long planes);
void acbuf(long op, float value);
void clipplane(long index, long mode, const float *params);
void polysmooth(long mode);

/* Calls of hardware that softgl does not have: no effect. */
void scrsubdivide(long mode, const float *params);
void concave(Boolean b);
void glcompat(long mode, long value);
void stereobuffer(void);
void monobuffer(void);
void multisample(Boolean b);
void blankscreen(Boolean b);
void blanktime(long count);
void setmonitor(short type);
long getmonitor(void);
void ringbell(void);
void setbell(char mode);
void mswapbuffers(long fbuf);
void gversion(char v[12]);
long getplanes(void);

/* Picking and selection. */
void pick(short buffer[], long numnam);
long endpick(short buffer[]);
void picksize(short deltax, short deltay);
void gselect(short buffer[], long numnam);
long endselect(short buffer[]);
void initnames(void);
void loadname(short name);
void pushname(short name);
void popname(void);

/* Object editing. */
Tag gentag(void);
void maketag(Tag t);
Boolean istag(Tag t);
void deltag(Tag t);
void editobj(Object obj);
void objinsert(Tag t);
void objreplace(Tag t);
void objdelete(Tag t1, Tag t2);
void chunksize(long chunk);
void compactify(Object obj);

/* Curves and patches. */
void defbasis(long id, const Matrix mat);
void curvebasis(short id);
void curveprecision(short nsegments);
void crv(const Coord geom[4][3]);
void crvn(long n, const Coord geom[][3]);
void rcrv(const Coord geom[4][4]);
void rcrvn(long n, const Coord geom[][4]);
void patchbasis(long uid, long vid);
void patchprecision(long usegments, long vsegments);
void patchcurves(long ucurves, long vcurves);
void patch(const Matrix geomx, const Matrix geomy, const Matrix geomz);
void rpatch(const Matrix geomx, const Matrix geomy, const Matrix geomz, const Matrix geomw);

/* NURBS. A program that uses them links with the C++ compiler. */
void bgnsurface(void);
void endsurface(void);
void bgncurve(void);
void endcurve(void);
void bgntrim(void);
void endtrim(void);
void nurbssurface(long scount, const double sknot[], long tcount, const double tknot[], long s_offset,
                  long t_offset, const double *ctlarray, long sorder, long torder, long type);
void nurbscurve(long knot_count, const double *knot_list, long offset, const double *ctlarray, long order,
                long type);
void pwlcurve(long n, const double *data_array, long byte_size, long type);
void setnurbsproperty(long property, float value);
void getnurbsproperty(long property, float *value);

/* Planes: overlay, underlay, pop-up and cursor. */
void drawmode(long mode);
long getdrawmode(void);
void overlay(long planes);
void underlay(long planes);
void pupcolor(unsigned long c);
void mapcolors(Colorindex first, Colorindex last, const short *r, const short *g, const short *b);
void getmcolors(Colorindex first, Colorindex last, short *r, short *g, short *b);

/* Cursors. */
void curstype(long type);
void defcursor(short n, const unsigned short *curs);
void curorigin(short n, short xorigin, short yorigin);
void setcursor(short index, Colorindex color, Colorindex wtm);
void RGBcursor(short index, short red, short green, short blue, short redm, short greenm, short bluem);
void curson(void);
void cursoff(void);
void getcursor(short *index, Colorindex *color, Colorindex *wtm, Boolean *b);

/* Pop-up menus. */
long newpup(void);
void addtopup(long pup, const char *str, ...);
long defpup(const char *str, ...);
long dopup(long pup);
void setpup(long pup, long entry, unsigned long mode);
void freepup(long pup);

/* More pixel calls: one Colorindex for each pixel. */
long rectread(Screencoord x1, Screencoord y1, Screencoord x2, Screencoord y2, Colorindex *parray);
void rectwrite(Screencoord x1, Screencoord y1, Screencoord x2, Screencoord y2, const Colorindex *parray);

/* More event queue calls. */
void setvaluator(Device dev, short init, short vmin, short vmax);
void noise(Device dev, short delta);
void tie(Device b, Device v1, Device v2);

#ifdef __cplusplus
}
#endif

#endif /* IRISGL_GL_H */
