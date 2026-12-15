// SPDX-License-Identifier: GPL-3.0-or-later
#include "bayoarchive.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QLibrary>
#include <QSaveFile>
#include <QStandardPaths>
#include <QtEndian>
#include <atomic>
#include <bit>
#include <cstring>
#include <set>
#include <thread>

namespace offroad::bayo {
namespace {
constexpr quint64 blockMarker = 0x314159265359ull, endMarker = 0x177245385090ull;
constexpr qint64 maxBlockBytes = 48 * 1024 * 1024;
void check(bool valid, const QString &s = "Archive cartographique bzip2 invalide.") {
    if (!valid)
        throw Error(s);
}
void poll(const Stop &cancel) {
    if (cancel && cancel())
        throw Error("Lecture de la carte annulée.");
}
QByteArray readRaw(const QString &name, qint64 offset, qint64 length) {
    check(offset >= 0 && length > 0 && length <= maxBlockBytes);
    QFile file(name);
    if (!file.open(QIODevice::ReadOnly) || !file.seek(offset))
        throw Error(file.errorString());
    auto data = file.read(length);
    check(data.size() == length, "Lecture incomplète du fichier cartographique.");
    return data;
}
// Interface publique de libbz2. La bibliothèque n'est requise que pour les
// archives compressées. Pas d'exécution ou de montage du contenu des CD.
using Unpack = int (*)(char *, unsigned *, char *, unsigned, int, int);
Unpack decompressor() {
    static const Unpack function = [] {
        auto p = QLibrary::resolve("bz2", "BZ2_bzBuffToBuffDecompress");
        if (!p)
            p = QLibrary::resolve("libbz2.so.1.0", "BZ2_bzBuffToBuffDecompress");
        return reinterpret_cast<Unpack>(p);
    }();
    check(function != nullptr, "Installez la bibliothèque libbz2 pour ouvrir les CD compressés.");
    return function;
}
QByteArray inflate(QByteArray &data, int expected = 0) {
    const auto unpack = decompressor();
    for (int capacity = expected ? expected : 1024 * 1024; capacity <= maxBlockBytes; capacity *= 2) {
        QByteArray result(capacity, Qt::Uninitialized);
        unsigned size = unsigned(capacity);
        int rc = unpack(result.data(), &size, data.data(), unsigned(data.size()), 0, 0);
        if (rc == -8 && !expected)
            continue; // BZ_OUTBUFF_FULL
        check(!rc && size > 0 && (!expected || int(size) == expected),
              "Bloc bzip2 incomplet ou somme de contrôle incorrecte.");
        result.resize(size);
        return result;
    }
    throw Error("Bloc bzip2 trop volumineux.");
}
// Reconstituer un flux indépendant avec le CRC du bloc. Les bornes des
// blocs bzip2 sont exprimées en bits et ne tombent pas toutes sur un octet.
QByteArray unpackBlock(const uchar *src, int shift, qint64 length, int factor, int expected = 0) {
    check(length >= 80 && length < 16 * 1024 * 1024 && shift >= 0 && shift < 8);
    auto n = (length + 7) / 8;
    QByteArray buf(4 + n + 10, Qt::Uninitialized);
    auto *p = reinterpret_cast<uchar *>(buf.data());
    p[0] = 'B';
    p[1] = 'Z';
    p[2] = 'h';
    p[3] = '0' + factor;
    p += 4;
    if (!shift)
        std::memcpy(p, src, n);
    else
        for (qsizetype i = 0; i < n; ++i)
            p[i] = uchar((src[i] << shift) | (src[i + 1] >> (8 - shift)));
    const uchar trailer[] = {0x17, 0x72, 0x45, 0x38, 0x50, 0x90, p[6], p[7], p[8], p[9]};
    const int partial = int(length % 8);
    if (!partial)
        std::memcpy(p + n, trailer, 10);
    else {
        auto *tail = p + n - 1;
        *tail &= uchar(0xff << (8 - partial));
        for (auto c : trailer) {
            *tail |= c >> partial;
            *(++tail) = uchar(c << (8 - partial));
        }
    }
    return inflate(buf, expected);
}
// Les huit alignements possibles sont filtrés d'après le second octet.
struct Markers {
    std::array<quint16, 256> entries{};
    Markers() {
        for (int k = 0; k < 2; ++k)
            for (int shift = 0; shift < 8; ++shift)
                entries[((k ? endMarker : blockMarker) >> (32 + shift)) & 255] |= 1u << (shift + 8 * k);
    }
    std::vector<qint64> scan(const uchar *data, qint64 size, const Stop &cancel = {}) const {
        std::vector<qint64> offsets;
        for (qint64 i = 4; i <= size - 8; ++i) {
            if (!(i & 0xfffff))
                poll(cancel);
            auto flags = entries[data[i + 1]];
            if (!flags)
                continue;
            const quint64 value = qFromBigEndian<quint64>(data + i);
            while (flags) {
                unsigned k = std::countr_zero(flags);
                flags &= flags - 1;
                auto mark = (value >> (16 - (k % 8))) & 0xffffffffffffull;
                if (mark == (k < 8 ? blockMarker : endMarker)) {
                    offsets.push_back(i * 8 + k % 8);
                    check(offsets.size() <= 100000);
                    if (k >= 8)
                        return offsets;
                }
            }
        }
        throw Error("Fin de l’archive bzip2 introuvable.");
    }
};
quint32 blockCrc(const uchar *data, qint64 bit, qint64 total) {
    check(bit + 80 <= total * 8);
    const auto *p = data + bit / 8 + 6;
    int shift = bit % 8;
    auto word = qFromBigEndian<quint32>(p);
    return shift ? (word << shift) | (p[4] >> (8 - shift)) : word;
}
template <class F>
void parallel(int n, int workers, const Stop &cancel, const Progress &progress, F execute) {
    if (!n)
        return;
    const auto cores = std::max(1u, std::thread::hardware_concurrency());
    int threads = std::clamp(workers <= 0 ? int(cores / 2) : workers, 1, std::min(12, n));
    std::atomic_int next = 0;
    int complete = 0;
    std::mutex monitor;
    std::exception_ptr error;
    std::atomic_bool aborted = false;
    auto run = [&] {
        try {
            while (!aborted) {
                int i = next++;
                if (i >= n)
                    break;
                poll(cancel);
                execute(i);
                if (progress) {
                    std::lock_guard lock(monitor);
                    progress(++complete, n);
                }
            }
        } catch (...) {
            aborted = true;
            std::lock_guard lock(monitor);
            if (!error)
                error = std::current_exception();
        }
    };
    {
        std::vector<std::jthread> pool;
        for (int k = 1; k < threads; ++k)
            pool.emplace_back(run);
        run();
    }
    if (error)
        std::rethrow_exception(error);
    poll(cancel);
}
template <class T> void append(QByteArray &data, T x) {
    x = qToLittleEndian<T>(x);
    data.append(reinterpret_cast<const char *>(&x), sizeof(x));
}
} // namespace

QString cacheDirectory() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/OffRoadQt/carto";
}

Disc::Disc(const QString &file, QString folder) : name(file), memory(32 * 1024) {
    QFileInfo info(file);
    check(info.isFile() && info.isReadable(), "Carte locale inaccessible.");
    stamp = info.lastModified().toMSecsSinceEpoch();
    physical = info.size();
    check(physical >= 4 && physical <= qint64(32) * 1024 * 1024 * 1024,
          "Taille de fichier cartographique incorrecte.");
    auto header = readRaw(name, 0, std::min<qint64>(physical, 4096));
    compressed = header.startsWith("BZh");
    if (!compressed)
        return;
    factor = header[3] - '0';
    check(factor >= 1 && factor <= 9);
    if (!folder.isEmpty()) {
        QCryptographicHash hash(QCryptographicHash::Sha256);
        hash.addData(info.absoluteFilePath().toUtf8());
        hash.addData(header);
        hash.addData(readRaw(name, physical - header.size(), header.size()));
        indexName = QDir(folder).filePath(QString::fromLatin1(hash.result().toHex()) + ".orbz");
        readIndex();
    }
}
bool Disc::readable(Span part) const {
    if (part.offset < 0 || part.size <= 0 || part.offset > size() - part.size)
        return false;
    if (missingBlock < 0)
        return true;
    return part.offset + part.size <= blocks[missingBlock].logical ||
           part.offset >= blocks[missingBlock + 1].logical;
}
void Disc::readIndex() {
    QFile f(indexName);
    if (!f.open(QIODevice::ReadOnly) || f.size() > 2000000 || f.size() < 84)
        return;
    auto data = f.readAll();
    bool truncated = data.startsWith("OBZ2");
    if (data.size() != f.size() || (!data.startsWith("OBZ1") && !truncated) ||
        qFromLittleEndian<qint64>(data.constData() + 4) != physical ||
        qFromLittleEndian<qint64>(data.constData() + 12) != stamp || (data.size() - 52) % 16)
        return;
    auto body = QByteArrayView(data).first(data.size() - 32);
    if (QCryptographicHash::hash(body, QCryptographicHash::Sha256) != data.last(32))
        return;
    std::vector<Block> entries;
    int bad = -1;
    for (qsizetype i = 20; i < body.size(); i += 16) {
        Block b{qFromLittleEndian<qint64>(body.data() + i), qFromLittleEndian<qint64>(body.data() + i + 8)};
        if (truncated && b.bits < 0) {
            if (bad >= 0 || entries.empty())
                return;
            b.bits = ~b.bits;
            bad = int(entries.size());
        }
        if (b.bits < 32 || b.bits > physical * 8 - 80 || b.logical < 0 ||
            b.logical > qint64(64) * 1024 * 1024 * 1024)
            return;
        if (entries.empty()) {
            if (b.bits != 32 || b.logical != 0)
                return;
        } else if (b.bits <= entries.back().bits || b.logical <= entries.back().logical ||
                   b.logical - entries.back().logical > maxBlockBytes)
            return;
        entries.push_back(b);
    }
    if (entries.size() > 1 && (!truncated || (bad > 0 && bad + 1 < int(entries.size())))) {
        missingBlock = bad;
        blocks = std::move(entries);
    }
}
void Disc::saveIndex() const {
    if (indexName.isEmpty() || !QDir().mkpath(QFileInfo(indexName).absolutePath()))
        return;
    QByteArray data(partial() ? "OBZ2" : "OBZ1");
    append(data, physical);
    append(data, stamp);
    int i = 0;
    for (auto b : blocks) {
        append(data, i++ == missingBlock ? ~b.bits : b.bits);
        append(data, b.logical);
    }
    data += QCryptographicHash::hash(data, QCryptographicHash::Sha256);
    QSaveFile f(indexName);
    if (f.open(QIODevice::WriteOnly) && f.write(data) == data.size())
        f.commit();
}

void Disc::index(const Stop &cancel, const Progress &progress, int workers) {
    if (indexed())
        return;
    QFile source(name);
    check(source.open(QIODevice::ReadOnly), source.errorString());
    auto *p = source.map(0, physical);
    check(p, "Impossible d’ouvrir l’archive en lecture directe.");
    auto offsets = Markers{}.scan(p, physical, cancel);
    check(offsets.size() > 1 && offsets.front() == 32 && (offsets.back() + 87) / 8 == physical);
    int n = int(offsets.size()) - 1;
    std::vector<Block> next(n + 1);
    qint64 declared = 0;
    parallel(n, workers, cancel, progress, [&](int i) {
        auto bit = offsets[i];
        try {
            auto data = unpackBlock(p + bit / 8, bit % 8, offsets[i + 1] - bit, factor);
            next[i] = {bit, data.size()};
            if (!i && data.size() >= 17 * 2048) {
                auto pvd = data.constData() + 16 * 2048;
                if (std::memcmp(pvd,
                                "\x01"
                                "CD001",
                                6) == 0 &&
                    qFromLittleEndian<quint32>(pvd + 80) == qFromBigEndian<quint32>(pvd + 84) &&
                    qFromLittleEndian<quint16>(pvd + 128) == 2048)
                    declared = qint64(qFromLittleEndian<quint32>(pvd + 80)) * 2048;
            }
        } catch (const Error &) {
            if (!i)
                throw;
            next[i] = {bit, 0};
        }
    });
    // Chaque bloc est contrôlé indépendamment. Si un seul manque, les
    // positions des autres se déduisent de la taille déclarée dans les
    // deux ordres d'octets du volume ISO. Le bloc fautif reste interdit.
    int bad = -1;
    qint64 known = 0;
    for (int i = 0; i < n; ++i) {
        if (!next[i].logical) {
            check(bad < 0, "Plusieurs blocs bzip2 sont endommagés sur ce CD.");
            bad = i;
        }
        known += next[i].logical;
    }
    if (bad >= 0) {
        check(declared > known && declared - known <= maxBlockBytes,
              "Longueur du bloc endommagé indéterminée.");
        next[bad].logical = declared - known;
    }
    qint64 total = 0;
    quint32 crc = 0;
    for (int i = 0; i < n; ++i) {
        crc = std::rotl(crc, 1) ^ blockCrc(p, offsets[i], physical);
        auto length = next[i].logical;
        next[i].logical = total;
        total += length;
    }
    check(blockCrc(p, offsets.back(), physical) == crc, "Somme de contrôle de l’archive incorrecte.");
    next[n] = {offsets.back(), total};
    missingBlock = bad;
    blocks = std::move(next);
    saveIndex();
}
QByteArray Disc::readBlock(int i) const {
    {
        std::lock_guard lock(guard);
        if (auto *bytes = memory.object(i))
            return *bytes;
    }
    const auto &a = blocks.at(i), &b = blocks.at(i + 1);
    auto packed = readRaw(name, a.bits / 8, (b.bits + 7) / 8 - a.bits / 8 + 1);
    auto data = unpackBlock(reinterpret_cast<const uchar *>(packed.constData()), a.bits % 8, b.bits - a.bits,
                            factor, int(b.logical - a.logical));
    {
        std::lock_guard lock(guard);
        memory.insert(i, new QByteArray(data), 1 + int(data.size() / 1024));
    }
    return data;
}
void Disc::collect(Span area, std::vector<int> &out) const {
    check(readable(area), "Données absentes ou endommagées sur le CD.");
    auto it = std::upper_bound(blocks.begin(), blocks.end(), area.offset,
                               [](qint64 pos, const Block &item) { return pos < item.logical; });
    for (--it; it->logical < area.offset + area.size; ++it)
        out.push_back(int(it - blocks.begin()));
}
void Disc::prepare(const std::vector<Span> &areas, const Stop &cancel, int workers) const {
    if (!compressed)
        return;
    std::vector<int> needed;
    for (auto part : areas)
        collect(part, needed);
    std::sort(needed.begin(), needed.end());
    needed.erase(std::unique(needed.begin(), needed.end()), needed.end());
    {
        std::lock_guard lock(guard);
        std::erase_if(needed, [&](int i) { return memory.contains(i); });
    }
    parallel(int(needed.size()), workers, cancel, {}, [&](int i) { readBlock(needed[i]); });
}
QByteArray Disc::readAt(qint64 offset, qint64 length, const Stop &cancel) const {
    poll(cancel);
    if (!compressed)
        return readRaw(name, offset, length);
    check(length > 0 && length <= maxBlockBytes);
    std::vector<int> required;
    collect({offset, length}, required);
    QByteArray result;
    result.reserve(length);
    for (auto i : required) {
        poll(cancel);
        auto block = readBlock(i);
        auto start = std::max<qint64>(0, offset - blocks[i].logical);
        result.append(block.constData() + start, std::min(length - result.size(), block.size() - start));
    }
    check(result.size() == length);
    return result;
}

Directory Disc::directory(const Stop &cancel) const {
    // Répertoires ISO 9660, uniquement les fichiers cartographiques.
    // Les premières centaines de ko suffisent pour le catalogue. Le balayage
    // de l'archive entière est différé jusqu'à la première utilisation.
    QByteArray prefix;
    if (compressed && !indexed()) {
        auto packed = readRaw(name, 0, std::min<qint64>(physical, 1536 * 1024));
        prefix.resize(512 * 1024);
        unsigned length = unsigned(prefix.size());
        int rc = decompressor()(prefix.data(), &length, packed.data(), unsigned(packed.size()), 0, 0);
        check(!rc || rc == -8, "En-tête ISO compressé illisible.");
        if (!rc)
            prefix.resize(length);
    }
    auto read = [&](Span s) {
        check(s.offset >= 0 && s.size > 0 && s.size <= 4 * 1024 * 1024);
        if (prefix.isEmpty())
            return readAt(s.offset, s.size, cancel);
        check(s.offset <= prefix.size() - s.size, "Le catalogue ISO nécessite une indexation complète.");
        return prefix.sliced(s.offset, s.size);
    };
    constexpr int sector = 2048;
    auto header = read({16 * sector, sector});
    check(header.startsWith("\x01"
                            "CD001") &&
              qFromLittleEndian<quint16>(header.constData() + 128) == sector,
          "Ce fichier ne contient pas une image ISO 9660 reconnue.");
    auto span = [](const char *entry) -> Span {
        return {qint64(qFromLittleEndian<quint32>(entry + 2)) * sector,
                qFromLittleEndian<quint32>(entry + 10)};
    };
    Directory files;
    std::set<qint64> visited;
    auto walk = [&](auto &self, Span s, int depth) -> void {
        if (depth > 3 || !visited.insert(s.offset).second)
            return;
        check(visited.size() <= 128);
        auto data = read(s);
        for (int p = 0; p < data.size();) {
            poll(cancel);
            auto entry = data.constData() + p;
            int n = uchar(entry[0]);
            if (!n) {
                p = (p / sector + 1) * sector;
                continue;
            }
            check(n >= 34 && n <= data.size() - p && 33 + uchar(entry[32]) <= n,
                  "Entrée de répertoire ISO tronquée.");
            p += n;
            if (uchar(entry[33]) < 2)
                continue;
            auto leaf = QString::fromLatin1(entry + 33, uchar(entry[32])).section(';', 0, 0).toUpper();
            if (uchar(entry[25]) & 2) {
                if (depth == 0 || leaf == "CARTES")
                    self(self, span(entry), depth + 1);
            } else if (leaf.endsWith(".BYO") || leaf == "INFO.CD")
                files.emplace(leaf, span(entry));
        }
    };
    walk(walk, span(header.constData() + 156), 0);
    return files;
}
} // namespace offroad::bayo
