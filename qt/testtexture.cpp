// SPDX-License-Identifier: GPL-3.0-or-later
#include "eglcanvas.h"
#include "maptexture.h"
#include <GL/gl.h>
#include <QDebug>

using namespace offroad;
namespace {
void require(bool ok, const QString &error) {
    if (!ok)
        throw Error(error);
}
void check(const QString &error) {
    require(error.isEmpty(), error);
}
void pixel(const QImage &image, int x, int y, QColor expected) {
    require(image.rect().contains(x, y), "Pixel hors de l’image.");
    const QColor got = image.pixelColor(x, y);
    require(std::abs(got.red() - expected.red()) <= 1 && std::abs(got.green() - expected.green()) <= 1 &&
                std::abs(got.blue() - expected.blue()) <= 1 && got.alpha() == expected.alpha(),
            QString("Pixel (%1, %2) · %3, attendu %4")
                .arg(x)
                .arg(y)
                .arg(got.name(QColor::HexArgb), expected.name(QColor::HexArgb)));
}

void exercise(EglCanvas &canvas, MapTexture &texture, View camera) {
    const QColor paper("#f3f2e9");
    MapImage map;
    map.view = camera;
    map.view.size = QSize(48, 32);
    map.image = QImage(map.view.size, QImage::Format_ARGB32_Premultiplied);
    {
        QPainter p(&map.image);
        p.fillRect(0, 0, 24, 16, Qt::red);
        p.fillRect(24, 0, 24, 16, Qt::green);
        p.fillRect(0, 16, 24, 16, Qt::blue);
        p.fillRect(24, 16, 24, 16, Qt::yellow);
    }
    auto draw = [&](const MapImage &base, const MapImage &detail = {}, float opacity = 1.f) {
        check(texture.draw(camera, base, detail, opacity));
        auto image = canvas.read();
        require(image.size() == camera.size * camera.dpr, "Taille de la surface incorrecte.");
        return image;
    };

    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, 1, 1);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 1);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 1);
    glPixelStorei(GL_UNPACK_SWAP_BYTES, GL_TRUE);
    glPixelStorei(GL_PACK_SWAP_BYTES, GL_TRUE);
    QImage frame = draw(map);
    pixel(frame, 7, 8, paper);
    pixel(frame, 8, 8, Qt::red);
    pixel(frame, 55, 8, Qt::green);
    pixel(frame, 8, 39, Qt::blue);
    pixel(frame, 55, 39, Qt::yellow);
    pixel(frame, 56, 39, paper);
    camera.zoom -= 1;
    frame = draw(map);
    pixel(frame, 19, 16, paper);
    pixel(frame, 20, 16, Qt::red);
    pixel(frame, 43, 31, Qt::yellow);
    pixel(frame, 44, 31, paper);

    // Zoom 2× ancré en (22, 18). La frontière rouge/vert se déplace de x=32 à x=42.
    camera.zoom += 2;
    camera.center = camera.worldPoint({22, 18});
    frame = draw(map);
    pixel(frame, 40, 28, Qt::red);
    pixel(frame, 41, 24, QColor(191, 64, 0));
    pixel(frame, 43, 31, Qt::yellow);
    pixel(frame, 44, 28, Qt::green);
    require(texture.uploadCount() == 1, "Le zoom a rechargé la texture.");

    canvas.doneCurrent();
    require(canvas.read().isNull(), "Lecture d’une surface inactive.");
    {
        EglCanvas other;
        check(other.makeCurrent({32, 32}));
    }
    camera.center = map.view.center;
    camera.zoom = map.view.zoom;
    camera.dpr = 1.25;
    check(canvas.makeCurrent(camera.size * camera.dpr));
    frame = draw(map);
    pixel(frame, 9, 10, paper);
    pixel(frame, 10, 10, Qt::red);
    pixel(frame, 69, 49, Qt::yellow);
    pixel(frame, 70, 49, paper);
    camera.dpr = 2;
    check(canvas.makeCurrent(camera.size * camera.dpr));
    MapImage detail;
    detail.view = camera;
    detail.view.size = QSize(24, 16);
    detail.image = QImage(detail.view.size * 2, QImage::Format_ARGB32_Premultiplied);
    detail.image.setDevicePixelRatio(2);
    detail.image.fill(Qt::white);
    frame = draw(map, detail, .5f);
    pixel(frame, 15, 16, paper);
    pixel(frame, 16, 16, Qt::red);
    pixel(frame, 39, 32, Qt::red);
    pixel(frame, 40, 32, QColor(255, 128, 128));
    pixel(frame, 87, 63, QColor(255, 255, 128));
    pixel(frame, 88, 63, Qt::yellow);
    pixel(draw(detail, map, 0), 40, 32, Qt::white);
    pixel(draw({}, map), 40, 32, Qt::red);
    pixel(draw(detail, map, .25f), 40, 32, QColor(255, 191, 191));
    require(texture.uploadCount() == 2, "Le changement de couche a rechargé une texture connue.");
    map.image.fill(Qt::cyan);
    pixel(draw(map), 40, 32, Qt::cyan);
    require(texture.uploadCount() == 3, "La modification de l’image a été ignorée.");
    map.image.fill(Qt::magenta);
    pixel(draw(map), 40, 32, Qt::magenta);
    pixel(draw(detail), 40, 32, Qt::white);
    auto beforeReturn = texture.uploadCount();
    pixel(draw(map), 40, 32, Qt::magenta);
    require(texture.uploadCount() == beforeReturn,
            "L’aller-retour entre deux niveaux a rechargé une texture connue.");
    detail.image.fill(Qt::black);
    pixel(draw(detail, map, .5f), 40, 32, QColor(128, 0, 128));
    require(texture.uploadCount() == beforeReturn + 1, "La nouvelle couche a évincé la couche réutilisée.");
    pixel(draw({}), 40, 32, paper);
}
} // namespace

int main() {
    View camera;
    camera.size = QSize(64, 48);
    EglCanvas canvas;
    auto error = canvas.makeCurrent(camera.size);
    if (!error.isEmpty()) {
        qWarning().noquote() << error;
        return 1;
    }
    qInfo("OpenGL %s · %s", glGetString(GL_VERSION), glGetString(GL_RENDERER));
    MapTexture texture;
    try {
        check(texture.initialize());
        exercise(canvas, texture, camera);
        texture.release();
        check(texture.initialize());
        texture.release();
    } catch (const std::exception &e) {
        qCritical("%s", e.what());
        return 1;
    }
    return 0;
}
