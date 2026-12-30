/*
 * Strawberry Music Player
 * Copyright 2026, Strawberrytag contributors
 *
 * Strawberry is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * Strawberry is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Strawberry.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

#include "gtest_include.h"

#include <QByteArray>
#include <QElapsedTimer>
#include <QFile>
#include <QString>
#include <QTemporaryDir>
#include <QtEndian>

#include "core/song.h"
#include "tagger/taggertaglib.h"

using namespace Qt::Literals::StringLiterals;

namespace {

template<typename T>
QByteArray LE(const T value) {
  QByteArray data(sizeof(T), '\0');
  qToLittleEndian<T>(value, data.data());
  return data;
}

QByteArray Text(const QString &text) {
  QByteArray data;
  for (const QChar c : text) data += LE<quint16>(c.unicode());
  return data + LE<quint16>(0);
}

QByteArray Object(const char *guid, const QByteArray &data) {
  return QByteArray::fromHex(guid) + LE<quint64>(static_cast<quint64>(data.size()) + 24) + data;
}

constexpr char kFileProperties[] = "a1dcab8c47a9cf118ee400c00c205365";
constexpr char kStreamProperties[] = "9107dcb7b7a9cf118ee600c00c205365";
constexpr char kExtendedContent[] = "40a4d0d207e3d21197f000a0c95ea850";
constexpr char kHeaderExtension[] = "b503bf5f2ea9cf118ee300c00c205365";
constexpr char kMetadataLibrary[] = "941c23449894d149a1411d134e457054";
constexpr char kUnknown[] = "00112233445566778899aabbccddeeff";

QByteArray Header(const QList<QByteArray> &objects) {
  QByteArray data;
  for (const QByteArray &object : objects) data += object;
  return QByteArray::fromHex("3026b2758e66cf11a6d900aa0062ce6c") + LE<quint64>(static_cast<quint64>(data.size()) + 30) + LE<quint32>(static_cast<quint32>(objects.size())) + "\x01\x02" + data;
}

QList<QByteArray> Properties() {
  return QList<QByteArray>() << Object(kFileProperties, QByteArray(80, '\0')) << Object(kStreamProperties, QByteArray(78, '\0'));
}

QByteArray Descriptor(const QString &name, const QString &value) {
  const QByteArray name_data = Text(name);
  const QByteArray value_data = Text(value);
  return LE<quint16>(static_cast<quint16>(name_data.size())) + name_data + LE<quint16>(0) + LE<quint16>(static_cast<quint16>(value_data.size())) + value_data;
}

class TaggerASFTest : public ::testing::Test {
 protected:
  TaggerResult Read(const QByteArray &data, Song *song) {
    const QString filename = dir_.filePath(u"test.wma"_s);
    QFile file(filename);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size()) return TaggerResult::ErrorCode::FileOpenError;
    file.close();
    return tagger_.ReadFile(filename, *song);
  }

  void ExpectRefusedQuickly(const QByteArray &data) {
    QElapsedTimer timer;
    timer.start();
    Song song(Song::Source::LocalFile);
    EXPECT_FALSE(Read(data, &song).success());
    EXPECT_LT(timer.elapsed(), 1000);
  }

  QTemporaryDir dir_;
  TaggerTagLib tagger_;
};

}  // namespace

TEST_F(TaggerASFTest, ReadsTags) {

  // Many descriptors, and a large one in the metadata library.
  QByteArray descriptors = LE<quint16>(2001) + Descriptor(u"WM/AlbumTitle"_s, u"Album"_s);
  for (int i = 0; i < 2000; ++i) descriptors += Descriptor(u"Name%1"_s.arg(i), u"Value"_s);
  const QByteArray name = Text(u"Large"_s);
  const QByteArray value(200000, 'x');
  const QByteArray library = Object(kMetadataLibrary, LE<quint16>(1) + LE<quint16>(0) + LE<quint16>(0) + LE<quint16>(static_cast<quint16>(name.size())) + LE<quint16>(1) + LE<quint32>(static_cast<quint32>(value.size())) + name + value);
  const QByteArray extension = Object(kHeaderExtension, QByteArray(18, '\0') + LE<quint32>(static_cast<quint32>(library.size())) + library);

  Song song(Song::Source::LocalFile);
  const TaggerResult result = Read(Header(Properties() << extension << Object(kExtendedContent, descriptors)), &song);
  EXPECT_TRUE(result.success()) << result.error_string().toStdString();
  EXPECT_EQ(u"Album"_s, song.album());
  EXPECT_EQ(Song::FileType::ASF, song.filetype());

}

// The numbers in the header are too large, so TagLib would go through the whole file.
TEST_F(TaggerASFTest, RefusesTooManyDescriptors) {

  // Descriptors without a name and value, 6 bytes each.
  QByteArray object = Object(kExtendedContent, LE<quint16>(65535) + QByteArray(65535 * 6, '\0'));
  QList<QByteArray> objects = Properties();
  for (int i = 0; i < 50; ++i) objects << object;
  ExpectRefusedQuickly(Header(objects));

}

TEST_F(TaggerASFTest, RefusesTooManyObjects) {

  QList<QByteArray> objects = Properties();
  const QByteArray object = Object(kUnknown, QByteArray());
  for (int i = 0; i < 500000; ++i) objects << object;
  ExpectRefusedQuickly(Header(objects));

  // The objects of the header extension have the size 0, so its end is never reached.
  QByteArray empty_objects;
  for (int i = 0; i < 500000; ++i) empty_objects += QByteArray::fromHex(kUnknown) + LE<quint64>(0);
  ExpectRefusedQuickly(Header(Properties() << Object(kHeaderExtension, QByteArray(18, '\0') + LE<quint32>(1000) + empty_objects)));

}

TEST_F(TaggerASFTest, IncompleteHeaders) {

  const QByteArray data = Header(Properties() << Object(kExtendedContent, LE<quint16>(1) + Descriptor(u"WM/AlbumTitle"_s, u"Album"_s)));
  for (qsizetype size = 0; size < data.size(); ++size) {
    Song song(Song::Source::LocalFile);
    Read(data.left(size), &song);
  }

}
