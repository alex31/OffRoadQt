// Modified for OffRoad Qt, 2026-12-14. See README.md.
#ifndef IMG_IMGDATA_H
#define IMG_IMGDATA_H

#include "mapdata_img.h"
#include <functional>

class QFile;

namespace IMG {

class IMGData : public MapData
{
public:
	IMGData(const QString &fileName, PolyCache &polyCache,
	  PointCache &pointCache, ElevationCache &demCache, QMutex &lock,
	  QMutex &demLock, const std::function<bool()> &cancel = {});

	unsigned blockBits() const {return _blockBits;}
	bool readBlock(QFile *file, int blockNum, char *data) const;

private:
	typedef QMap<QByteArray, VectorTile*> TileMap;

	qint64 read(QFile *file, char *data, qint64 maxSize) const;
	template<class T> bool readValue(QFile *file, T &val) const;
	bool readSubFileBlocks(QFile *file, quint64 offset, SubFile *subFile);
	bool readFAT(QFile *file, TileMap &tileMap, const std::function<bool()> &cancel);
	bool readIMGHeader(QFile *file);
	bool createTileTree(QFile *file, const TileMap &tileMap, const std::function<bool()> &cancel);

	quint8 _key;
	unsigned _blockBits;
};

}

#endif // IMG_IMGDATA_H
