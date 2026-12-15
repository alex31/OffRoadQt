// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QString>

class QWidget;

namespace offroad {
class TopoAccess {
    QString session;
    bool rejected = false;

  public:
    enum Result { Cancel, Open, Forget };
    Result request(QWidget *owner, bool persistent, bool configure);
    const QString &key() const { return session; }
    void reject() {
        rejected = true;
        session.clear();
    }
};
} // namespace offroad
