/*
 *     NewGBA: a second window fed by the same GL context, for consoles with two screens.
 *
 *     This program is free software: you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation, either version 3 of the License, or
 *     (at your option) any later version.
 */

#include "secondscreen.h"
#include "log.h"

namespace libretrodroid {

SecondScreen::~SecondScreen() {
    setWindow(nullptr);
}

void SecondScreen::destroySurface() {
    if (surface != EGL_NO_SURFACE) {
        // Never current outside render(), so it can be destroyed from any thread.
        eglDestroySurface(display, surface);
        surface = EGL_NO_SURFACE;
    }
}

void SecondScreen::setWindow(ANativeWindow* newWindow) {
    std::lock_guard<std::mutex> lock(mutex);
    destroySurface();
    if (window != nullptr) ANativeWindow_release(window);
    window = newWindow;
    failed = false;
    waitingForFrame = newWindow != nullptr;
}

void SecondScreen::setCrop(Rect newCrop) {
    std::lock_guard<std::mutex> lock(mutex);
    crop = newCrop;
    waitingForFrame = window != nullptr;
}

bool SecondScreen::needsFrame() {
    std::lock_guard<std::mutex> lock(mutex);
    return waitingForFrame && !failed;
}

void SecondScreen::render(const std::function<void(int, int, Rect)>& draw) {
    std::lock_guard<std::mutex> lock(mutex);
    if (window == nullptr || failed) return;

    EGLDisplay currentDisplay = eglGetCurrentDisplay();
    EGLContext currentContext = eglGetCurrentContext();
    if (currentDisplay == EGL_NO_DISPLAY || currentContext == EGL_NO_CONTEXT) return;

    // The view lost its context (app sent to the background): the surface belongs to the old one.
    if (surface != EGL_NO_SURFACE && (currentContext != context || currentDisplay != display)) {
        destroySurface();
    }

    if (surface == EGL_NO_SURFACE) {
        EGLint configId = 0;
        EGLConfig config = nullptr;
        EGLint count = 0;
        eglQueryContext(currentDisplay, currentContext, EGL_CONFIG_ID, &configId);
        const EGLint attributes[] = { EGL_CONFIG_ID, configId, EGL_NONE };
        if (!eglChooseConfig(currentDisplay, attributes, &config, 1, &count) || count < 1) {
            LOGE("Second screen: no EGL config (0x%x)", eglGetError());
            failed = true;
            return;
        }
        surface = eglCreateWindowSurface(currentDisplay, config, window, nullptr);
        if (surface == EGL_NO_SURFACE) {
            LOGE("Second screen: cannot create the surface (0x%x)", eglGetError());
            failed = true;
            return;
        }
        display = currentDisplay;
        context = currentContext;
    }

    EGLSurface mainDraw = eglGetCurrentSurface(EGL_DRAW);
    EGLSurface mainRead = eglGetCurrentSurface(EGL_READ);

    if (!eglMakeCurrent(display, surface, surface, context)) {
        LOGE("Second screen: cannot make the surface current (0x%x)", eglGetError());
        eglMakeCurrent(display, mainDraw, mainRead, context);
        destroySurface();
        failed = true;
        return;
    }

    // The main surface paces the frames: this one must never wait for its own display.
    eglSwapInterval(display, 0);

    EGLint width = 0;
    EGLint height = 0;
    eglQuerySurface(display, surface, EGL_WIDTH, &width);
    eglQuerySurface(display, surface, EGL_HEIGHT, &height);
    if (width > 0 && height > 0) {
        draw(width, height, crop);
        if (eglSwapBuffers(display, surface)) {
            waitingForFrame = false;
        } else {
            LOGE("Second screen: swap failed (0x%x)", eglGetError());
            failed = true;
        }
    }

    eglMakeCurrent(display, mainDraw, mainRead, context);
    if (failed) destroySurface();
}

} // namespace libretrodroid
