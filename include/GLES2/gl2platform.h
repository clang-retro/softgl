/* gl2platform.h - the call conventions of the OpenGL ES 2.0 interface
 * of softgl.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#ifndef __gl2platform_h_
#define __gl2platform_h_

#include <KHR/khrplatform.h>

#ifndef GL_APICALL
#define GL_APICALL KHRONOS_APICALL
#endif
#ifndef GL_APIENTRY
#define GL_APIENTRY KHRONOS_APIENTRY
#endif
#define GL_APIENTRYP GL_APIENTRY *

#endif /* __gl2platform_h_ */
