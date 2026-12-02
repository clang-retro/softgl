/* dos.h - a fake <dos.h> for the host tests of the DOS Glide drivers:
 * the port functions read 0 and do not write.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#ifndef SGL_FAKE_DOS_H
#define SGL_FAKE_DOS_H

/* Reads a byte from port. The fake gives 8 (the vertical retrace), so
 * that the waits for the retrace stop. */
static inline unsigned char inportb(unsigned short port) {
  (void)port;
  return 8;
}

/* Writes value to port. The fake does nothing. */
static inline void outportb(unsigned short port, unsigned char value) { (void)port, (void)value; }

#endif
