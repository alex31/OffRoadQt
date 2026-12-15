// SPDX-License-Identifier: GPL-3.0-or-later
#include "ignviewer.h"
#include "mapwidget.h"
#include "style.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QHBoxLayout>
#include <QLabel>
#include <QPointer>
#include <QSplitter>
#include <QUrlQuery>
#include <QVBoxLayout>
#ifdef OFFROAD_WEBENGINE
#include <QtWebEngineCore/QWebEnginePage>
#include <QtWebEngineCore/QWebEngineProfile>
#include <QtWebEngineCore/QWebEngineScript>
#include <QtWebEngineCore/QWebEngineSettings>
#include <QtWebEngineWidgets/QWebEngineView>
#endif

namespace offroad {
// Permalien public de l'explorateur, sans URL de tuile ni clé de diffusion.
// Seuls la couche, le centre et le zoom font partie de la requête.
QUrl ignLink(Geo center, int zoom, bool detailed, bool embedded) {
    if (!center.valid())
        throw Error("Centre de carte invalide.");
    QUrl url(embedded ? "https://cartes.gouv.fr/explorer-les-cartes/embed"
                      : "https://cartes.gouv.fr/explorer-les-cartes/");
    QUrlQuery q;
    q.addQueryItem("c", QString::number(center.lon, 'f', 6) + "," + QString::number(center.lat, 'f', 6));
    q.addQueryItem("z", QString::number(std::clamp(zoom, detailed ? 6 : 1, detailed ? 16 : 14)));
    const QString layer =
        detailed ? "GEOGRAPHICALGRIDSYSTEMS.MAPS.SCAN25TOUR" : "SCAN100_PYR-JPEG_WLD_WM_WMTS_3D";
    q.addQueryItem("l", layer + "$GEOPORTAIL:OGC:WMTS(1;1;1;0)");
    q.addQueryItem(embedded ? "permalinkShare" : "permalink", "yes");
    url.setQuery(q);
    return url;
}
namespace {
int level(const View &view, bool detailed) {
    return std::clamp(qRound(view.zoom), detailed ? 14 : 11, detailed ? 16 : 14);
}
void openOnline(const View &view, bool detailed) {
    QDesktopServices::openUrl(ignLink(unproject(view.center), level(view, detailed), detailed, false));
}
#ifdef OFFROAD_WEBENGINE

// Le GPX reste dans Qt. La carte officielle reste entièrement gérée par
// cartes.gouv.fr, avec ses contrôles, ses mentions et son chargement réseau.
class ReferenceTrace final : public QWidget {
  public:
    QPointer<MapWidget> source;
    View target;
    QRectF viewport;
    qreal scale = 1.;
    explicit ReferenceTrace(MapWidget &m, QWidget *parent) : QWidget(parent), source(&m) {
        setObjectName("referenceTrace");
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
        setFocusPolicy(Qt::NoFocus);
        hide();
        connect(&m, &MapWidget::referenceChanged, this, [this] { update(); });
    }
    void paintEvent(QPaintEvent *) override {
        if (!source || viewport.isEmpty())
            return;
        QPainter p(this);
        p.setClipRect(viewport);
        p.translate(viewport.topLeft());
        p.scale(scale, scale);
        p.setRenderHint(QPainter::Antialiasing);
        source->drawReference(p, target);
    }
};
class IgnViewer final : public QFrame {
    QPointer<MapWidget> map;
    QWebEngineProfile *profile;
    QWebEngineView *web = nullptr;
    ReferenceTrace *glass = nullptr;
    QComboBox *layers;
    QCheckBox *follow, *showTrace;
    QLabel *notes;
    QTimer settle, geometry;
    int serial = 0;
    bool requested = false;
    bool hasMap = false;
    bool resumeTrace = false;
    bool detailed() const { return layers->currentIndex() == 0; }
    void say(QString message) {
        notes->setText(message);
        notes->setToolTip(message);
    }
    void stopLink() {
        if (!requested)
            return;
        requested = false;
        ++serial;
        settle.stop();
        geometry.stop();
        glass->hide();
        follow->setChecked(false);
        resumeTrace = showTrace->isChecked();
        showTrace->setChecked(false);
        say("Consultation libre · Recentrer pour superposer la trace.");
    }
    bool eventFilter(QObject *obj, QEvent *e) override {
        // Un déplacement dans la page rompt la correspondance avec
        // OffRoad. Ne jamais présenter le GPX sur un fond déplacé.
        if (requested && (e->type() == QEvent::MouseButtonPress || e->type() == QEvent::Wheel ||
                          e->type() == QEvent::TouchBegin || e->type() == QEvent::KeyPress ||
                          e->type() == QEvent::NativeGesture)) {
            auto *target = qobject_cast<QWidget *>(obj);
            if (target && (target == web || web->isAncestorOf(target)))
                stopLink();
        }
        if (obj == web && e->type() == QEvent::Resize) {
            glass->setGeometry(web->rect());
            glass->hide();
            if (requested && hasMap)
                geometry.start(100);
        }
        return false;
    }
    void measure() {
        if (!hasMap || !requested || !showTrace->isChecked() || !web->isVisible())
            return;
        // La hauteur d'une éventuelle annonce varie selon la date et la
        // largeur de l'écran. Ne lire que le rectangle CSS du visualiseur
        // OpenLayers, sans toucher à ses données ni à la page affichée.
        static const QString css = QStringLiteral(
            "(()=>{const v=document.querySelector('.ol-viewport');if(!v)return [];"
            "const b=v.getBoundingClientRect();return [innerWidth,b.left,b.top,b.width,b.height]})()");
        QPointer<IgnViewer> self(this);
        web->page()->runJavaScript(
            css, QWebEngineScript::ApplicationWorld, [self, epoch = serial](QVariant result) {
                if (!self || !self->requested || self->serial != epoch || !self->showTrace->isChecked())
                    return;
                auto dims = result.toList();
                if (dims.size() != 5 || dims[0].toDouble() < 1 || dims[3].toDouble() < 100 ||
                    dims[4].toDouble() < 100) {
                    self->glass->hide();
                    self->geometry.start(1000);
                    return;
                }
                auto *g = self->glass;
                const auto old = g->viewport;
                g->setGeometry(self->web->rect());
                g->scale = self->web->width() / dims[0].toDouble();
                g->target.size = QSize(qRound(dims[3].toDouble()), qRound(dims[4].toDouble()));
                g->viewport = QRectF(dims[1].toDouble() * g->scale, dims[2].toDouble() * g->scale,
                                     dims[3].toDouble() * g->scale, dims[4].toDouble() * g->scale);
                if (!g->isVisible() || g->viewport != old) {
                    g->raise();
                    g->show();
                    g->update();
                }
                self->geometry.start(1400);
            });
    }
    void load(bool force = true) {
        if (!map)
            return;
        auto at = map->view();
        int zoom = level(at, detailed());
        if (!force && requested && zoom == glass->target.zoom && at.center == glass->target.center)
            return;
        ++serial;
        requested = true;
        hasMap = false;
        if (resumeTrace)
            showTrace->setChecked(true);
        resumeTrace = false;
        glass->hide();
        glass->target.center = at.center;
        glass->target.zoom = zoom;
        auto point = unproject(at.center);
        auto url = ignLink(point, zoom, detailed(), true);
        say("Chargement de cartes.gouv.fr…");
        web->setUrl(url);
    }
    void resizeEvent(QResizeEvent *e) override {
        QFrame::resizeEvent(e);
        if (web && glass)
            glass->setGeometry(web->rect());
    }

  public:
    explicit IgnViewer(MapWidget &owner, QSplitter *parent) : QFrame(parent), map(&owner) {
        setObjectName("ignViewer");
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowTitle("Cartes IGN · comparateur OffRoad");
        setMinimumWidth(495);
        auto *box = new QVBoxLayout(this);
        box->setContentsMargins(5, 5, 5, 3);
        box->setSpacing(5);
        auto *bar = new QHBoxLayout;
        layers = new QComboBox;
        layers->setObjectName("ignSeries");
        layers->setAccessibleName("Série IGN");
        layers->addItem("IGN · 1:25 000");
        layers->addItem("IGN · 1:100 000");
        bar->addWidget(layers);
        auto *reload =
            button("Recentrer", "locate", "action", "Reporter le centre de la carte OffRoad sur la vue IGN");
        reload->setObjectName("ignCenter");
        bar->addWidget(reload);
        follow = new QCheckBox("Suivre");
        follow->setObjectName("followOffRoad");
        follow->setToolTip("Envoyer le nouveau centre à cartes.gouv.fr après un déplacement dans OffRoad.");
        bar->addWidget(follow);
        showTrace = new QCheckBox("Trace");
        showTrace->setChecked(true);
        showTrace->setObjectName("overlayIgn");
        showTrace->setToolTip("Superposer la trace active depuis OffRoad. Le GPX n’est pas envoyé au site.");
        bar->addWidget(showTrace);
        bar->addStretch();
        auto *browser = button({}, "export", "tool", "Ouvrir cette zone dans le navigateur habituel");
        auto *close = button({}, "close", "tool", "Fermer la comparaison IGN");
        close->setObjectName("closeIgn");
        bar->addWidget(browser);
        bar->addWidget(close);
        box->addLayout(bar);
        profile = new QWebEngineProfile(this);
        profile->setHttpCacheType(QWebEngineProfile::MemoryHttpCache);
        web = new QWebEngineView(this);
        web->setObjectName("ignPublicViewer");
        web->setPage(new QWebEnginePage(profile, web));
        web->settings()->setAttribute(QWebEngineSettings::LocalContentCanAccessFileUrls, false);
        web->settings()->setAttribute(QWebEngineSettings::JavascriptCanOpenWindows, false);
        web->settings()->setAttribute(QWebEngineSettings::FullScreenSupportEnabled, false);
        web->setAcceptDrops(false);
        box->addWidget(web, 1);
        glass = new ReferenceTrace(owner, web);
        notes = label({}, 12, false, theme().muted);
        notes->setObjectName("ignStatus");
        notes->setWordWrap(true);
        box->addWidget(notes);
        qApp->installEventFilter(this);
        settle.setSingleShot(true);
        geometry.setSingleShot(true);
        connect(&geometry, &QTimer::timeout, this, &IgnViewer::measure);
        connect(&settle, &QTimer::timeout, this, [this] {
            if (isVisible() && follow->isChecked())
                load(false);
        });
        connect(&owner, &MapWidget::rendered, this, [this] {
            if (isVisible() && follow->isChecked())
                settle.start(850);
        });
        connect(web, &QWebEngineView::loadFinished, this, [this](bool ok) {
            if (!requested)
                return;
            hasMap = ok;
            if (ok) {
                say("Vue officielle en ligne · seul le centre, le zoom et la série sont transmis. GPX "
                    "local.");
                geometry.start(300);
            } else {
                glass->hide();
                say("Accès à cartes.gouv.fr interrompu. Vérifiez le réseau puis cliquez sur Recentrer.");
            }
        });
        connect(layers, &QComboBox::activated, this, [this] { load(); });
        connect(reload, &QPushButton::clicked, this, [this] { load(); });
        connect(follow, &QCheckBox::toggled, this, [this](bool on) {
            if (on)
                load(false);
        });
        connect(showTrace, &QCheckBox::toggled, this, [this](bool on) {
            if (!on)
                glass->hide();
            else if (!requested)
                load();
            else
                measure();
        });
        connect(browser, &QPushButton::clicked, this, [this] {
            if (map)
                openOnline(map->view(), detailed());
        });
        connect(close, &QPushButton::clicked, this, &QWidget::close);
        connect(&owner, &QObject::destroyed, this, &QWidget::close);
    }
    ~IgnViewer() override {
        qApp->removeEventFilter(this);
        ++serial;
        requested = false;
        delete web;
        delete profile;
    }
    void choose(bool detail) {
        layers->setCurrentIndex(detail ? 0 : 1);
        show();
        if (isWindow())
            raise();
        load();
    }
};
#endif
} // namespace
void openIgnViewer(MapWidget &map, bool detailed) {
    if (QGuiApplication::platformName() == "offscreen") {
        map.flash("La comparaison IGN nécessite une fenêtre interactive.");
        return;
    }
#ifdef OFFROAD_WEBENGINE
    {
        auto *root = map.window();
        auto *frame = root->findChild<QFrame *>("ignViewer");
        if (frame) {
            static_cast<IgnViewer *>(frame)->choose(detailed);
            return;
        }
        auto *split = map.parentWidget() ? qobject_cast<QSplitter *>(map.parentWidget()) : nullptr;
        bool aside = split && split->orientation() == Qt::Horizontal && split->width() >= 1480;
        auto *pane = new IgnViewer(map, aside ? split : nullptr);
        if (!aside) {
            pane->setParent(root, Qt::Window);
            pane->resize(std::min(1000, root->width() - 100), std::min(900, root->height() - 100));
        } else {
            auto native = std::max(850, int(split->width() * .51));
            split->addWidget(pane);
            split->setSizes({native, split->width() - native});
        }
        pane->choose(detailed);
        return;
    }
#endif
    openOnline(map.view(), detailed);
}
} // namespace offroad
