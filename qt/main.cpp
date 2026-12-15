// SPDX-License-Identifier: GPL-3.0-or-later
#include "adaptation.h"
#include "basemenu.h"
#include "circuit.h"
#include "desktop.h"
#include "mapdisplay.h"
#include "planner.h"
#include "project.h"
#include "roadbook.h"
#include "style.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLibraryInfo>
#include <QStandardPaths>
#include <QTextStream>
#include <QTranslator>

using namespace offroad;
namespace {
void printInfo(const Track &t, const QJsonObject &conversion = {}) {
    QJsonObject data{{"mode", t.mode},
                     {"distance", t.length()},
                     {"montee", t.up},
                     {"descente", t.down},
                     {"secondes", t.seconds},
                     {"gues", t.fords},
                     {"points", int(t.points.size())},
                     {"segments", int(t.sections.size())},
                     {"reperes", int(t.cues.size())},
                     {"pistes", t.tracks},
                     {"sentiers", t.trails},
                     {"non_revetu", t.dirt},
                     {"revetu", t.paved},
                     {"acces_moto_a_verifier", t.uncertain},
                     {"avertissement", t.warning()}};
    QJsonArray offsets;
    for (double d : t.offsets)
        offsets << d;
    data["ecarts"] = offsets;
    if (!conversion.isEmpty())
        data["adaptation"] = conversion;
    QTextStream(stdout) << QJsonDocument(data).toJson(QJsonDocument::Compact) << "\n";
}
int capture(Planner &w, const QString &path) {
    QTimer watchdog;
    QObject::connect(&watchdog, &QTimer::timeout, &w, [] {
        qCritical("Délai de rendu dépassé.");
        QCoreApplication::exit(2);
    });
    watchdog.setSingleShot(true);
    watchdog.start(60000);
    QTimer timer;
    timer.setInterval(65);
    QObject::connect(&timer, &QTimer::timeout, &w, [&] {
        if (w.calculating() || !w.canvas()->ready() || !w.profileReady())
            return;
        auto error = w.lastError();
        if (error.isEmpty())
            error = w.canvas()->lastImage().error;
        if (!error.isEmpty()) {
            QTextStream(stderr) << error << "\n";
            QCoreApplication::exit(2);
            return;
        }
        QFile file(path);
        if (!file.open(QFile::WriteOnly | QFile::NewOnly) || !w.grab().save(&file, "PNG")) {
            QTextStream(stderr) << "Impossible de créer " << path << " · " << file.errorString() << "\n";
            QCoreApplication::exit(2);
            return;
        }
        QCoreApplication::exit(0);
    });
    timer.start();
    return QCoreApplication::exec();
}
} // namespace

int main(int argc, char **argv) {
    for (int i = 1; i < argc; ++i) {
        QByteArrayView arg(argv[i]);
        if (arg == "--ajouter-fond" || arg.startsWith("--ajouter-fond=") || arg == "--installer" ||
            arg == "--help-all" || arg == "--help" || arg == "-h" || arg == "-v" || arg == "--version" ||
            arg == "--capture" || arg == "--gpx" || arg == "--pdf" || arg == "--info" ||
            arg.startsWith("--capture=") || arg.startsWith("--gpx=") || arg.startsWith("--pdf="))
            qputenv("QT_QPA_PLATFORM", "offscreen");
    }
    QSurfaceFormat::setDefaultFormat(mapFormat());
    if (qgetenv("QT_QPA_PLATFORM") != "offscreen")
        QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    QApplication app(argc, argv);
    QTranslator french;
    if (french.load("qtbase_fr", QLibraryInfo::path(QLibraryInfo::TranslationsPath)))
        app.installTranslator(&french);
    app.setApplicationName("OffRoadQt");
    app.setApplicationDisplayName("OffRoad");
    app.setApplicationVersion(OFFROAD_VERSION);
    app.setDesktopFileName("local.osmand.OffRoadQt");
    QCommandLineParser parser;
    parser.setApplicationDescription("OffRoad Qt · carte et calcul d’itinéraires OBF hors ligne en C++");
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOptions(
        {{{"p", "profil"},
          "vtt, moto (alias enduro), rando, bicycle, motorcycle, car, pedestrian ou truck.",
          "nom",
          "vtt"},
         {"fond",
          "Fond local pour la fenêtre ou la capture · osm, dossier CartoExploreur, fichier .iso.bz2, .iso, "
          ".byo ou .img.",
          "source"},
         {"ajouter-fond",
          "Enregistrer un fond local dans le menu sans changer le fond actif. Option répétable.", "source"},
         {"installer", "Ajouter un lanceur KDE pour cet exécutable sans modifier les associations GPX."},
         {"boucle", "Relier les étapes et revenir au départ sans reprendre de tronçon."},
         {"sans-gues", "Éviter les gués."},
         {"adapter", "Recalculer la trace entière pour le profil choisi. De 0,5 (longueur) à 2 (forme).",
          "valeur"},
         {"portion", "Recalculer une portion du GPX entre deux distances en kilomètres.", "km1:km2"},
         {"passage", "Passage à imposer dans la portion, option répétable.", "latitude,longitude"},
         {"option",
          "Évitement · avoid_fords, avoid_motorway, avoid_toll, avoid_ferries, avoid_unpaved, avoid_stairs.",
          "clé"},
         {"carte", "Utiliser uniquement ce fichier OBF, option répétable.", "fichier"},
         {"dossier", "Lire les fichiers OBF de ce dossier.", "dossier"},
         {"gpx", "Écrire un nouveau GPX sans ouverture de la fenêtre.", "fichier"},
         {"pdf", "Écrire un nouveau roadbook PDF sans ouverture de la fenêtre.", "fichier"},
         {"info", "Écrire les mesures du trajet en JSON, en mètres et secondes."},
         {"capture", "Enregistrer la fenêtre au format PNG en mode hors écran.", "fichier"},
         {"taille", "Dimensions pour la capture.", "largeurxhauteur", "1440x920"},
         {"position", "Vue de départ.", "latitude,longitude,zoom"}});
    parser.addPositionalArgument(
        "trajet", "Un projet .orqt, un ou plusieurs GPX, ou au moins deux couples latitude,longitude.",
        "[projet.orqt | fichier.gpx … | LAT,LON LAT,LON …]");
    parser.process(app);
    try {
        if (parser.isSet("ajouter-fond")) {
            const auto used = parser.optionNames();
            if (!parser.positionalArguments().isEmpty() ||
                std::any_of(used.cbegin(), used.cend(),
                            [](const QString &name) { return name != "ajouter-fond"; }))
                throw Error("Utilisez --ajouter-fond seul, une fois pour chaque source.");
            QList<LocalMapPtr> files;
            for (auto &path : parser.values("ajouter-fond"))
                files << openLocalMap(path);
            BaseMapMenu::registerFiles(files);
            for (auto &source : files)
                QTextStream(stdout) << source->title << " · " << source->description << "\n";
            return 0;
        }
        if (parser.isSet("installer")) {
            if (parser.optionNames().size() != 1 || !parser.positionalArguments().isEmpty())
                throw Error("Utilisez --installer seul.");
            auto path = installDesktop(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation),
                                       app.applicationFilePath());
            QTextStream(stdout) << "Lanceur enregistré · " << path << "\n";
            return 0;
        }
        bool batch = parser.isSet("gpx") || parser.isSet("pdf") || parser.isSet("info");
        bool shot = parser.isSet("capture");
        bool gui = !batch || shot;
        if (!gui && parser.isSet("fond"))
            throw Error("Le fond s'applique à la fenêtre et à --capture.");
        if (gui && !shot)
            if (auto issue = checkOpenGL(); !issue.isEmpty())
                return graphicsError(issue);
        auto args = parser.positionalArguments();
        std::optional<Track> loaded;
        Plan plan;
        auto &o = plan.options;
        o.mode = parser.value("profil");
        if (o.mode == "moto")
            o.mode = "enduro";
        if (!modes.contains(o.mode))
            throw Error("Profil inconnu · " + o.mode);
        plan.loop = parser.isSet("boucle");
        o.avoidFords = parser.isSet("sans-gues");
        for (auto &key : parser.values("option")) {
            if (key == "avoid_fords" || key == "avoid_ice_roads_fords")
                o.avoidFords = true;
            else if (key == "avoid_toll")
                o.avoidTolls = true;
            else if (key == "avoid_motorway")
                o.avoidMotorways = true;
            else if (key == "avoid_stairs")
                o.avoidStairs = true;
            else if (key == "avoid_ferries")
                o.avoidFerries = true;
            else if (key == "avoid_unpaved" && o.mode != "vtt" && o.mode != "enduro")
                o.avoidUnpaved = true;
            else
                throw Error("Option inconnue ou incompatible · " + key);
        }
        bool project = args.size() == 1 && isProject(args[0]);
        bool several = args.size() > 1 &&
                       std::all_of(args.cbegin(), args.cend(), [](const auto &s) { return isGpxFile(s); });
        if (project || several) {
            if (batch || parser.isSet("portion") || parser.isSet("passage"))
                throw Error("Ouvrez ces fichiers dans la fenêtre sans option de calcul.");
        } else if (args.size() == 1 && isGpxFile(args[0])) {
            QFile f(args.front());
            if (!f.open(QFile::ReadOnly))
                throw Error(f.errorString());
            loaded = importGpx(f.read(32 * 1024 * 1024 + 1));
        } else {
            for (auto &s : args) {
                auto p = parseCoord(s);
                if (!p)
                    throw Error("Coordonnées incorrectes · " + s);
                plan.points.push_back({*p, {}});
            }
            if (plan.points.size() == 1 || (batch && plan.points.empty()))
                throw Error("Départ et arrivée requis.");
        }
        std::optional<double> fidelity;
        if (parser.isSet("adapter")) {
            bool valid = false;
            double level = parser.value("adapter").replace(',', '.').toDouble(&valid);
            if (!loaded || !batch || plan.loop || parser.isSet("portion") || parser.isSet("passage"))
                throw Error("Utilisez --adapter avec un seul GPX et --info, --gpx ou --pdf, sans --portion, "
                            "--passage ou --boucle.");
            if (!valid || !std::isfinite(level) || level < .5 || level > 2.)
                throw Error("Respect de la forme hors limites · choisissez une valeur entre 0,5 et 2.");
            fidelity = level;
            if (!parser.isSet("profil") && modes.contains(loaded->mode))
                o.mode = loaded->mode;
        }
        std::optional<Portion> range;
        if (parser.isSet("portion")) {
            if (!loaded || plan.loop)
                throw Error("L’option --portion exige une trace GPX, sans --boucle.");
            auto parts = parser.value("portion").replace(',', '.').split(':');
            bool a = false, b = false;
            double first = parts.value(0).toDouble(&a), last = parts.value(1).toDouble(&b);
            if (parts.size() != 2 || !a || !b)
                throw Error("Format attendu pour --portion · 1.76:4.12");
            range = distanceRange(*loaded, first * 1000., last * 1000.);
            for (auto &value : parser.values("passage")) {
                auto p = parseCoord(value);
                if (!p)
                    throw Error("Passage incorrect · " + value);
                range->via.push_back(*p);
            }
            if (!parser.isSet("profil") && modes.contains(loaded->mode))
                o.mode = loaded->mode;
        } else if (parser.isSet("passage"))
            throw Error("Utilisez --passage avec --portion.");
        // Un calcul en ligne de commande utilise les mêmes choix que la fenêtre.
        QSettings settings(QSettings::IniFormat, QSettings::UserScope, "OffRoadQt", "planner");
        o.paths = TrailRules::load(settings.value("chemins/" + o.mode).toStringList());
        QStringList files = parser.values("carte");
        if (files.isEmpty() && (!loaded || gui || range || fidelity)) {
            auto dir = parser.value("dossier");
            if (dir.isEmpty())
                dir = settings.value("directory").toString();
            files = Atlas::defaultFiles(dir);
        }
        auto maps = std::make_shared<const Atlas>(files);
        if (!maps->warnings.isEmpty()) {
            if (batch || parser.isSet("carte"))
                throw Error(maps->warnings.join("\n"));
            QTextStream(stderr) << maps->warnings.join("\n") << "\n";
        }
        if (batch) {
            QJsonObject conversion;
            if (fidelity) {
                auto variants = adaptTrack(maps, *loaded, o);
                const auto &v = variants.choices.at(variants.best(*fidelity));
                conversion = {{"respect_forme", *fidelity},
                              {"distance_initiale", loaded->length()},
                              {"ecart_forme_m", v.shapeError},
                              {"ecart_max_projection_m", v.maxOffset},
                              {"ecart_max_depart_m", v.startOffset},
                              {"ecart_max_arrivee_m", v.endOffset},
                              {"raccord_alternatif", v.alternateJoins},
                              {"propositions", int(variants.choices.size())},
                              {"boucles_sans_reprise", variants.circuits},
                              {"profil", modeLabel(o.mode)}};
                loaded = *v.track;
            } else if (range) {
                loaded = reroute(*maps, *loaded, *range, o).updated;
                range.reset();
            } else if (!loaded)
                loaded =
                    plan.loop ? routeLoop(maps, plan.coordinates(), o) : route(*maps, plan.coordinates(), o);
            if (parser.isSet("gpx"))
                saveGpx(parser.value("gpx"), *loaded);
            if (parser.isSet("pdf"))
                savePdf(parser.value("pdf"), *loaded);
            if (parser.isSet("info"))
                printInfo(*loaded, conversion);
            else
                QTextStream(stdout) << modeLabel(loaded->mode) << " · " << km(loaded->length()) << " · "
                                    << loaded->points.size() << " points\n";
            if (!loaded->warning().isEmpty())
                QTextStream(stderr) << loaded->warning() << "\n";
        }
        if (!gui)
            return 0;
        applyStyle();
        Planner w(maps, !shot, true, parser.value("dossier"));
        if (parser.isSet("fond")) {
            auto name = parser.value("fond");
            w.useBaseMap(name == "osm" ? LocalMapPtr{} : openLocalMap(name));
        }
        if (shot) {
            auto dim = parser.value("taille").split('x');
            if (dim.size() != 2 || dim[0].toInt() < 900 || dim[0].toInt() > 4096 || dim[1].toInt() < 600 ||
                dim[1].toInt() > 2400)
                throw Error("Dimensions attendues entre 900x600 et 4096x2400.");
            w.resize(dim[0].toInt(), dim[1].toInt());
        }
        w.show();
        if (project)
            w.openProjectFile(args[0]);
        else if (several)
            w.openFiles(args, true);
        else if (loaded)
            w.openTrack(std::move(*loaded), args.size() == 1 ? args[0] : QString());
        else if (!plan.points.empty() || parser.isSet("profil") || o != Options{}) {
            w.setPlan(plan);
            if (plan.points.size() >= 2)
                w.calculate();
        }
        if (range) {
            if (!parser.isSet("position"))
                QObject::connect(&w, &Planner::calculated, w.canvas(), &MapWidget::fitPortion,
                                 Qt::SingleShotConnection);
            w.previewRange(*range, o);
        }
        if (parser.isSet("position")) {
            QString pos = parser.value("position");
            auto point = parseCoord(pos.section(',', 0, 1));
            bool ok;
            auto zoom = pos.section(',', 2, 2).toDouble(&ok);
            if (!ok || !point || zoom < 3 || zoom > 19)
                throw Error("Vue incorrecte.");
            w.canvas()->locate(*point, zoom);
        }
        if (shot)
            return capture(w, parser.value("capture"));
        return app.exec();
    } catch (const std::exception &e) {
        QTextStream(stderr) << "OffRoad Qt · " << e.what() << "\n";
        return 1;
    }
}
