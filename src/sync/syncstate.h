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

#ifndef SYNCSTATE_H
#define SYNCSTATE_H

#include <map>

#include <QtGlobal>
#include <QByteArray>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QString>
#include <QStringList>

// What the sync has to remember on this device, in a database of its own (quavel-sync.db): the collection database can also be used by Strawberry.
// Each content adds its tables with EnsureSchema(). Only used in the thread that made it.
class SyncState {
 public:
  explicit SyncState(const QString &filename = QString());
  ~SyncState();

  static constexpr char kFileName[] = "quavel-sync.db";

  bool Open(QString *error);
  void Close();
  bool is_open() const { return open_; }
  QSqlDatabase db() const;
  // Prepared once, for statements that run for every song.
  QSqlQuery &Prepared(const QString &statement);

  // Brings the tables of a module up to date. Each step is a list of SQL statements, steps that already ran are skipped, so a released step is
  // never changed, only new ones are added behind it. Fails when a newer version made the tables.
  bool EnsureSchema(const QString &module, const QList<QStringList> &steps, QString *error);

  QString Value(const QString &key, const QString &default_value = QString()) const;
  bool SetValue(const QString &key, const QString &value);

  // The seq for writing this content to the file name of the own device: a new one when the content changed, otherwise the last one. It's saved
  // before the file is written, so after a crash in between the folder never has a higher one than this device knows. -1 on error.
  qint64 ReserveSeq(const QString &name, const QByteArray &content_hash);
  // For a new device id, which starts with no files. Only the files that start with prefix, for a content that was turned off back then.
  bool ForgetSeqs(const QString &prefix = QString());

  // Undoes everything since the constructor, unless it's committed.
  class Transaction {
   public:
    explicit Transaction(const SyncState &state);
    ~Transaction();
    bool Commit();

   private:
    Q_DISABLE_COPY(Transaction)
    QSqlDatabase db_;
    bool active_;
  };

 private:
  Q_DISABLE_COPY(SyncState)
  QString filename_;
  QString connection_name_;
  bool open_;
  std::map<QString, QSqlQuery> prepared_;
};

#endif  // SYNCSTATE_H
