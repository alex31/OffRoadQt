// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "render.h"

namespace offroad {
// Une instance par contexte. Appeler release() avant de libérer le contexte courant.
class MapTexture {
  public:
    MapTexture() = default;
    MapTexture(const MapTexture &) = delete;
    MapTexture &operator=(const MapTexture &) = delete;
    QString initialize();
    void release();
    QString draw(const View &camera, const MapImage &base, const MapImage &detail, float opacity);
    quint64 uploadCount() const { return uploads; }

  private:
    struct Layer {
        unsigned texture = 0;
        QSize size;
        qint64 key = 0;
    };
    Layer layers[2];
    unsigned program = 0, vao = 0;
    int placement = -1, alpha = -1;
    quint64 uploads = 0;
    QString paint(const View &camera, const MapImage &frame, qint64 keep, float opacity);
};
} // namespace offroad
