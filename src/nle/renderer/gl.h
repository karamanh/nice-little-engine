/**
 * @file gl.h
 * @brief OpenGL's functions, from wherever this platform keeps them.
 *
 * Desktop OpenGL 3.3 through GLEW, or OpenGL ES 3 where that is all there is
 * (NLE_GLES): a phone. The engine draws with what the two have in common;
 * the handful of places that differ say so where they are.
 */

#pragma once

#ifdef NLE_GLES
#if defined(__APPLE__)
// An iPhone or an iPad keeps them under a name of its own.
#include <OpenGLES/ES3/gl.h>
#include <OpenGLES/ES3/glext.h>
#else
#include <GLES3/gl3.h>
#include <GLES2/gl2ext.h>
#endif

// A desktop's ways of filling a triangle, named so the engine can keep asking
// for them by name. OpenGL ES only fills, and nothing passes these to it.
#ifndef GL_POINT
#define GL_POINT 0x1B00
#define GL_LINE 0x1B01
#define GL_FILL 0x1B02
#endif
#else
#include <GL/glew.h>
#endif

namespace nle
{

/**
 * @brief The framebuffer that is the screen.
 *
 * Nought, nearly everywhere: the one a window is given, which is what is
 * drawn on while nothing else is bound. Not on an iPhone or an iPad, where
 * the window has none and the screen is a framebuffer of the view's own, by
 * some other name -- binding nought there is binding nothing, and whatever is
 * drawn next is drawn nowhere. So whatever means "back to the screen" binds
 * this, and the window says what it is (window_sdl::measure).
 */
inline GLuint& screen_framebuffer_name()
{
    static GLuint name = 0;
    return name;
}

inline GLuint screen_framebuffer()
{
    return screen_framebuffer_name();
}

/**
 * @brief The renderbuffer the screen's colour is in, on an iPhone or an iPad.
 *
 * What such a screen shows when a frame is handed over is whichever
 * renderbuffer is bound at that moment: SDL leaves binding it again to
 * whoever bound another. A target made with a depth renderbuffer of its own
 * leaves that one bound, the frame is refused (GL_INVALID_OPERATION), and the
 * last frame shown stays on the screen while the program goes on drawing
 * frames nobody sees. So the window binds this just before it hands a frame
 * over (window_sdl). Nought elsewhere, where nothing asks for it.
 */
inline GLuint& screen_renderbuffer_name()
{
    static GLuint name = 0;
    return name;
}

inline GLuint screen_renderbuffer()
{
    return screen_renderbuffer_name();
}

} // namespace nle
