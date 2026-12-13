// SPDX-License-Identifier: GPL-3.0-or-later
#include "mapdisplay.h"
#include "eglcanvas.h"
#include "maptexture.h"
#include "mapwidget.h"
#include <QApplication>
#include <QMessageBox>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QOpenGLWidget>

namespace offroad {
QSurfaceFormat mapFormat() {
    QSurfaceFormat format;
    format.setRenderableType(QSurfaceFormat::OpenGL);
    format.setVersion(3, 2);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setSwapInterval(1);
    return format;
}

// Tester le pilote avant de créer la fenêtre principale et de charger les OBF.
QString checkOpenGL() {
    QOpenGLContext probe;
    probe.setFormat(mapFormat());
    if (!probe.create() || !probe.isValid())
        return "Impossible de créer le contexte graphique.";
    if (probe.isOpenGLES() || probe.format().version() < std::make_pair(3, 2))
        return "La version d’OpenGL fournie par le pilote est incompatible.";
    QOffscreenSurface surface;
    surface.setFormat(probe.format());
    surface.create();
    if (!surface.isValid() || !probe.makeCurrent(&surface))
        return "Le contexte graphique ne peut pas être activé.";
    probe.doneCurrent();
    return {};
}

int graphicsError(const QString &reason) {
    auto message = "OffRoad nécessite OpenGL 3.2 ou supérieur pour afficher la carte.\n" + reason +
                   "\nVérifie le pilote graphique et la session d’affichage.";
    qCritical().noquote() << message;
    if (QGuiApplication::platformName().startsWith("wayland") || QGuiApplication::platformName() == "xcb")
        QMessageBox::critical(nullptr, "OffRoad · OpenGL indisponible", message);
    return 1;
}

// Une erreur dans initializeGL ou paintGL peut se produire avant app.exec().
// Attendre le retour dans la boucle Qt pour quitter proprement, sans repli.
static void stopDisplay(const QString &reason) {
    QTimer::singleShot(0, qApp, [reason] { QCoreApplication::exit(graphicsError(reason)); });
}

class MapSurface final : public QOpenGLWidget {
    MapWidget *map;
    MapTexture texture;
    bool initialized = false, failed = false;

    void fail(const QString &why) {
        if (!failed)
            stopDisplay(why);
        failed = true;
    }
    void release() {
        if (!initialized)
            return;
        disconnect(context(), &QOpenGLContext::aboutToBeDestroyed, this, &MapSurface::release);
        makeCurrent();
        if (QOpenGLContext::currentContext() == context()) {
            texture.release();
            doneCurrent();
        } else
            fail("Le contexte OpenGL de la carte a été perdu.");
        initialized = false;
    }
    void initializeGL() override {
        if (context()->isOpenGLES() || context()->format().version() < std::make_pair(3, 2)) {
            fail("Le contexte de la carte est incompatible.");
            return;
        }
        auto issue = texture.initialize();
        if (!issue.isEmpty()) {
            fail(issue);
            return;
        }
        initialized = true;
        connect(context(), &QOpenGLContext::aboutToBeDestroyed, this, &MapSurface::release,
                Qt::DirectConnection);
        auto *gl = context()->functions();
        qInfo().nospace() << "OffRoad · OpenGL "
                          << reinterpret_cast<const char *>(gl->glGetString(GL_VERSION)) << " · "
                          << reinterpret_cast<const char *>(gl->glGetString(GL_RENDERER));
    }
    void paintEvent(QPaintEvent *event) override {
        QOpenGLWidget::paintEvent(event);
        if (!isValid())
            fail("Impossible de créer la surface OpenGL de la carte.");
    }
    void paintGL() override {
        if (failed || !initialized)
            return;
        if (auto issue = map->paintBackground(texture); !issue.isEmpty()) {
            fail(issue);
            return;
        }
        QPainter p(this);
        map->paintLayers(p);
    }

  public:
    explicit MapSurface(MapWidget *owner) : QOpenGLWidget(owner), map(owner) {
        auto format = mapFormat();
        format.setSamples(4);
        setFormat(format);
        owner->firstFramePending = true;
        connect(
            this, &QOpenGLWidget::frameSwapped, owner,
            [owner] {
                owner->firstFramePending = false;
                emit owner->firstFramePresented();
            },
            Qt::ConnectionType(Qt::QueuedConnection | Qt::SingleShotConnection));
    }
    ~MapSurface() override { release(); }
};

// --capture et les tests Qt hors écran n’ont pas de fenêtre native. Ils utilisent
// le même programme OpenGL sur une surface EGL et relisent les pixels pour le PNG.
class CaptureSurface final : public QWidget {
    MapWidget *map;
    EglCanvas canvas;
    MapTexture texture;
    bool failed = false;

    void paintEvent(QPaintEvent *) override {
        if (failed || size().isEmpty())
            return;
        auto dpr = devicePixelRatioF();
        QString issue = canvas.makeCurrent(size() * dpr);
        QImage image;
        if (issue.isEmpty()) {
            issue = map->paintBackground(texture);
            if (issue.isEmpty())
                image = canvas.read();
            canvas.doneCurrent();
        }
        if (image.isNull()) {
            failed = true;
            stopDisplay(issue.isEmpty() ? "Lecture de la surface OpenGL impossible." : issue);
            return;
        }
        image.setDevicePixelRatio(dpr);
        QPainter p(this);
        p.drawImage(QPointF(), image);
        map->paintLayers(p);
    }

  public:
    explicit CaptureSurface(MapWidget *owner) : QWidget(owner), map(owner) {
        auto issue = canvas.makeCurrent({1, 1});
        if (issue.isEmpty()) {
            issue = texture.initialize();
            canvas.doneCurrent();
        }
        if (!issue.isEmpty())
            throw Error("OpenGL hors écran indisponible. " + issue);
        setAttribute(Qt::WA_OpaquePaintEvent);
    }
    ~CaptureSurface() override {
        if (canvas.makeCurrent({1, 1}).isEmpty()) {
            texture.release();
            canvas.doneCurrent();
        }
    }
};

QWidget *createMapDisplay(MapWidget *map) {
    QWidget *display;
    if (QGuiApplication::platformName() == "offscreen")
        display = new CaptureSurface(map);
    else
        display = new MapSurface(map);
    display->setObjectName("mapDisplay");
    display->setAttribute(Qt::WA_TransparentForMouseEvents);
    display->setFocusPolicy(Qt::NoFocus);
    return display;
}
} // namespace offroad
