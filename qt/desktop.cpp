// SPDX-License-Identifier: GPL-3.0-or-later
#include "desktop.h"
#include "geo.h"
#include <QDir>
#include <QFile>
#include <QSaveFile>

namespace offroad {
namespace {
QByteArray readFile(const QString &path) {
    QFile f(path);
    if (!f.open(QFile::ReadOnly))
        throw Error(f.errorString());
    return f.readAll();
}
void writeFile(const QString &path, const QByteArray &data) {
    QSaveFile f(path);
    if (!f.open(QFile::WriteOnly) || f.write(data) != data.size() || !f.commit())
        throw Error(f.errorString());
}
} // namespace
QString installDesktop(const QString &dataHome, const QString &executable) {
    for (const auto &path : {dataHome, executable}) {
        if (!QDir::isAbsolutePath(path))
            throw Error("Le chemin d’installation doit être absolu.");
        for (auto c : QString("\"$%`\\\r\n"))
            if (path.contains(c))
                throw Error("Caractère non pris en charge dans le chemin du lanceur.");
    }
    QDir root(dataHome);
    auto launcher = root.filePath("applications/local.osmand.OffRoadQt.desktop");
    auto icon = root.filePath("icons/hicolor/scalable/apps/local.osmand.OffRoadQt.svg");
    if (QFileInfo::exists(launcher) && !readFile(launcher).split('\n').contains("X-OffRoad-Qt=true"))
        throw Error("Le lanceur préexistant a été conservé · " + launcher);
    auto image = readFile(":/offroad.svg");
    if (QFileInfo::exists(icon) && readFile(icon) != image)
        throw Error("Icône préexistante conservée · " + icon);
    if (!root.mkpath("applications") || !root.mkpath("icons/hicolor/scalable/apps"))
        throw Error("Création des dossiers d’applications impossible.");
    if (!QFileInfo::exists(icon))
        writeFile(icon, image);
    QByteArray text = "[Desktop Entry]\nType=Application\nName=OffRoad Qt — VTT et enduro\n"
                      "Comment=Préparer des parcours hors ligne et imprimer un roadbook\nExec=\"" +
                      executable.toUtf8() + "\" %f\nIcon=" + icon.toUtf8() +
                      "\nTerminal=false\nCategories=Utility;Maps;\n"
                      "Keywords=OsmAnd;OffRoad;Cartes;GPX;VTT;Enduro;Roadbook;\nX-OffRoad-Qt=true\n";
    writeFile(launcher, text);
    return launcher;
}
} // namespace offroad
