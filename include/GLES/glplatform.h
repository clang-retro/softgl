/* glplatform.h - the call conventions of the OpenGL ES 1.1 interface
 * of softgl.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#ifndef __glplatform_h_
#define __glplatform_h_

#include <KHR/khrplatform.h>

#ifndef GL_API
#define GL_API KHRONOS_APICALL
#endif
#ifndef GL_APIENTRY
#define GL_APIENTRY KHRONOS_APIENTRY
#endif

#endif /* __glplatform_h_ */
