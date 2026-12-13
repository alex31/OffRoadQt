// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QImage>
#include <memory>

namespace offroad {
// Surface OpenGL hors écran pour les captures et les tests sans serveur d’affichage.
class EglCanvas {
  public:
    EglCanvas();
    ~EglCanvas();
    QString makeCurrent(QSize physicalSize);
    void doneCurrent();
    QImage read() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> d;
};
} // namespace offroad
