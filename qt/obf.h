// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "geo.h"
#include <QFile>
#include <QStringList>
#include <functional>
#include <memory>
#include <vector>

namespace offroad {
struct Tag {
    QByteArray key, value;
    bool operator==(const Tag &) const = default;
};
using Rules = std::vector<Tag>;
struct Tags : std::vector<const Tag *> {
    QByteArray get(QByteArrayView key) const {
        for (auto *t : *this)
            if (t->key == key)
                return t->value;
        return {};
    }
    bool has(QByteArrayView key, QByteArrayView value = {}) const {
        for (auto *t : *this)
            if (t->key == key && (value.isEmpty() || t->value == value))
                return true;
        return false;
    }
};
struct Feature {
    std::vector<XY> line;
    std::vector<std::vector<XY>> holes;
    Tags tags;
    QString name, ref, elevation, downloadName;
    quint64 id = 0;
    bool area = false;
};
struct PointTags {
    int index;
    Tags tags;
};
struct Restriction {
    quint64 target, via;
    int type;
};
struct Road {
    std::vector<XY> line;
    std::vector<PointTags> nodes;
    std::vector<Restriction> restrictions;
    Tags tags;
    QString name, ref;
    quint64 id = 0;
};
struct Block {
    Bounds box;
    const uchar *data, *end;
    const Rules *rules;
};
struct Level {
    int minZoom = 0, maxZoom = 0;
    Bounds box;
    std::vector<Block> blocks;
    std::vector<Bounds> oceans;
};
struct Place {
    QString name, region;
    XY xy;
    int rank;
    const uchar *streets = nullptr;
    QString sourceFile{}; // carte locale détaillée, renseignée par Atlas::find
};
using Stop = std::function<bool()>;
using FeatureSink = std::function<void(Feature &&)>;

// Les blocs et les étiquettes empruntent la mémoire de leur carte, toujours en lecture seule.
class Obf final {
    QFile file;
    std::vector<std::unique_ptr<Rules>> tables;
    const uchar *end = nullptr;
    std::vector<std::pair<const uchar *, const uchar *>> poi;

  public:
    explicit Obf(const QString &path);
    QString fileName, region, directory;
    qint64 size = 0, date = 0;
    bool basemap = false;
    std::vector<Level> levels;
    std::vector<Block> roads;
    std::vector<Place> places;
    Bounds coverage;
    void landmarks(const QString &query, const std::function<void(Place)> &sink) const;
    void streets(const Place &place, QString query, const std::function<void(Place)> &sink) const;
    static void features(const Block &block, Bounds view, const FeatureSink &sink);
    static void ways(const Block &block, const std::function<void(Road &&)> &sink);
};
struct Atlas {
    std::vector<std::shared_ptr<const Obf>> files;
    QStringList warnings;
    static QStringList defaultFiles(const QString &directory = {});
    explicit Atlas(const QStringList &paths);
    int routable() const;
    std::vector<Place> find(const QString &query, XY near, int limit = 12) const;
};
using Maps = std::shared_ptr<const Atlas>;
} // namespace offroad
