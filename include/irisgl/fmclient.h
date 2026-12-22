/* fmclient.h - the IRIS font manager calls of softgl.
 *
 * softgl has one font: the 6 x 13 pixel font of the IRIS GL calls. Each
 * font name gives it. fmscalefont gives it at a different height in
 * pixels. softgl wrote this header from the description of the calls.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#ifndef IRISGL_FMCLIENT_H
#define IRISGL_FMCLIENT_H

#ifdef __cplusplus
extern "C" {
#endif

typedef void *fmfonthandle;

/* The description of a font (fmgetfontinfo). */
typedef struct fmfontinfo {
  long printermatched;
  long fixed_width;     /* 1: each character has the same width */
  long xorig, yorig;    /* the origin of the character cell, from its bottom-left corner */
  long xsize, ysize;    /* the size of the character cell in pixels */
  long height;          /* the height of the font in pixels */
  long nglyphs;         /* the number of characters */
  double matrix00, matrix01, matrix10, matrix11; /* the matrix of fmmakefont */
  long type;
  long encoding;
  long resolution;
  long weight;
} fmfontinfo;

void fminit(void);
fmfonthandle fmfindfont(const char *face);
fmfonthandle fmscalefont(fmfonthandle fh, double scale);
fmfonthandle fmmakefont(fmfonthandle fh, double matrix[3][2]);
void fmsetfont(fmfonthandle fh);
void fmfreefont(fmfonthandle fh);
long fmprstr(const char *str);
void fmprchar(char c);
long fmgetstrwidth(fmfonthandle fh, const char *str);
long fmgetchrwidth(fmfonthandle fh, unsigned int c);
long fmgetfontinfo(fmfonthandle fh, fmfontinfo *info);
long fmgetfontname(fmfonthandle fh, long len, char *str);
long fmgetcomment(fmfonthandle fh, long len, char *str);
void fmenumerate(void (*callback)(char *name));
void fmsetpath(const char *path);
char *fmfontpath(void);
void fmcachelimit(long limit);
long fmgetcacheused(void);

#ifdef __cplusplus
}
#endif

#endif /* IRISGL_FMCLIENT_H */
