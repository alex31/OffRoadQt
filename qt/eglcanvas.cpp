// SPDX-License-Identifier: GPL-3.0-or-later
#include "eglcanvas.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GL/gl.h>

namespace offroad {
namespace {
QString eglError(const QString &action) {
    return QString("OpenGL hors écran · %1 (EGL 0x%2)").arg(action).arg(eglGetError(), 0, 16);
}

// EGL renvoie le même display aux différents widgets. Un eglTerminate lors de la
// destruction de l’un d’eux invaliderait aussi les contextes des autres.
struct SharedDisplay {
    EGLDisplay handle;
    QString error;
    SharedDisplay() {
        handle = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
        if (handle != EGL_NO_DISPLAY && eglInitialize(handle, nullptr, nullptr))
            return;
        handle = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        if (handle == EGL_NO_DISPLAY || !eglInitialize(handle, nullptr, nullptr)) {
            error = eglError("initialisation impossible");
            handle = EGL_NO_DISPLAY;
        }
    }
    ~SharedDisplay() {
        if (handle != EGL_NO_DISPLAY)
            eglTerminate(handle);
    }
};
} // namespace

struct EglCanvas::Impl {
    EGLDisplay display = EGL_NO_DISPLAY;
    EGLConfig config = nullptr;
    EGLContext context = EGL_NO_CONTEXT;
    EGLSurface surface = EGL_NO_SURFACE;
    QSize size;
};

EglCanvas::EglCanvas() : d(std::make_unique<Impl>()) {}

EglCanvas::~EglCanvas() {
    doneCurrent();
    if (d->surface != EGL_NO_SURFACE)
        eglDestroySurface(d->display, d->surface);
    if (d->context != EGL_NO_CONTEXT)
        eglDestroyContext(d->display, d->context);
}

QString EglCanvas::makeCurrent(QSize physicalSize) {
    if (physicalSize.isEmpty())
        return "Dimensions de la surface OpenGL invalides.";
    static const SharedDisplay display;
    if (!display.error.isEmpty())
        return display.error;
    if (!eglBindAPI(EGL_OPENGL_API))
        return eglError("API OpenGL indisponible");
    if (d->context == EGL_NO_CONTEXT) {
        d->display = display.handle;
        constexpr EGLint config[] = {EGL_RENDERABLE_TYPE,
                                     EGL_OPENGL_BIT,
                                     EGL_SURFACE_TYPE,
                                     EGL_PBUFFER_BIT,
                                     EGL_RED_SIZE,
                                     8,
                                     EGL_GREEN_SIZE,
                                     8,
                                     EGL_BLUE_SIZE,
                                     8,
                                     EGL_ALPHA_SIZE,
                                     8,
                                     EGL_NONE};
        EGLint count = 0;
        if (!eglChooseConfig(d->display, config, &d->config, 1, &count))
            return eglError("recherche de configuration impossible");
        if (count != 1)
            return "Aucune surface OpenGL hors écran RGBA disponible.";
        constexpr EGLint attrs[] = {EGL_CONTEXT_MAJOR_VERSION,
                                    3,
                                    EGL_CONTEXT_MINOR_VERSION,
                                    2,
                                    EGL_CONTEXT_OPENGL_PROFILE_MASK,
                                    EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
                                    EGL_NONE};
        d->context = eglCreateContext(d->display, d->config, EGL_NO_CONTEXT, attrs);
        if (d->context == EGL_NO_CONTEXT)
            return eglError("création du contexte OpenGL 3.2 impossible");
    }
    EGLSurface surface = d->surface;
    if (physicalSize != d->size) {
        EGLint dims[] = {EGL_WIDTH, physicalSize.width(), EGL_HEIGHT, physicalSize.height(), EGL_NONE};
        surface = eglCreatePbufferSurface(d->display, d->config, dims);
        if (surface == EGL_NO_SURFACE)
            return eglError("création de la surface impossible");
    }
    if (!eglMakeCurrent(d->display, surface, surface, d->context)) {
        auto error = eglError("activation du contexte impossible");
        if (surface != d->surface)
            eglDestroySurface(d->display, surface);
        return error;
    }
    if (d->surface != EGL_NO_SURFACE && surface != d->surface)
        eglDestroySurface(d->display, d->surface);
    d->surface = surface;
    d->size = physicalSize;
    glViewport(0, 0, physicalSize.width(), physicalSize.height());
    return {};
}

void EglCanvas::doneCurrent() {
    if (d->context != EGL_NO_CONTEXT && eglGetCurrentContext() == d->context)
        eglMakeCurrent(d->display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
}

QImage EglCanvas::read() const {
    if (d->context == EGL_NO_CONTEXT || eglGetCurrentContext() != d->context)
        return {};
    QImage image(d->size, QImage::Format_ARGB32_Premultiplied);
    if (image.isNull())
        return {};
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glPixelStorei(GL_PACK_ROW_LENGTH, 0);
    glPixelStorei(GL_PACK_SKIP_ROWS, 0);
    glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
    glPixelStorei(GL_PACK_SWAP_BYTES, GL_FALSE);
    glReadPixels(0, 0, image.width(), image.height(), GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, image.bits());
    if (glGetError() != GL_NO_ERROR)
        return {};
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    return std::move(image).flipped(Qt::Vertical);
#else
    return std::move(image).mirrored(false, true);
#endif
}
} // namespace offroad
