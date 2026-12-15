// SPDX-License-Identifier: GPL-3.0-or-later
#include "terrainmanager.h"
#include "style.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QLineEdit>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProgressDialog>
#include <QSpinBox>
#include <QStorageInfo>
#include <QTimer>
#include <QtConcurrentRun>

namespace offroad {
namespace {
bool pause(int ms, const Stop &stop) {
    QElapsedTimer time;
    time.start();
    while (time.elapsed() < ms) {
        if (stop && stop())
            return false;
        QThread::msleep(40);
    }
    return true;
}
QByteArray fetch(QNetworkAccessManager &network, TerrainTile key, const Stop &stop) {
    for (int attempt = 0;; ++attempt) {
        if (stop && stop())
            return {};
        QNetworkRequest req(key.url());
        req.setTransferTimeout(45000);
        req.setRawHeader("User-Agent", "OffRoadQt/0.5 (relief hors ligne)");
        QEventLoop loop;
        auto *reply = network.get(req);
        reply->setReadBufferSize(256 * 1024);
        QByteArray data;
        bool overflow = false;
        auto collect = [&] {
            data += reply->readAll();
            if (data.size() > key.bytes()) {
                overflow = true;
                reply->abort();
            }
        };
        QTimer poll;
        QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
            if (stop && stop())
                reply->abort();
        });
        poll.start(80);
        QObject::connect(reply, &QNetworkReply::readyRead, &loop, collect);
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        if (!reply->isFinished())
            loop.exec();
        if (reply->bytesAvailable())
            collect();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const bool ok = reply->error() == QNetworkReply::NoError;
        auto why = reply->errorString();
        auto mime = reply->header(QNetworkRequest::ContentTypeHeader).toString();
        reply->deleteLater();
        if (stop && stop())
            return {};
        if (overflow)
            throw Error("La taille reçue dépasse celle de la dalle attendue.");
        if (ok && status == 200) {
            if (data.size() != key.bytes() || !mime.startsWith("image/x-bil", Qt::CaseInsensitive))
                throw Error("Le service IGN n’a pas renvoyé la grille demandée.");
            return data;
        }
        if (attempt >= 2 || !(status == 429 || status >= 500 || status == 0))
            throw Error("Téléchargement IGN · " + why);
        if (!pause(1000 * (attempt + 1), stop))
            return {};
    }
}
} // namespace
DownloadReport downloadTerrain(const QString &dir, const std::vector<TerrainTile> &tiles, bool refresh,
                               const Stop &stop, const std::function<void(int)> &progress) {
    DownloadReport report;
    try {
        QNetworkAccessManager network;
        QElapsedTimer time;
        int n = 0;
        for (auto key : tiles) {
            if (stop && stop()) {
                report.canceled = true;
                break;
            }
            if (!refresh && hasTerrain(dir, key))
                ++report.existing;
            else {
                // Les requêtes par emprise portent uniquement sur les dalles
                // choisies. Aucun GPX, nom de fichier ou repère n'est envoyé.
                if (time.isValid() && time.elapsed() < 300 && !pause(300 - int(time.elapsed()), stop)) {
                    report.canceled = true;
                    break;
                }
                time.start();
                auto bytes = fetch(network, key, stop);
                if (stop && stop()) {
                    report.canceled = true;
                    break;
                }
                saveTerrain(dir, key, bytes);
                ++report.added;
            }
            if (progress)
                progress(++n);
        }
    } catch (const std::exception &e) {
        report.error = QString::fromUtf8(e.what());
    }
    return report;
}
ReliefSettings reliefDialog(QWidget *owner, const QString &dir, const Track *track, Bounds view,
                            const Ranges &selection) {
    QDialog d(owner);
    d.setObjectName("terrainDialog");
    d.setWindowTitle("Relief hors ligne · IGN");
    d.setMinimumWidth(652);
    const auto &c = theme();
    d.setStyleSheet(
        QString("QDialog{background:%1;} QComboBox,QSpinBox,QLineEdit{color:%2;background:%3;border:1px "
                "solid %4;border-radius:6px;padding:7px;} QCheckBox{color:%2;}")
            .arg(c.bg, c.text, c.low, c.edge));
    auto *layout = new QVBoxLayout(&d);
    layout->setContentsMargins(23, 20, 23, 20);
    layout->setSpacing(13);
    auto note = [&](QString text, QString color = QString()) {
        auto *l = label(text, 13, false, color.isEmpty() ? c.muted : color);
        l->setWordWrap(true);
        layout->addWidget(l);
        return l;
    };
    layout->addWidget(label("Relief hors ligne", 21, true));
    note("Modèle numérique de terrain IGN RGE ALTI · France métropolitaine. La grille de terrain fonctionne "
         "aussi hors des voies cartographiées.");
    auto *form = new QFormLayout;
    form->setSpacing(10);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    layout->addLayout(form);
    auto *area = new QComboBox;
    area->setObjectName("terrainArea");
    if (track && !selection.empty())
        area->addItem(selection.size() == 1 ? QString("Plage sélectionnée")
                                            : QString("Sélection · %1 plages").arg(selection.size()),
                      2);
    if (track)
        area->addItem("Couloir de toute la trace", 1);
    area->addItem("Carte visible", 0);
    form->addRow(label("Zone"), area);
    auto *resolution = new QComboBox;
    resolution->setObjectName("terrainResolution");
    resolution->addItem("1 m · détaillé", 1);
    resolution->addItem("5 m · volume réduit", 5);
    form->addRow(label("Pas demandé"), resolution);
    auto *margin = new QSpinBox;
    margin->setObjectName("terrainMargin");
    margin->setRange(0, 2000);
    margin->setSingleStep(100);
    margin->setValue(100);
    margin->setSuffix(" m");
    form->addRow(label("De chaque côté"), margin);
    auto *where = new QLineEdit(dir);
    where->setObjectName("terrainDirectory");
    where->setReadOnly(true);
    area->setMinimumHeight(38);
    resolution->setMinimumHeight(38);
    where->setMinimumHeight(38);
    where->setCursorPosition(0);
    margin->setMinimumHeight(36);
    auto *choose = button("Dossier…", "open", "outline");
    auto *row = new QHBoxLayout;
    row->addWidget(where, 1);
    row->addWidget(choose);
    form->addRow(label("Dalles locales"), row);
    auto *refresh = new QCheckBox("Remplacer aussi les dalles déjà présentes");
    layout->addWidget(refresh);
    auto *count = note({}, c.brand);
    count->setObjectName("terrainSize");
    auto *get = button(" Télécharger", "map", "primary");
    get->setObjectName("getTerrain");
    layout->addWidget(get);
    auto *result = note("");
    result->setObjectName("terrainProgress");
    result->hide();
    note("Les emprises des dalles demandées sont transmises à la Géoplateforme. Les points du fichier ne "
         "sont pas envoyés. Le pas de la grille n’est pas une garantie de précision verticale.");
    layout->addWidget(label("Altitudes dans la copie GPX", 16, true));
    auto *replace = new QCheckBox("Remplacer aussi les altitudes déjà renseignées");
    replace->setObjectName("terrainReplace");
    layout->addWidget(replace);
    auto *only = new QCheckBox("Limiter le report à la sélection");
    only->setObjectName("terrainSelection");
    only->setVisible(!selection.empty());
    only->setChecked(!selection.empty());
    layout->addWidget(only);
    const bool mayWrite = track && !track->empty();
    replace->setEnabled(mayWrite);
    auto *help = note(mayWrite ? "Seuls les points couverts par le MNT seront concernés. Les coordonnées "
                                 "restent identiques. Vérifiez le profil avant validation."
                               : "Ouvrez une trace avec des points de piste pour inscrire les altitudes.");
    help->setObjectName("terrainHelp");
    auto *bottom = new QHBoxLayout;
    bottom->addStretch();
    auto *close = button("Fermer", {}, "outline");
    close->setObjectName("terrainClose");
    auto *preview = button(" Prévisualiser le report", "mountain", "primary");
    preview->setObjectName("terrainApply");
    preview->setEnabled(mayWrite);
    bottom->addWidget(close);
    bottom->addWidget(preview);
    layout->addLayout(bottom);
    QObject::connect(close, &QPushButton::clicked, &d, &QDialog::reject);
    QObject::connect(preview, &QPushButton::clicked, &d, &QDialog::accept);
    std::vector<TerrainTile> tiles;
    auto update = [&] {
        int scope = area->currentData().toInt(), step = resolution->currentData().toInt();
        margin->setEnabled(scope != 0);
        where->setToolTip(where->text());
        try {
            tiles = scope == 0
                        ? terrainForArea(view, step)
                        : terrainForTrack(*track, scope == 2 ? selection : Ranges{}, step, margin->value());
            QDir folder(where->text());
            int local = 0;
            for (auto key : tiles)
                if (folder.exists(key.name()))
                    ++local;
            qint64 bytes =
                (qint64(tiles.size()) - (refresh->isChecked() ? 0 : local)) * tiles.front().bytes();
            count->setText(
                QString("Dalles de 1 km² · %1 au total · %2 en local · environ %3 Mio à télécharger")
                    .arg(tiles.size())
                    .arg(local)
                    .arg(decimal(double(bytes) / 1048576.)));
            get->setEnabled(true);
            get->setText(bytes ? " Télécharger" : " Vérifier les dalles locales");
        } catch (const std::exception &e) {
            tiles.clear();
            count->setText(QString::fromUtf8(e.what()));
            get->setEnabled(false);
        }
    };
    QObject::connect(choose, &QPushButton::clicked, &d, [&] {
        auto base = QFileDialog::getExistingDirectory(&d, "Dossier de relief", where->text());
        if (!base.isEmpty()) {
            where->setText(base);
            update();
        }
    });
    QObject::connect(resolution, &QComboBox::currentIndexChanged, &d, update);
    QObject::connect(area, &QComboBox::currentIndexChanged, &d, update);
    QObject::connect(margin, &QSpinBox::valueChanged, &d, update);
    QObject::connect(refresh, &QCheckBox::toggled, &d, update);
    QObject::connect(get, &QPushButton::clicked, &d, [&] {
        if (tiles.empty())
            return;
        QProgressDialog task("Vérification et téléchargement des dalles IGN…", "Annuler", 0,
                             int(tiles.size()), &d);
        task.setWindowTitle("Relief hors ligne");
        task.setObjectName("terrainDownload");
        task.setAutoClose(false);
        task.setAutoReset(false);
        task.setMinimumDuration(0);
        task.setMinimumWidth(450);
        std::atomic_bool canceled = false;
        std::atomic_int done = 0;
        QFutureWatcher<DownloadReport> watcher;
        QTimer timer;
        QObject::connect(&timer, &QTimer::timeout, &task, [&] {
            task.setValue(done.load());
            task.setLabelText(
                QString("Relief IGN · %1 sur %2 dalles prêtes").arg(done.load()).arg(tiles.size()));
        });
        QObject::connect(&watcher, &QFutureWatcher<DownloadReport>::finished, &task, &QDialog::accept);
        timer.start(100);
        watcher.setFuture(QtConcurrent::run([&, directory = where->text(), force = refresh->isChecked()] {
            return downloadTerrain(
                directory, tiles, force, [&] { return canceled.load(); }, [&](int n) { done = n; });
        }));
        if (task.exec() != QDialog::Accepted)
            canceled = true;
        timer.stop();
        auto r = watcher.result();
        QString text = QString("Téléchargées · %1     Déjà disponibles · %2").arg(r.added).arg(r.existing);
        if (canceled || r.canceled)
            text += " Interrompu. Les dalles terminées sont conservées.";
        if (!r.error.isEmpty())
            text += " " + r.error + " Relancez pour reprendre.";
        result->setText(text);
        result->show();
        update();
    });
    update();
    auto outcome = d.exec();
    return {where->text(), outcome == QDialog::Accepted, replace->isChecked(),
            only->isChecked() ? selection : Ranges{}};
}
} // namespace offroad
