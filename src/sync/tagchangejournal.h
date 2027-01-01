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

#ifndef TAGCHANGEJOURNAL_H
#define TAGCHANGEJOURNAL_H

#include <atomic>

#include <QObject>
#include <QList>
#include <QMap>
#include <QMutex>
#include <QSet>
#include <QString>
#include <QStringList>

#include "tagger/tagwriteobserver.h"

// Keeps every tag change in a small file of its own before the music file is written, so it isn't lost when the program ends meanwhile, until
// TagSyncModule takes it. The same as TagJournal.kt of the Android app. Can be used in any thread. An error here never stops the saving of the tags.
class TagChangeJournal : public QObject, public TagWriteObserver {
  Q_OBJECT

 public:
  explicit TagChangeJournal(const QString &directory, QObject *parent = nullptr);

  struct Entry {
    QString name;
    QString filename;  // The music file.
    QStringList keys;  // Of the song before and after the change, also when the collection never saw one of them.
    QMap<QString, QStringList> before;
    QMap<QString, QStringList> after;
    Cover cover = Cover::Unchanged;
    bool done = false;  // False when it isn't known whether the file was written.
  };

  void set_active(const bool active) { active_ = active; }
  bool active() const override { return active_; }
  QString Started(const QString &filename, const Song &song, const QMap<QString, QStringList> &properties) override;
  void Finished(const QString &name, const QString &filename, const Song &song, const QMap<QString, QStringList> &properties, const Cover cover) override;

  // The oldest first, without the files that are being written now.
  QList<Entry> Entries() const;
  void Remove(const QString &name);
  // These fields of the entry are settled already.
  void RemoveFields(const Entry &entry, const QStringList &fields);
  // When the change was made, by the clock of the computer.
  static qint64 Time(const Entry &entry) { return entry.name.section(u'.', 0, 0).toLongLong(); }

  // The values that count for the sync. The file name isn't one of them, the tagger doesn't rename files.
  static QMap<QString, QStringList> Values(const Song &song, const QMap<QString, QStringList> &properties);

 Q_SIGNALS:
  void Added();

 private:
  bool Save(const Entry &entry) const;

 private:
  QString directory_;
  std::atomic<bool> active_;
  mutable QMutex mutex_;
  QMap<QString, Entry> running_;
  qint64 last_name_;
};

#endif  // TAGCHANGEJOURNAL_H
