/*
 * Strawberry Music Player
 * Copyright 2027, Strawberrytag contributors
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

#include <algorithm>

#include <QByteArray>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutexLocker>
#include <QSaveFile>

#include "core/logging.h"
#include "tagtable/tagmultivalues.h"
#include "tagtable/tagtableeditor.h"
#include "songref.h"
#include "tagchangejournal.h"
#include "tagchangevalues.h"

using namespace Qt::Literals::StringLiterals;

namespace {

constexpr char kExtension[] = ".json";

QJsonObject ToJson(const QMap<QString, QStringList> &values) {
  QJsonObject object;
  for (auto it = values.constBegin(); it != values.constEnd(); ++it) object[it.key()] = QJsonArray::fromStringList(it.value());
  return object;
}

QStringList ToStrings(const QJsonValue &value) {
  QStringList list;
  const QJsonArray array = value.toArray();
  for (const QJsonValue &entry : array) list << entry.toString();
  return list;
}

QMap<QString, QStringList> ToValues(const QJsonValue &value) {
  QMap<QString, QStringList> values;
  const QJsonObject object = value.toObject();
  for (auto it = object.begin(); it != object.end(); ++it) values.insert(it.key(), ToStrings(it.value()));
  return values;
}

}  // namespace

TagChangeJournal::TagChangeJournal(const QString &directory, QObject *parent) : QObject(parent), directory_(directory), active_(false), last_name_(0) {}

QMap<QString, QStringList> TagChangeJournal::Values(const Song &song, const QMap<QString, QStringList> &properties) {

  QMap<QString, QStringList> values = TagChangeValues::FromTableSong(TagTableEditor::TableSong(song, properties));
  values.remove(u"filename"_s);
  // In other formats the apps use different fields for it.
  if (TagMultiValues::PropertyKey(song.filetype(), u"performer"_s) != "PERFORMER"_L1) values.remove(u"performer"_s);
  return values;

}

QString TagChangeJournal::Started(const QString &filename, const Song &song, const QMap<QString, QStringList> &properties) {

  Entry entry;
  entry.filename = filename;
  entry.before = Values(song, properties);
  entry.keys = SongRef::FromSong(song).keys;
  const QMutexLocker l(&mutex_);
  // The clock can be set back, the order has to be right anyway.
  last_name_ = std::max(last_name_ + 1, QDateTime::currentMSecsSinceEpoch());
  entry.name = QString::number(last_name_).rightJustified(15, u'0') + QLatin1String(kExtension);
  running_.insert(entry.name, entry);
  Save(entry);
  return entry.name;

}

void TagChangeJournal::Finished(const QString &name, const QString &filename, const Song &song, const QMap<QString, QStringList> &properties, const Cover cover) {

  {
    const QMutexLocker l(&mutex_);
    Entry entry = running_.take(name);
    if (entry.name.isEmpty() || entry.filename != filename) return;
    // The file can't be read now: it's checked later.
    if (!song.is_valid()) return;
    entry.after = Values(song, properties);
    entry.cover = cover;
    entry.done = true;
    if (entry.after == entry.before && cover == Cover::Unchanged) {
      QFile::remove(directory_ + u'/' + name);
      return;
    }
    const QStringList keys = SongRef::FromSong(song).keys;
    for (qsizetype i = keys.count() - 1; i >= 0; --i) {
      entry.keys.removeAll(keys.at(i));
      entry.keys.prepend(keys.at(i));
    }
    if (!Save(entry)) return;
  }
  Q_EMIT Added();

}

bool TagChangeJournal::Save(const Entry &entry) const {

  const QJsonObject object{{"file"_L1, entry.filename}, {"k"_L1, QJsonArray::fromStringList(entry.keys)}, {"before"_L1, ToJson(entry.before)}, {"after"_L1, ToJson(entry.after)}, {"cover"_L1, static_cast<int>(entry.cover)}, {"done"_L1, entry.done}};
  const QByteArray data = QJsonDocument(object).toJson(QJsonDocument::Compact);
  QDir().mkpath(directory_);
  QSaveFile file(directory_ + u'/' + entry.name);
  if (file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit()) return true;
  qLog(Error) << "Could not keep the tag change for the sync:" << file.errorString();
  return false;

}

QList<TagChangeJournal::Entry> TagChangeJournal::Entries() const {

  const QMutexLocker l(&mutex_);
  QList<Entry> entries;
  const QStringList names = QDir(directory_).entryList(QStringList() << u'*' + QLatin1String(kExtension), QDir::Files, QDir::Name);
  for (const QString &name : names) {
    if (running_.contains(name)) continue;
    QFile file(directory_ + u'/' + name);
    if (!file.open(QIODevice::ReadOnly)) continue;
    const QJsonObject object = QJsonDocument::fromJson(file.readAll()).object();
    Entry entry;
    entry.name = name;
    entry.filename = object["file"_L1].toString();
    entry.keys = ToStrings(object["k"_L1]);
    entry.before = ToValues(object["before"_L1]);
    entry.after = ToValues(object["after"_L1]);
    const int cover = object["cover"_L1].toInt();
    entry.cover = cover == static_cast<int>(Cover::Set) ? Cover::Set : cover == static_cast<int>(Cover::Removed) ? Cover::Removed : Cover::Unchanged;
    entry.done = object["done"_L1].toBool();
    entries << entry;
  }
  return entries;

}

void TagChangeJournal::Remove(const QString &name) {
  const QMutexLocker l(&mutex_);
  QFile::remove(directory_ + u'/' + name);
}

void TagChangeJournal::RemoveFields(const Entry &entry, const QStringList &fields) {

  Entry rest = entry;
  for (const QString &field : fields) {
    rest.before.remove(field);
    rest.after.remove(field);
  }
  const QMutexLocker l(&mutex_);
  if (rest.done && rest.before == rest.after && rest.cover == Cover::Unchanged) QFile::remove(directory_ + u'/' + rest.name);
  else Save(rest);

}
