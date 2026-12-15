// SPDX-License-Identifier: GPL-3.0-or-later
#include "topoaccess.h"
#include "style.h"
#include <QCheckBox>
#include <QDesktopServices>
#include <QDialog>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QSettings>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#ifdef OFFROAD_KEYCHAIN
#include <QEventLoop>
#include <QProgressDialog>
#include <qt6keychain/keychain.h>
#endif

namespace offroad {
namespace {
constexpr auto hint = "tracestrack/trousseau";
#ifdef OFFROAD_KEYCHAIN
// Seul un indicateur est conservé dans planner.ini. Aucun repli en clair.
QKeychain::Error run(QWidget *owner, QKeychain::Job &job) {
    QProgressDialog wait("Accès au trousseau du bureau…", {}, 0, 0, owner);
    wait.setWindowTitle("Tracestrack");
    wait.setWindowModality(Qt::WindowModal);
    wait.setCancelButton(nullptr);
    wait.setMinimumDuration(350);
    wait.setValue(0);
    QEventLoop loop;
    job.setKey("tracestrack");
    job.setAutoDelete(false);
    job.setInsecureFallback(false);
    QObject::connect(&job, &QKeychain::Job::finished, &loop, &QEventLoop::quit, Qt::QueuedConnection);
    job.start();
    loop.exec();
    return job.error();
}
#endif
bool valid(const QString &key) {
    return !key.isEmpty() && key.size() <= 512 && std::all_of(key.cbegin(), key.cend(), [](QChar c) {
        return c.unicode() >= 33 && c.unicode() <= 126;
    });
}
} // namespace

TopoAccess::Result TopoAccess::request(QWidget *owner, bool persistent, bool configure) {
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, "OffRoadQt", "planner");
    bool saved = persistent && settings.value(hint, false).toBool();
    QString info;
    if (!configure && !rejected) {
        if (!session.isEmpty())
            return Open;
#ifdef OFFROAD_KEYCHAIN
        if (saved) {
            QKeychain::ReadPasswordJob job("OffRoadQt");
            if (run(owner, job) == QKeychain::NoError && valid(job.textData())) {
                session = job.textData();
                return Open;
            }
            info = "La clé enregistrée dans le trousseau est indisponible.";
        }
#endif
        auto fromEnv = qEnvironmentVariable("OFFROAD_TRACESTRACK_KEY").trimmed();
        if (valid(fromEnv)) {
            session = fromEnv;
            return Open;
        }
    }
    if (rejected)
        info = "Clé refusée. Vérifiez la clé et l’accès aux cartes raster dans la console Tracestrack.";
    QDialog d(owner);
    d.setObjectName("topoConfig");
    d.setWindowTitle("OSM Topographique · Tracestrack");
    d.setMinimumWidth(540);
    auto *layout = new QVBoxLayout(&d);
    layout->setContentsMargins(23, 20, 23, 20);
    layout->setSpacing(12);
    auto note = [&](QString text, QString color) {
        auto *l = label(text, 14, false, color);
        l->setWordWrap(true);
        l->setMinimumWidth(495);
        layout->addWidget(l);
        return l;
    };
    layout->addWidget(label("OSM Topographique", 21, true));
    note("Ombrage et courbes de niveau en ligne. Tracestrack reçoit les numéros des tuiles visibles, qui "
         "situent la zone consultée. Le GPX reste sur ce poste.",
         theme().text);
    auto *link = button("Obtenir une clé sur Tracestrack…", "world", "outline");
    link->setObjectName("topoConsole");
    link->setAutoDefault(false);
    layout->addWidget(link, 0, Qt::AlignLeft);
    note("Dans la console, gardez Raster Map coché et laissez Referers vide. Pour limiter la clé à ce type "
         "d’application, vous pouvez saisir OffRoadQt/ dans User Agents.",
         theme().muted);
    auto *field = new QLineEdit;
    field->setObjectName("topoKey");
    field->setEchoMode(QLineEdit::Password);
    field->setInputMethodHints(Qt::ImhHiddenText | Qt::ImhSensitiveData | Qt::ImhNoPredictiveText);
    field->setPlaceholderText(saved || !session.isEmpty() ? "Nouvelle clé API Tracestrack"
                                                          : "Clé API Tracestrack");
    field->setMinimumHeight(38);
    layout->addWidget(field);
#ifdef OFFROAD_KEYCHAIN
    auto *keep = new QCheckBox("Mémoriser dans le trousseau du bureau", &d);
    keep->setObjectName("topoRemember");
    keep->setChecked(saved);
    keep->setVisible(persistent);
    layout->addWidget(keep);
#else
    note("La clé sera utilisée uniquement pendant cette session.", theme().muted);
#endif
    auto *status = note(info, theme().caution);
    status->setObjectName("topoInfo");
    status->setVisible(!info.isEmpty());
    auto error = [&](QString text) {
        status->setText(text);
        status->show();
    };
    QObject::connect(link, &QPushButton::clicked, &d, [&] {
        if (!QDesktopServices::openUrl(QUrl("https://console.tracestrack.com/")))
            error("Ouvrez https://console.tracestrack.com/ dans votre navigateur.");
    });
    auto *buttons = new QHBoxLayout;
    auto *remove = button("Oublier la clé", "trash", "plain");
    remove->setAutoDefault(false);
    remove->setObjectName("topoForget");
    if (!saved && session.isEmpty())
        remove->hide();
    auto *cancel = button("Annuler", {}, "outline");
    auto *apply = button("Afficher", "map", "primary");
    apply->setObjectName("topoApply");
    apply->setEnabled(false);
    apply->setDefault(true);
    buttons->addWidget(remove);
    buttons->addStretch();
    buttons->addWidget(cancel);
    buttons->addWidget(apply);
    layout->addLayout(buttons);
    QObject::connect(field, &QLineEdit::textChanged, &d,
                     [&] { apply->setEnabled(valid(field->text().trimmed())); });
    QObject::connect(cancel, &QPushButton::clicked, &d, &QDialog::reject);
    Result result = Cancel;
    auto clearSaved = [&] {
        if (!saved)
            return true;
#ifdef OFFROAD_KEYCHAIN
        QKeychain::DeletePasswordJob job("OffRoadQt");
        auto state = run(&d, job);
        if (state == QKeychain::NoError || state == QKeychain::EntryNotFound) {
            settings.remove(hint);
            saved = false;
            return true;
        }
        error("Impossible d’effacer la clé du trousseau. Vérifiez son déverrouillage.");
#else
        error("La gestion du trousseau nécessite QtKeychain.");
#endif
        return false;
    };
    QObject::connect(remove, &QPushButton::clicked, &d, [&] {
        if (!clearSaved())
            return;
        session.clear();
        rejected = false;
        result = Forget;
        d.accept();
    });
    QObject::connect(apply, &QPushButton::clicked, &d, [&] {
        auto value = field->text().trimmed();
        if (!valid(value))
            return;
#ifdef OFFROAD_KEYCHAIN
        if (persistent && keep->isChecked()) {
            QKeychain::WritePasswordJob job("OffRoadQt");
            job.setTextData(value);
            if (run(&d, job) != QKeychain::NoError) {
                error("Le trousseau est indisponible. Déverrouillez-le ou décochez la mémorisation pour "
                      "utiliser la clé temporairement.");
                return;
            }
            settings.setValue(hint, true);
        }
#endif
        session = std::move(value);
        rejected = false;
        result = Open;
        d.accept();
    });
    field->setFocus();
    d.exec();
    return result;
}
} // namespace offroad
