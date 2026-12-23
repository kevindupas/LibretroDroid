/*
 *     NewGBA: a second window fed by the same GL context, for consoles with two screens.
 *
 *     This program is free software: you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation, either version 3 of the License, or
 *     (at your option) any later version.
 */

#ifndef LIBRETRODROID_SECONDSCREEN_H
#define LIBRETRODROID_SECONDSCREEN_H

#include <EGL/egl.h>
#include <android/native_window.h>
#include <functional>
#include <mutex>

#include "utils/rect.h"

namespace libretrodroid {

class SecondScreen {
public:
    ~SecondScreen();

    /** Any thread. Takes over one reference to [window]; null removes the screen. */
    void setWindow(ANativeWindow* window);

    /** Any thread. Part of the frame drawn there (0..1, origin at the top left of the picture). */
    void setCrop(Rect crop);

    /** True until the window has received a first picture. */
    bool needsFrame();

    /**
     * GL thread, context current. Makes the window current, calls [draw] with its size and the part
     * of the frame to show, presents it, then gives the main surface back.
     */
    void render(const std::function<void(int, int, Rect)>& draw);

private:
    void destroySurface();

    std::mutex mutex;
    ANativeWindow* window = nullptr;
    Rect crop = Rect(0.0F, 0.0F, 1.0F, 1.0F);
    bool waitingForFrame = false;
    bool failed = false;

    EGLDisplay display = EGL_NO_DISPLAY;
    EGLContext context = EGL_NO_CONTEXT;
    EGLSurface surface = EGL_NO_SURFACE;
};

} // namespace libretrodroid

#endif //LIBRETRODROID_SECONDSCREEN_H
