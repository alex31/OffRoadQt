// SPDX-License-Identifier: GPL-3.0-or-later
#include "planner.h"
#include "style.h"
#include "tracepanel.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QTabBar>

namespace offroad {
namespace {
struct Form : QDialog {
    QVBoxLayout *box;
    QFormLayout *fields;
    QPushButton *ok;
    explicit Form(QWidget *owner, const QString &id, const QString &title, QString action = "Appliquer")
        : QDialog(owner) {
        setObjectName(id);
        setWindowTitle(title);
        setMinimumWidth(420);
        const auto &c = theme();
        setStyleSheet(
            QString("QDialog{background:%1;} QCheckBox{color:%2;} QDoubleSpinBox,QComboBox,QPlainTextEdit "
                    "{background:%3;color:%2;border:1px solid %4;border-radius:6px;padding:5px;}")
                .arg(c.bg, c.text, c.low, c.edge));
        box = new QVBoxLayout(this);
        box->setContentsMargins(20, 18, 20, 16);
        box->setSpacing(13);
        box->addWidget(label(title, 19, true));
        fields = new QFormLayout;
        fields->setVerticalSpacing(9);
        fields->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        box->addLayout(fields);
        auto *buttons = new QHBoxLayout;
        auto *cancel = button("Annuler", "", "outline");
        cancel->setAutoDefault(false);
        ok = button(action, "check", "primary");
        ok->setObjectName("traceDialogApply");
        ok->setDefault(true);
        buttons->addStretch();
        buttons->addWidget(cancel);
        buttons->addWidget(ok);
        box->addLayout(buttons);
        connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
        connect(ok, &QPushButton::clicked, this, &QDialog::accept);
    }
    void note(const QString &message) {
        auto *tip = label(message, 13, false, theme().muted);
        tip->setWordWrap(true);
        box->insertWidget(box->count() - 1, tip);
    }
    QLineEdit *text(const QString &name, const QString &caption, const QString &value) {
        auto *field = new QLineEdit(value);
        field->setObjectName(name);
        fields->addRow(label(caption), field);
        return field;
    }
    QPlainTextEdit *description(const QString &value) {
        auto *edit = new QPlainTextEdit(value);
        edit->setObjectName("traceDescription");
        edit->setFixedHeight(78);
        fields->addRow(label("Description"), edit);
        return edit;
    }
};
} // namespace

void TracePanel::rename() {
    if (!trip)
        return;
    Form form(&w, "renameTrack", "Informations de la trace");
    auto *name = form.text("trackName", "Nom", trip->name);
    auto *desc = form.description(trip->description);
    auto *activity = form.text("activity", "Activité", trip->activity);
    activity->setPlaceholderText("Ex. mountain_biking");
    name->selectAll();
    if (form.exec() != QDialog::Accepted)
        return;
    TraceCommand cmd(TraceCommand::Rename);
    cmd.name = name->text();
    cmd.description = desc->toPlainText();
    cmd.activity = activity->text().trimmed();
    perform(std::move(cmd));
}
void TracePanel::editDetails() {
    if (!trip || pendingEdit() || w.live)
        return;
    if (tabs->currentIndex() == Marks && mark < int(trip->marks.size()))
        editMark(mark);
    else if (tabs->currentIndex() == Points && anchor < 0)
        pointDetails(point);
}
void TracePanel::pointDetails(int index) {
    if (!trip || index < 0 || index >= int(trip->points.size()))
        return;
    const auto &pt = trip->points[index];
    Form form(&w, "pointDetailsDialog", QString("Point nº %1").arg(index + 1));
    auto *name = form.text("vertexName", "Nom", trip->annotations.value(index).section(" · ", 0, 0));
    auto *height =
        form.text("vertexHeight", "Altitude (m)", std::isfinite(pt.height) ? decimal(pt.height, 2) : "");
    height->setPlaceholderText("Non renseignée");
    QStringList data{km(pt.metres), pt.geo.text(7)};
    if (pt.timeMs >= 0)
        data << QDateTime::fromMSecsSinceEpoch(pt.timeMs).toString("dd/MM/yyyy HH:mm:ss");
    auto speed = recordedKmh(*trip, index);
    if (std::isfinite(speed))
        data << decimal(speed) + " km/h";
    if (std::isfinite(pt.hdop))
        data << "HDOP " + decimal(pt.hdop);
    form.note(data.join("  ·  "));
    auto value = [&] {
        bool ok = false;
        double v = height->text().trimmed().replace(',', '.').toDouble(&ok);
        return ok ? v : missing;
    };
    connect(height, &QLineEdit::textChanged, &form, [&] {
        double v = value();
        form.ok->setEnabled(height->text().trimmed().isEmpty() || (v > -12000 && v < 10000));
    });
    name->selectAll();
    if (form.exec() != QDialog::Accepted)
        return;
    TraceCommand cmd(TraceCommand::PointDetails, index);
    if (name->isModified())
        cmd.name = name->text().trimmed().isEmpty() ? QStringLiteral("") : name->text().trimmed();
    if (height->isModified())
        cmd.heights = {value()};
    perform(std::move(cmd));
}
void TracePanel::editMark(int id, Geo pos, const QString &suggestion) {
    if (!trip || id >= int(trip->marks.size()))
        return;
    bool add = id < 0;
    TrackMark item;
    if (add) {
        item.point = pos;
        item.name = suggestion.isEmpty() ? QString("Repère %1").arg(trip->marks.size() + 1) : suggestion;
    } else
        item = trip->marks[id];
    Form form(&w, "markProperties", add ? "Ajouter un repère" : "Modifier le repère");
    auto *name = form.text("markName", "Nom", item.name);
    auto *position = form.text("markPosition", "Coordonnées", item.point.text(7));
    auto *category = new QComboBox;
    category->setEditable(true);
    category->setObjectName("markCategory");
    category->addItem("");
    for (auto &m : trip->marks)
        if (category->findText(m.category) < 0)
            category->addItem(m.category);
    category->setCurrentText(item.category);
    form.fields->addRow(label("Groupe"), category);
    auto *color = new QComboBox;
    color->setObjectName("markColor");
    color->addItem("Par défaut", QString());
    auto addColor = [&](QString text, QString value) {
        QPixmap swatch(18, 18);
        swatch.fill(QColor(value));
        color->addItem(QIcon(swatch), text, value);
    };
    addColor("Vert", "#00745e");
    addColor("Bleu", "#3157da");
    addColor("Orange", "#d76518");
    addColor("Rouge", "#d73224");
    addColor("Violet", "#8639a7");
    if (!item.color.isEmpty() && color->findData(item.color) < 0)
        addColor(item.color, item.color);
    color->setCurrentIndex(std::max(0, color->findData(item.color)));
    form.fields->addRow(label("Couleur"), color);
    auto *symbol = new QComboBox;
    symbol->setEditable(true);
    symbol->setObjectName("markIcon");
    symbol->addItems({"", "special_star", "drinking_water", "parking", "viewpoint", "information", "shelter",
                      "restaurant", "camp_site", "danger"});
    symbol->setCurrentText(item.icon);
    symbol->lineEdit()->setPlaceholderText("special_star");
    form.fields->addRow(label("Icône OsmAnd"), symbol);
    auto *shape = new QComboBox;
    shape->setObjectName("markShape");
    shape->addItem("Par défaut", QString());
    shape->addItem("Cercle", "circle");
    shape->addItem("Carré", "square");
    shape->addItem("Octogone", "octagon");
    if (shape->findData(item.shape) < 0)
        shape->addItem(item.shape, item.shape);
    shape->setCurrentIndex(shape->findData(item.shape));
    form.fields->addRow(label("Forme"), shape);
    auto *address = form.text("markAddress", "Adresse", item.address);
    auto *desc = form.description(item.description);
    auto *comment = form.text("markComment", "Commentaire", item.comment);
    auto *visible = new QCheckBox("Afficher sur la carte");
    visible->setChecked(!item.hidden);
    visible->setObjectName("markVisible");
    form.fields->addRow(visible);
    if (w.height() <= 680) {
        form.fields->setVerticalSpacing(4);
        desc->setFixedHeight(52);
    }
    auto update = [&] {
        auto p = parseCoord(position->text());
        form.ok->setEnabled(p.has_value());
        if (!p)
            return;
        item.name = name->text().trimmed();
        item.category = category->currentText().trimmed();
        item.point = *p;
        item.color = color->currentData().toString();
        item.icon = symbol->currentText().trimmed();
        item.shape = shape->currentData().toString();
        w.map->previewMark(item, id);
    };
    for (auto *field : {position, name})
        connect(field, &QLineEdit::textChanged, &form, update);
    for (auto *box : {category, color, shape, symbol})
        connect(box, &QComboBox::currentTextChanged, &form, update);
    update();
    name->selectAll();
    form.adjustSize();
    form.move(w.mapToGlobal(QPoint(12, std::max(0, (w.height() - form.height()) / 2))));
    auto status = form.exec();
    w.map->previewMark();
    if (status != QDialog::Accepted) {
        if (mode == NewMark)
            escape();
        return;
    }
    item.description = desc->toPlainText();
    item.comment = comment->text();
    item.address = address->text().trimmed();
    item.hidden = !visible->isChecked();
    TraceCommand cmd(add ? TraceCommand::AddMark : TraceCommand::ChangeMark, id);
    cmd.mark = std::move(item);
    tabs->setCurrentIndex(Marks);
    perform(std::move(cmd));
}
void TracePanel::groupsMenu(QMenu *menu) {
    if (!trip || trip->marks.empty())
        return;
    auto *groups = menu->addMenu("Groupes de repères");
    groups->setObjectName("markGroups");
    QMap<QString, int> counts;
    for (auto &m : trip->marks)
        ++counts[m.category];
    auto actions = [&](QMenu *group, std::optional<QString> category) {
        if (category)
            group->addAction("Renommer et personnaliser…", this,
                             [this, category] { changeGroup(*category); });
        auto *sort = group->addMenu("Trier");
        QStringList labels{"Nom A → Z", "Nom Z → A", "Date décroissante", "Date croissante"};
        for (int i = 0; i < labels.size(); ++i)
            sort->addAction(labels[i], this, [this, category, i] {
                TraceCommand cmd(TraceCommand::SortMarks, 0, i);
                cmd.group = category;
                perform(std::move(cmd));
            });
        group->addAction(
            icon("trash"), category ? "Supprimer le groupe…" : "Retirer tous les repères…", this,
            [this, category] {
                auto message = category
                                   ? QString("Retirer les repères du groupe « %1 » ?")
                                         .arg(category->isEmpty() ? "Sans groupe" : *category)
                                   : QString("Retirer les %1 repères de la trace ?").arg(trip->marks.size());
                if (QMessageBox::question(&w, "Retirer les repères", message,
                                          QMessageBox::Yes | QMessageBox::Cancel,
                                          QMessageBox::Cancel) != QMessageBox::Yes)
                    return;
                TraceCommand cmd(TraceCommand::ClearMarks);
                cmd.group = category;
                perform(std::move(cmd));
            });
    };
    actions(groups, {});
    groups->addSeparator();
    for (auto it = counts.cbegin(); it != counts.cend(); ++it) {
        auto title = it.key().isEmpty() ? QString("Sans groupe") : it.key();
        actions(groups->addMenu(QString("%1 (%2)").arg(title.replace("&", "&&")).arg(it.value())), it.key());
    }
}
void TracePanel::changeGroup(QString group) {
    Form form(&w, "editMarkGroup", "Modifier le groupe");
    auto *name = form.text("groupName", "Nom", group);
    auto *replace = new QCheckBox("Appliquer la même apparence à tous les repères");
    form.fields->addRow(replace);
    auto *color = form.text("groupColor", "Couleur", "#00745e");
    auto *icon = form.text("groupIcon", "Icône OsmAnd", "special_star");
    auto *shape = new QComboBox;
    shape->addItem("Cercle", "circle");
    shape->addItem("Carré", "square");
    shape->addItem("Octogone", "octagon");
    form.fields->addRow(label("Forme"), shape);
    auto update = [&] {
        for (QWidget *box : std::array<QWidget *, 3>{color, icon, shape})
            box->setEnabled(replace->isChecked());
        form.ok->setEnabled(!replace->isChecked() || QColor(color->text()).isValid());
    };
    connect(replace, &QCheckBox::toggled, &form, update);
    connect(color, &QLineEdit::textChanged, &form, update);
    update();
    if (form.exec() != QDialog::Accepted)
        return;
    TraceCommand cmd(TraceCommand::GroupMarks, 0, replace->isChecked() ? 1 : 0);
    cmd.group = group;
    cmd.mark.category = name->text().trimmed();
    cmd.mark.color = QColor(color->text()).name();
    cmd.mark.icon = icon->text().trimmed();
    cmd.mark.shape = shape->currentData().toString();
    perform(std::move(cmd));
}

void TracePanel::filter() {
    if (!trip || vacant)
        return;
    Form form(&w, "gpsFilter", "Filtre GPS", "Prévisualiser");
    auto *scope = new QComboBox;
    scope->setObjectName("filterScope");
    scope->addItem("Toute la trace", -1);
    for (int i = 0; i < int(parts.size()); ++i)
        scope->addItem(QString("Tronçon %1 · %2").arg(i + 1).arg(km(parts[i].length(*trip))), parts[i].first);
    auto range = selectedRange();
    if (tabs->currentIndex() == Parts)
        scope->setCurrentIndex(partIndex() + 1);
    else if (multiple() || (!ranges.empty() && range.first == range.last)) {
        scope->addItem(multiple() ? QString("Sélection · %1 plages").arg(ranges.size())
                                  : QString("Point sélectionné · nº %1").arg(range.first + 1),
                       -3);
        scope->setCurrentIndex(scope->count() - 1);
    } else if (tabs->currentIndex() != Marks && range.first < range.last) {
        scope->addItem(QString("Plage sélectionnée · nº %1 à %2").arg(range.first + 1).arg(range.last + 1),
                       -2);
        scope->setCurrentIndex(scope->count() - 1);
    }
    form.fields->addRow(label("Portée"), scope);
    auto value = [&](QString name, QString caption, double low, double high, double initial, QString unit) {
        auto *enable = new QCheckBox(caption);
        enable->setObjectName(name + "Enabled");
        auto *box = new QDoubleSpinBox;
        box->setObjectName(name);
        box->setSuffix(" " + unit);
        box->setRange(low, high);
        box->setDecimals(1);
        box->setValue(initial);
        box->setEnabled(false);
        connect(enable, &QCheckBox::toggled, box, &QDoubleSpinBox::setEnabled);
        form.fields->addRow(enable, box);
        return box;
    };
    auto *spacing = value("spacing", "Espacement minimal", 0, 5000, 10, "m");
    auto *minimum = value("minHeight", "Altitude minimale", -12000, 10000, 0, "m");
    auto *maximum = value("maxHeight", "Altitude maximale", -12000, 10000, 3500, "m");
    auto *slow = value("minKmh", "Vitesse minimale", 0, 1500, 1, "km/h");
    auto *fast = value("maxKmh", "Vitesse maximale", 0, 1500, 90, "km/h");
    auto *precision = value("maxHdop", "HDOP maximal", 0, 1000, 5, "");
    auto *ends = new QCheckBox("Garder les bornes de la plage ou de chaque tronçon");
    ends->setChecked(true);
    auto *named = new QCheckBox("Garder les étapes et les points nommés");
    named->setChecked(true);
    ends->setObjectName("keepEnds");
    named->setObjectName("keepNamed");
    form.fields->addRow(ends);
    form.fields->addRow(named);
    form.note("Les valeurs absentes sont ignorées. La vitesse peut être déduite des heures du GPX. Les "
              "passages raccourcis sont reliés en ligne droite.");
    if (form.exec() != QDialog::Accepted)
        return;
    auto read = [](QDoubleSpinBox *b) -> std::optional<double> {
        if (b->isEnabled())
            return b->value();
        return {};
    };
    auto which = scope->currentData().toInt();
    TraceCommand cmd(TraceCommand::Filter, which == -2 ? range.first : which, which == -2 ? range.last : -1);
    if (which == -3) {
        cmd.ranges = ranges;
        cmd.point = -1;
    }
    cmd.filter = {read(spacing).value_or(0), read(minimum),     read(maximum),     read(slow), read(fast),
                  read(precision),           ends->isChecked(), named->isChecked()};
    perform(std::move(cmd), true);
}

void TracePanel::appendFile(bool prepend) {
    if (!trip)
        return;
    auto file = QFileDialog::getOpenFileName(
        &w, prepend ? "Ajouter la trace à un GPX" : "Ajouter un GPX à la trace",
        w.sourceFile.isEmpty() ? QDir::homePath() : QFileInfo(w.sourceFile).absolutePath(),
        "Traces GPX (*.gpx *.GPX *.gpw *.GPW)");
    if (file.isEmpty())
        return;
    QFile source(file);
    if (!source.open(QFile::ReadOnly)) {
        message(source.errorString());
        return;
    }
    w.protectedFiles.insert(QFileInfo(file).canonicalFilePath());
    runJob(
        "Réunir les traces",
        [initial = trip, prepend, data = source.read(32 * 1024 * 1024 + 1)](const Stop &stop) {
            auto other = std::make_shared<const Track>(importGpx(data));
            TraceCommand cmd(TraceCommand::Append);
            cmd.other = prepend ? initial : other;
            auto result = editTrack(prepend ? *other : *initial, cmd, stop);
            if (prepend) {
                result.oldToNew.resize(initial->points.size());
                for (int i = 0; i < int(initial->points.size()); ++i)
                    result.oldToNew[i] = int(other->points.size()) + i;
                result.selected = 0;
            }
            return result;
        },
        [this, file](TrackChange result) {
            stage(std::move(result), "Réunir les traces", QFileInfo(file).fileName() + " · Tronçons séparés",
                  true);
        });
}
void TracePanel::exportSimple() {
    w.exportFile(true);
}
} // namespace offroad
