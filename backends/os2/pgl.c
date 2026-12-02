/* pgl.c - the pgl calls of OS/2 (OpenGL in Presentation Manager
 * windows) on softgl, for 32-bit OS/2.
 *
 * softgl draws into a color buffer in memory. pglSwapBuffers (and, for a
 * single-buffered context, glFlush and glFinish) copies the buffer to
 * the window with GpiDrawBits, as a 24-bit bitmap. When the size of the
 * window changes, the buffers get the new size at the next
 * pglMakeCurrent or pglSwapBuffers.
 *
 * Each thread has its own current context and window.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <stdlib.h>
#include <string.h>

#include <os2.h>

#include <GL/gl.h>
#include <GL/pgl.h>

#include "softgl.h"

/* The configurations: RGBA and color index, each single and double
 * buffered. */
#define NCONFIGS 4

/* A rendering context. */
typedef struct pgl_gc {
    sgl_context  *ctx;       /* the softgl context */
    VISUALCONFIG  cfg;       /* its configuration */
    sgl_backend   be;        /* the back end: present and flush */
    HWND          hwnd;      /* the window, or NULLHANDLE */
    uint32_t     *pixels;    /* the color buffer, row 0 at the top */
    int           width;     /* the size of the buffer in pixels */
    int           height;
    BYTE         *bits;      /* the 24-bit rows for GpiDrawBits */
    size_t        bits_size; /* the size of bits in bytes */
    RGB2          palette[256]; /* the colors of a color index context */
} pgl_gc;

static VISUALCONFIG configs[NCONFIGS];
static PVISUALCONFIG config_list[NCONFIGS + 1];
static int configs_made;

static _Thread_local pgl_gc *current;
static _Thread_local HWND current_hwnd;

/* The memory PS of pglGrabFrontBitmap. */
static _Thread_local HDC grab_hdc;
static _Thread_local HPS grab_hps;
static _Thread_local HBITMAP grab_hbm;

/* Fills the table of configurations, once. */
static void make_configs(void) {
    int i;
    if (configs_made) return;
    for (i = 0; i < NCONFIGS; i++) {
        VISUALCONFIG *c = &configs[i];
        memset(c, 0, sizeof *c);
        c->vid = i + 1;
        c->rgba = i < 2;
        c->doubleBuffer = i & 1;
        if (c->rgba) {
            c->redSize = c->greenSize = c->blueSize = c->alphaSize = 8;
            c->redMask = 0x00FF0000ul;
            c->greenMask = 0x0000FF00ul;
            c->blueMask = 0x000000FFul;
            c->accumRedSize = c->accumGreenSize = c->accumBlueSize = c->accumAlphaSize = 16;
            c->bufferSize = 32;
        } else {
            c->bufferSize = 8;
        }
        c->depthSize = 32;
        c->stencilSize = 8;
        c->pNext = i + 1 < NCONFIGS ? &configs[i + 1] : NULL;
        config_list[i] = c;
    }
    config_list[NCONFIGS] = NULL;
    configs_made = 1;
}

/* Gives the default colors of a color index context: the 16 colors of
 * PM, then a ramp of gray. */
static void default_palette(RGB2 *pal) {
    static const BYTE base[16][3] = {
        {255, 255, 255}, {0, 0, 255}, {255, 0, 0}, {255, 0, 255},   {0, 255, 0},   {0, 255, 255},
        {255, 255, 0},   {0, 0, 0},   {128, 128, 128}, {0, 0, 128}, {128, 0, 0},   {128, 0, 128},
        {0, 128, 0},     {0, 128, 128}, {128, 128, 0}, {204, 204, 204}};
    int i;
    for (i = 0; i < 256; i++) {
        BYTE r, g, b;
        if (i < 16) {
            r = base[i][0];
            g = base[i][1];
            b = base[i][2];
        } else {
            r = g = b = (BYTE)((i - 16) * 255 / 239);
        }
        pal[i].bRed = r;
        pal[i].bGreen = g;
        pal[i].bBlue = b;
        pal[i].fcOptions = 0;
    }
}

/* Copies the color buffer of gc to its window with GpiDrawBits. */
static void blit(pgl_gc *gc) {
    BITMAPINFO2 bmi;
    POINTL pt[4];
    HPS hps;
    size_t stride;
    int x, y;
    if (!gc->hwnd || !gc->pixels || gc->width <= 0 || gc->height <= 0) return;
    /* OS/2 bitmaps have the bottom row first, and each row is a multiple
     * of 4 bytes. A pixel is blue, green and red. */
    stride = ((size_t)gc->width * 3 + 3) & ~(size_t)3;
    if (stride * (size_t)gc->height > gc->bits_size) {
        BYTE *b = (BYTE *)realloc(gc->bits, stride * (size_t)gc->height);
        if (!b) return;
        gc->bits = b;
        gc->bits_size = stride * (size_t)gc->height;
    }
    for (y = 0; y < gc->height; y++) {
        const uint32_t *src = gc->pixels + (size_t)(gc->height - 1 - y) * (size_t)gc->width;
        BYTE *dst = gc->bits + (size_t)y * stride;
        if (gc->cfg.rgba) {
            for (x = 0; x < gc->width; x++) {
                uint32_t p = src[x];
                dst[0] = (BYTE)p;
                dst[1] = (BYTE)(p >> 8);
                dst[2] = (BYTE)(p >> 16);
                dst += 3;
            }
        } else {
            for (x = 0; x < gc->width; x++) {
                const RGB2 *c = &gc->palette[src[x] & 0xFF];
                dst[0] = c->bBlue;
                dst[1] = c->bGreen;
                dst[2] = c->bRed;
                dst += 3;
            }
        }
    }
    memset(&bmi, 0, sizeof bmi);
    bmi.cbFix = sizeof(BITMAPINFOHEADER2);
    bmi.cx = (ULONG)gc->width;
    bmi.cy = (ULONG)gc->height;
    bmi.cPlanes = 1;
    bmi.cBitCount = 24;
    /* The target corners are inclusive. The source corners are
     * inclusive and exclusive. */
    pt[0].x = 0;
    pt[0].y = 0;
    pt[1].x = gc->width - 1;
    pt[1].y = gc->height - 1;
    pt[2].x = 0;
    pt[2].y = 0;
    pt[3].x = gc->width;
    pt[3].y = gc->height;
    hps = WinGetPS(gc->hwnd);
    if (!hps) return;
    GpiDrawBits(hps, gc->bits, &bmi, 4, pt, ROP_SRCCOPY, BBO_IGNORE);
    WinReleasePS(hps);
}

/* The back end entry of sgl_present: shows the frame. */
static void be_present(void *user, sgl_context *c, const uint32_t *pixels, int width, int height,
                       long rowpixels) {
    (void)c;
    (void)pixels;
    (void)width;
    (void)height;
    (void)rowpixels;
    blit((pgl_gc *)user);
}

/* The back end entry of glFlush and glFinish: a single-buffered context
 * shows what it drew. */
static void be_flush(void *user, int finish) {
    pgl_gc *gc = (pgl_gc *)user;
    (void)finish;
    if (!gc->cfg.doubleBuffer) blit(gc);
}

/* Gives gc a color buffer of the size of its window. Gives FALSE when
 * there is not enough memory. */
static BOOL fit_window(pgl_gc *gc) {
    RECTL rc;
    int w, h;
    uint32_t *p;
    if (!gc->hwnd || !WinQueryWindowRect(gc->hwnd, &rc)) return FALSE;
    w = (int)(rc.xRight - rc.xLeft);
    h = (int)(rc.yTop - rc.yBottom);
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if (gc->pixels && w == gc->width && h == gc->height) return TRUE;
    p = (uint32_t *)calloc((size_t)w * (size_t)h, sizeof *p);
    if (!p) return FALSE;
    if (!sgl_set_buffer(gc->ctx, w, h, p, w)) {
        free(p);
        return FALSE;
    }
    free(gc->pixels);
    gc->pixels = p;
    gc->width = w;
    gc->height = h;
    return TRUE;
}

/* Gives the capabilities: OpenGL in software, direct. */
LONG APIENTRY pglQueryCapability(HAB hab) {
    (void)hab;
    return PGL_CAP_OPENGL | PGL_CAP_DIRECT | PGL_CAP_SOFTWARE;
}

/* Gives the version of the pgl calls: 1.1. */
void APIENTRY pglQueryVersion(HAB hab, int *major, int *minor) {
    (void)hab;
    if (major) *major = 1;
    if (minor) *minor = 1;
}

/* Gives the first configuration that has all the attributes of
 * attribList, or NULL. Without PGL_RGBA, the configuration is color
 * index, as in GLX. */
PVISUALCONFIG APIENTRY pglChooseConfig(HAB hab, int *attribList) {
    int rgba = 0, dbl = 0, single = 0, need[18] = {0};
    int i;
    (void)hab;
    make_configs();
    for (i = 0; attribList && attribList[i] != PGL_None; i++) {
        int a = attribList[i];
        switch (a) {
            case PGL_USE_GL: break;
            case PGL_RGBA: rgba = 1; break;
            case PGL_DOUBLEBUFFER: dbl = 1; break;
            case PGL_SINGLEBUFFER: single = 1; break;
            case PGL_STEREO: return NULL;
            case PGL_BUFFER_SIZE: case PGL_LEVEL: case PGL_AUX_BUFFERS:
            case PGL_RED_SIZE: case PGL_GREEN_SIZE: case PGL_BLUE_SIZE: case PGL_ALPHA_SIZE:
            case PGL_DEPTH_SIZE: case PGL_STENCIL_SIZE:
            case PGL_ACCUM_RED_SIZE: case PGL_ACCUM_GREEN_SIZE: case PGL_ACCUM_BLUE_SIZE:
            case PGL_ACCUM_ALPHA_SIZE:
                need[a] = attribList[++i];
                break;
            default: return NULL;
        }
    }
    for (i = 0; i < NCONFIGS; i++) {
        const VISUALCONFIG *c = &configs[i];
        if (c->rgba != rgba || (dbl && !c->doubleBuffer) || (single && c->doubleBuffer)) continue;
        if (need[PGL_LEVEL] != c->level || need[PGL_AUX_BUFFERS] > c->auxBuffers) continue;
        if (need[PGL_BUFFER_SIZE] > c->bufferSize || need[PGL_RED_SIZE] > c->redSize ||
            need[PGL_GREEN_SIZE] > c->greenSize || need[PGL_BLUE_SIZE] > c->blueSize ||
            need[PGL_ALPHA_SIZE] > c->alphaSize || need[PGL_DEPTH_SIZE] > c->depthSize ||
            need[PGL_STENCIL_SIZE] > c->stencilSize || need[PGL_ACCUM_RED_SIZE] > c->accumRedSize ||
            need[PGL_ACCUM_GREEN_SIZE] > c->accumGreenSize ||
            need[PGL_ACCUM_BLUE_SIZE] > c->accumBlueSize ||
            need[PGL_ACCUM_ALPHA_SIZE] > c->accumAlphaSize)
            continue;
        /* The single-buffered configuration comes first: without
         * PGL_DOUBLEBUFFER, the result is single buffered, as in GLX. */
        return &configs[i];
    }
    return NULL;
}

/* Gives all the configurations, as a list that ends with NULL. */
PVISUALCONFIG *APIENTRY pglQueryConfigs(HAB hab) {
    (void)hab;
    make_configs();
    return config_list;
}

/* Makes a context for a configuration. shareList, when not NULLHANDLE,
 * gives its display lists and textures to the new context. Gives
 * NULLHANDLE on failure. */
HGC APIENTRY pglCreateContext(HAB hab, PVISUALCONFIG pVisualConfig, HGC shareList, BOOL isDirect) {
    pgl_gc *gc, *share = (pgl_gc *)shareList;
    (void)hab;
    (void)isDirect;
    if (!pVisualConfig) return NULLHANDLE;
    gc = (pgl_gc *)calloc(1, sizeof *gc);
    if (!gc) return NULLHANDLE;
    gc->cfg = *pVisualConfig;
    gc->cfg.pNext = NULL;
    if (gc->cfg.rgba)
        gc->ctx = sgl_create_context(share ? share->ctx : NULL);
    else
        gc->ctx = sgl_create_index_context(share ? share->ctx : NULL, 8);
    if (!gc->ctx) {
        free(gc);
        return NULLHANDLE;
    }
    default_palette(gc->palette);
    gc->be.present = be_present;
    gc->be.flush = be_flush;
    if (!sgl_set_backend(gc->ctx, &gc->be, gc)) {
        sgl_destroy_context(gc->ctx);
        free(gc);
        return NULLHANDLE;
    }
    if (!gc->cfg.doubleBuffer) {
        sgl_context *keep = sgl_get_current();
        sgl_make_current(gc->ctx);
        glDrawBuffer(GL_FRONT);
        glReadBuffer(GL_FRONT);
        sgl_make_current(keep);
    }
    return (HGC)gc;
}

/* Destroys a context. The context stops being current first. */
BOOL APIENTRY pglDestroyContext(HAB hab, HGC hgc) {
    pgl_gc *gc = (pgl_gc *)hgc;
    (void)hab;
    if (!gc) return FALSE;
    if (current == gc) {
        sgl_make_current(NULL);
        current = NULL;
        current_hwnd = NULLHANDLE;
    }
    sgl_destroy_context(gc->ctx);
    free(gc->pixels);
    free(gc->bits);
    free(gc);
    return TRUE;
}

/* Copies the groups of state in mask (the GL_..._BIT values of
 * glPushAttrib) from hgcSrc to hgcDst. */
BOOL APIENTRY pglCopyContext(HAB hab, HGC hgcSrc, HGC hgcDst, GLuint mask) {
    pgl_gc *src = (pgl_gc *)hgcSrc, *dst = (pgl_gc *)hgcDst;
    (void)hab;
    if (!src || !dst) return FALSE;
    return sgl_copy_context(src->ctx, dst->ctx, mask) ? TRUE : FALSE;
}

/* Makes hgc the current context of the thread, for the window hwnd.
 * NULLHANDLE for hgc makes no context current. */
BOOL APIENTRY pglMakeCurrent(HAB hab, HGC hgc, HWND hwnd) {
    pgl_gc *gc = (pgl_gc *)hgc;
    (void)hab;
    if (!gc) {
        if (current) glFinish();
        sgl_make_current(NULL);
        current = NULL;
        current_hwnd = NULLHANDLE;
        return TRUE;
    }
    if (!hwnd) return FALSE;
    if (current && current != gc) glFinish();
    gc->hwnd = hwnd;
    if (!fit_window(gc) || !sgl_make_current(gc->ctx)) return FALSE;
    current = gc;
    current_hwnd = hwnd;
    return TRUE;
}

/* Gives 0: the rendering is direct. */
LONG APIENTRY pglIsIndirect(HAB hab, HGC hgc) {
    (void)hab;
    (void)hgc;
    return 0;
}

/* Gives the current context of the thread, or NULLHANDLE. */
HGC APIENTRY pglGetCurrentContext(HAB hab) {
    (void)hab;
    return (HGC)current;
}

/* Gives the window of the current context of the thread, or
 * NULLHANDLE. */
HWND APIENTRY pglGetCurrentWindow(HAB hab) {
    (void)hab;
    return current_hwnd;
}

/* Waits until OpenGL completes its drawing, before PM draws. */
void APIENTRY pglWaitGL(HAB hab) {
    (void)hab;
    if (current) glFinish();
}

/* Waits until PM completes its drawing, before OpenGL draws. PM draws
 * before it returns, so there is nothing to do. */
void APIENTRY pglWaitPM(HAB hab) {
    (void)hab;
}

/* Shows the back buffer of the current context in hwnd. Then gives the
 * buffers the size of the window, if it changed. */
void APIENTRY pglSwapBuffers(HAB hab, HWND hwnd) {
    pgl_gc *gc = current;
    (void)hab;
    if (!gc || gc->hwnd != hwnd) return;
    sgl_present(gc->ctx);
    fit_window(gc);
}

/* Gives a memory PS with a bitmap that has a copy of the window of the
 * current context. pglReleaseFrontBitmap destroys them. */
HPS APIENTRY pglGrabFrontBitmap(HAB hab, HPS *phps, HBITMAP *phbitmap) {
    static PSZ data[2] = {NULL, (PSZ) "DISPLAY"};
    pgl_gc *gc = current;
    BITMAPINFOHEADER2 bih;
    SIZEL size = {0, 0};
    POINTL pt[3];
    HPS win;
    if (!gc || !gc->hwnd || grab_hps) return NULLHANDLE;
    grab_hdc = DevOpenDC(hab, OD_MEMORY, "*", 2, (PDEVOPENDATA)data, NULLHANDLE);
    if (!grab_hdc) return NULLHANDLE;
    grab_hps = GpiCreatePS(hab, grab_hdc, &size, PU_PELS | GPIT_MICRO | GPIA_ASSOC);
    memset(&bih, 0, sizeof bih);
    bih.cbFix = sizeof bih;
    bih.cx = (ULONG)gc->width;
    bih.cy = (ULONG)gc->height;
    bih.cPlanes = 1;
    bih.cBitCount = 24;
    grab_hbm = grab_hps ? GpiCreateBitmap(grab_hps, &bih, 0, NULL, NULL) : NULLHANDLE;
    if (!grab_hbm) {
        pglReleaseFrontBitmap(hab);
        return NULLHANDLE;
    }
    GpiSetBitmap(grab_hps, grab_hbm);
    pt[0].x = 0;
    pt[0].y = 0;
    pt[1].x = gc->width;
    pt[1].y = gc->height;
    pt[2].x = 0;
    pt[2].y = 0;
    win = WinGetPS(gc->hwnd);
    GpiBitBlt(grab_hps, win, 3, pt, ROP_SRCCOPY, BBO_IGNORE);
    WinReleasePS(win);
    if (phps) *phps = grab_hps;
    if (phbitmap) *phbitmap = grab_hbm;
    return grab_hps;
}

/* Destroys the memory PS and the bitmap of pglGrabFrontBitmap. */
LONG APIENTRY pglReleaseFrontBitmap(HAB hab) {
    (void)hab;
    if (!grab_hdc) return 0;
    if (grab_hps) GpiSetBitmap(grab_hps, NULLHANDLE);
    if (grab_hbm) GpiDeleteBitmap(grab_hbm);
    if (grab_hps) GpiDestroyPS(grab_hps);
    DevCloseDC(grab_hdc);
    grab_hdc = NULLHANDLE;
    grab_hps = NULLHANDLE;
    grab_hbm = NULLHANDLE;
    return 1;
}

/* Makes the display lists listBase to listBase + count - 1: each one
 * draws a character (first to first + count - 1) with glBitmap, and
 * moves the raster position by its width. The font is fontAttribs, or
 * the current font of hps when fontAttribs is NULL. logicalId is not
 * used: the font is made in a memory PS of its own. */
BOOL APIENTRY pglUseFont(HAB hab, HPS hps, FATTRS *fontAttribs, LONG logicalId, int first, int count,
                         int listBase) {
    static PSZ data[2] = {NULL, (PSZ) "DISPLAY"};
    struct {
        BITMAPINFOHEADER2 h;
        RGB2 colors[2];
    } bmi;
    BITMAPINFOHEADER2 bih;
    FONTMETRICS fm;
    FATTRS fat;
    SIZEL size = {0, 0};
    HDC hdc;
    HPS mps;
    HBITMAP hbm;
    BYTE *bits;
    LONG w, h, desc;
    size_t stride;
    int i, ok = FALSE, fg_one;
    (void)logicalId;
    if (!current || count <= 0) return FALSE;
    if (fontAttribs) {
        fat = *fontAttribs;
    } else {
        if (!hps || !GpiQueryFontMetrics(hps, sizeof fm, &fm)) return FALSE;
        memset(&fat, 0, sizeof fat);
        fat.usRecordLength = sizeof fat;
        fat.lMatch = fm.lMatch;
        memcpy(fat.szFacename, fm.szFacename, sizeof fat.szFacename);
    }
    hdc = DevOpenDC(hab, OD_MEMORY, "*", 2, (PDEVOPENDATA)data, NULLHANDLE);
    if (!hdc) return FALSE;
    mps = GpiCreatePS(hab, hdc, &size, PU_PELS | GPIT_MICRO | GPIA_ASSOC);
    if (!mps) goto close_dc;
    if (GpiCreateLogFont(mps, NULL, 1, &fat) == GPI_ERROR || !GpiSetCharSet(mps, 1) ||
        !GpiQueryFontMetrics(mps, sizeof fm, &fm))
        goto destroy_ps;
    w = fm.lMaxCharInc > 0 ? fm.lMaxCharInc : 1;
    h = fm.lMaxBaselineExt > 0 ? fm.lMaxBaselineExt : 1;
    desc = fm.lMaxDescender;
    memset(&bih, 0, sizeof bih);
    bih.cbFix = sizeof bih;
    bih.cx = (ULONG)w;
    bih.cy = (ULONG)h;
    bih.cPlanes = 1;
    bih.cBitCount = 1;
    hbm = GpiCreateBitmap(mps, &bih, 0, NULL, NULL);
    if (!hbm) goto destroy_ps;
    GpiSetBitmap(mps, hbm);
    stride = (((size_t)w + 31) / 32) * 4;
    bits = (BYTE *)malloc(stride * (size_t)h);
    if (!bits) goto delete_bitmap;
    glPushClientAttrib(GL_CLIENT_PIXEL_STORE_BIT);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    glPixelStorei(GL_UNPACK_LSB_FIRST, GL_FALSE);
    for (i = 0; i < count; i++) {
        CHAR ch = (CHAR)(first + i);
        POINTL pt;
        LONG adv = w;
        size_t k;
        /* Black background, white character. */
        pt.x = 0;
        pt.y = 0;
        GpiSetColor(mps, CLR_BLACK);
        GpiMove(mps, &pt);
        pt.x = w - 1;
        pt.y = h - 1;
        GpiBox(mps, DRO_FILL, &pt, 0, 0);
        GpiSetColor(mps, CLR_WHITE);
        GpiSetBackMix(mps, BM_LEAVEALONE);
        pt.x = 0;
        pt.y = desc;
        GpiCharStringAt(mps, &pt, 1, &ch);
        memset(&bmi, 0, sizeof bmi);
        bmi.h.cbFix = sizeof bmi.h;
        bmi.h.cPlanes = 1;
        bmi.h.cBitCount = 1;
        if (GpiQueryBitmapBits(mps, 0, h, bits, (PBITMAPINFO2)&bmi) != h) break;
        /* The bit of white is the character. glBitmap draws the 1 bits. */
        fg_one = bmi.colors[1].bRed + bmi.colors[1].bGreen + bmi.colors[1].bBlue >
                 bmi.colors[0].bRed + bmi.colors[0].bGreen + bmi.colors[0].bBlue;
        if (!fg_one)
            for (k = 0; k < stride * (size_t)h; k++) bits[k] = (BYTE)~bits[k];
        GpiQueryWidthTable(mps, (LONG)(unsigned char)ch, 1, &adv);
        glNewList((GLuint)(listBase + i), GL_COMPILE);
        glBitmap((GLsizei)w, (GLsizei)h, 0.0f, (GLfloat)desc, (GLfloat)adv, 0.0f, bits);
        glEndList();
    }
    ok = i == count;
    glPopClientAttrib();
    free(bits);
delete_bitmap:
    GpiSetBitmap(mps, NULLHANDLE);
    GpiDeleteBitmap(hbm);
destroy_ps:
    GpiSetCharSet(mps, LCID_DEFAULT);
    GpiDeleteSetId(mps, 1);
    GpiDestroyPS(mps);
close_dc:
    DevCloseDC(hdc);
    return ok ? TRUE : FALSE;
}

/* Gives a color index context the colors of the palette hpal. Gives the
 * number of colors, or 0 on failure. */
LONG APIENTRY pglSelectColorIndexPalette(HAB hab, HPAL hpal, HGC hgc) {
    pgl_gc *gc = (pgl_gc *)hgc;
    ULONG colors[256];
    LONG n, i;
    (void)hab;
    if (!gc || gc->cfg.rgba || !hpal) return 0;
    n = GpiQueryPaletteInfo(hpal, NULLHANDLE, 0, 0, 256, colors);
    if (n <= 0) return 0;
    if (n > 256) n = 256;
    for (i = 0; i < n; i++) {
        gc->palette[i].bRed = (BYTE)(colors[i] >> 16);
        gc->palette[i].bGreen = (BYTE)(colors[i] >> 8);
        gc->palette[i].bBlue = (BYTE)colors[i];
    }
    return n;
}
