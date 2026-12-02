/* pmcube.c - a lit, depth-tested cube that turns in a Presentation
 * Manager window, with softgl and its pgl calls. Close the window to
 * stop.
 *
 *     make os2
 *     pmcube.exe
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <os2.h>

#include <GL/gl.h>
#include <GL/glu.h>
#include <GL/pgl.h>

#define TIMER_ID 1

static HAB hab;
static HGC hgc;
static float angle;

/* Draws the cube: six faces with normals. */
static void cube(void) {
    static const GLfloat n[6][3] = {{0, 0, 1}, {0, 0, -1}, {1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}};
    static const GLfloat f[6][4][3] = {
        {{-1, -1, 1}, {1, -1, 1}, {1, 1, 1}, {-1, 1, 1}},     {{1, -1, -1}, {-1, -1, -1}, {-1, 1, -1}, {1, 1, -1}},
        {{1, -1, 1}, {1, -1, -1}, {1, 1, -1}, {1, 1, 1}},     {{-1, -1, -1}, {-1, -1, 1}, {-1, 1, 1}, {-1, 1, -1}},
        {{-1, 1, 1}, {1, 1, 1}, {1, 1, -1}, {-1, 1, -1}},     {{-1, -1, -1}, {1, -1, -1}, {1, -1, 1}, {-1, -1, 1}},
    };
    int i, k;
    glBegin(GL_QUADS);
    for (i = 0; i < 6; i++) {
        glNormal3fv(n[i]);
        for (k = 0; k < 4; k++) glVertex3fv(f[i][k]);
    }
    glEnd();
}

/* Sets the viewport and the projection for a window of w by h pixels. */
static void reshape(int w, int h) {
    if (h < 1) h = 1;
    glViewport(0, 0, w, h);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    gluPerspective(40.0, (double)w / h, 1.0, 20.0);
    glMatrixMode(GL_MODELVIEW);
}

/* Draws one frame and shows it. */
static void draw(HWND hwnd) {
    static const GLfloat red[4] = {0.9f, 0.2f, 0.1f, 1};
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glLoadIdentity();
    glTranslatef(0, 0, -7);
    glRotatef(angle, 1, 1, 0);
    glMaterialfv(GL_FRONT, GL_AMBIENT_AND_DIFFUSE, red);
    cube();
    pglSwapBuffers(hab, hwnd);
}

/* Sets the GL state that does not change. */
static void init_gl(void) {
    static const GLfloat light[4] = {1, 1, 2, 0};
    glClearColor(0.1f, 0.1f, 0.3f, 1);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_LIGHTING);
    glEnable(GL_LIGHT0);
    glLightfv(GL_LIGHT0, GL_POSITION, light);
}

/* The window procedure of the client window. */
static MRESULT EXPENTRY client_proc(HWND hwnd, ULONG msg, MPARAM mp1, MPARAM mp2) {
    switch (msg) {
        case WM_CREATE: {
            static int attribs[] = {PGL_RGBA, PGL_DOUBLEBUFFER, PGL_DEPTH_SIZE, 16, PGL_None};
            PVISUALCONFIG cfg = pglChooseConfig(hab, attribs);
            hgc = cfg ? pglCreateContext(hab, cfg, NULLHANDLE, TRUE) : NULLHANDLE;
            if (!hgc || !pglMakeCurrent(hab, hgc, hwnd)) return (MRESULT)TRUE; /* stop */
            init_gl();
            WinStartTimer(hab, hwnd, TIMER_ID, 40);
            return 0;
        }
        case WM_SIZE:
            /* pglMakeCurrent gives the buffers the new size of the
             * window (in mp2). */
            pglMakeCurrent(hab, hgc, hwnd);
            reshape(SHORT1FROMMP(mp2), SHORT2FROMMP(mp2));
            return 0;
        case WM_TIMER:
            angle += 3;
            WinInvalidateRect(hwnd, NULL, FALSE);
            return 0;
        case WM_PAINT: {
            HPS hps = WinBeginPaint(hwnd, NULLHANDLE, NULL);
            WinEndPaint(hps);
            draw(hwnd);
            return 0;
        }
        case WM_DESTROY:
            WinStopTimer(hab, hwnd, TIMER_ID);
            pglMakeCurrent(hab, NULLHANDLE, NULLHANDLE);
            pglDestroyContext(hab, hgc);
            return 0;
    }
    return WinDefWindowProc(hwnd, msg, mp1, mp2);
}

/* Makes the window and runs the message loop. */
int main(void) {
    ULONG flags = FCF_TITLEBAR | FCF_SYSMENU | FCF_SIZEBORDER | FCF_MINMAX | FCF_SHELLPOSITION |
                  FCF_TASKLIST;
    HWND frame, client;
    HMQ hmq;
    QMSG qmsg;
    hab = WinInitialize(0);
    hmq = WinCreateMsgQueue(hab, 0);
    if (!(pglQueryCapability(hab) & PGL_CAP_OPENGL)) return 1;
    WinRegisterClass(hab, "PmCube", client_proc, CS_SIZEREDRAW, 0);
    frame = WinCreateStdWindow(HWND_DESKTOP, WS_VISIBLE, &flags, "PmCube", "softgl cube", 0, 0, 0,
                               &client);
    if (frame) {
        while (WinGetMsg(hab, &qmsg, NULLHANDLE, 0, 0)) WinDispatchMsg(hab, &qmsg);
        WinDestroyWindow(frame);
    }
    WinDestroyMsgQueue(hmq);
    WinTerminate(hab);
    return 0;
}
