// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "obf.h"
#include <QCache>
#include <QFile>
#include <functional>
#include <map>
#include <mutex>

namespace offroad::bayo {
using Progress = std::function<void(int, int)>;
struct Span {
    qint64 offset = 0, size = 0;
};
using Directory = std::map<QString, Span>;
QString cacheDirectory();

// Lecteur à accès direct d'une ISO ou de sa version bzip2. Le fichier annexe
// ne contient que les positions des blocs dans les deux espaces d'adressage.
class Disc {
  public:
    explicit Disc(const QString &file, QString cacheDir = cacheDirectory());
    const QString &path() const { return name; }
    bool indexed() const { return !compressed || !blocks.empty(); }
    qint64 size() const { return !compressed ? physical : blocks.empty() ? 0 : blocks.back().logical; }
    void index(const Stop &cancel = {}, const Progress &progress = {}, int workers = 0);
    QByteArray readAt(qint64 offset, qint64 size, const Stop &cancel = {}) const;
    Directory directory(const Stop &cancel = {}) const;
    // Décode en parallèle uniquement les blocs absents de la mémoire.
    void prepare(const std::vector<Span> &areas, const Stop &cancel = {}, int workers = 0) const;
    bool readable(Span part) const;
    bool partial() const { return missingBlock >= 0; }

  private:
    struct Block {
        qint64 bits, logical;
    };
    QString name, indexName;
    qint64 physical, stamp;
    bool compressed = false;
    int factor = 0, missingBlock = -1;
    std::vector<Block> blocks;
    mutable QCache<int, QByteArray> memory;
    mutable std::mutex guard;
    void readIndex();
    void saveIndex() const;
    void collect(Span area, std::vector<int> &out) const;
    QByteArray readBlock(int i) const;
};
} // namespace offroad::bayo
