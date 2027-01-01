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

#include <utility>

#include <QDir>
#include <QFileInfo>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>

#include "core/logging.h"
#include "core/standardpaths.h"
#include "syncstate.h"

using namespace Qt::Literals::StringLiterals;

namespace {

bool Run(QSqlQuery &q) {
  if (q.exec()) return true;
  qLog(Error) << "Sync state:" << q.lastError().text() << q.lastQuery();
  return false;
}

}  // namespace

SyncState::SyncState(const QString &filename)
    : filename_(filename),
      connection_name_(u"sync_state_"_s + QUuid::createUuid().toString(QUuid::Id128)),
      open_(false) {

  if (filename_.isEmpty()) {
    filename_ = StandardPaths::WritableLocation(StandardPaths::StandardLocation::AppLocalDataLocation) + u'/' + QLatin1String(kFileName);
  }

}

SyncState::~SyncState() {
  Close();
}

QSqlDatabase SyncState::db() const {
  return QSqlDatabase::database(connection_name_, false);
}

QSqlQuery &SyncState::Prepared(const QString &statement) {

  auto it = prepared_.find(statement);
  if (it == prepared_.end()) {
    QSqlQuery q(db());
    q.prepare(statement);
    it = prepared_.emplace(statement, std::move(q)).first;
  }
  return it->second;

}

bool SyncState::Open(QString *error) {

  if (open_) return true;

  {
    QDir().mkpath(QFileInfo(filename_).absolutePath());
    QSqlDatabase db = QSqlDatabase::addDatabase(u"QSQLITE"_s, connection_name_);
    db.setConnectOptions(u"QSQLITE_BUSY_TIMEOUT=5000"_s);
    db.setDatabaseName(filename_);
    if (!db.open()) {
      if (error) *error = db.lastError().text();
    }
    else {
      QSqlQuery q(db);
      // With the write-ahead log, synchronous NORMAL can't damage the database, and saving small changes doesn't wait for the disk.
      open_ = q.exec(u"PRAGMA journal_mode = WAL"_s) && q.exec(u"PRAGMA synchronous = NORMAL"_s) &&
              q.exec(u"CREATE TABLE IF NOT EXISTS sync_schema (module TEXT PRIMARY KEY, version INTEGER NOT NULL)"_s) &&
              q.exec(u"CREATE TABLE IF NOT EXISTS sync_values (key TEXT PRIMARY KEY, value TEXT NOT NULL)"_s) &&
              q.exec(u"CREATE TABLE IF NOT EXISTS sync_files (name TEXT PRIMARY KEY, seq INTEGER NOT NULL, hash BLOB NOT NULL)"_s);
      if (!open_ && error) *error = q.lastError().text();
    }
  }
  if (!open_) {
    { QSqlDatabase db = this->db(); db.close(); }
    QSqlDatabase::removeDatabase(connection_name_);
  }
  return open_;

}

void SyncState::Close() {

  if (!open_) return;
  open_ = false;
  prepared_.clear();
  { QSqlDatabase db = this->db(); db.close(); }
  QSqlDatabase::removeDatabase(connection_name_);

}

bool SyncState::EnsureSchema(const QString &module, const QList<QStringList> &steps, QString *error) {

  QSqlQuery q(db());
  q.prepare(u"SELECT version FROM sync_schema WHERE module = ?"_s);
  q.addBindValue(module);
  if (!Run(q)) {
    if (error) *error = q.lastError().text();
    return false;
  }
  const qsizetype version = q.next() ? q.value(0).toLongLong() : 0;
  q.finish();
  if (version > steps.count()) {
    if (error) *error = u"The tables of %1 were made by a newer version."_s.arg(module);
    return false;
  }
  if (version == steps.count()) return true;

  Transaction transaction(*this);
  for (qsizetype i = version; i < steps.count(); ++i) {
    for (const QString &statement : steps[i]) {
      if (!q.exec(statement)) {
        if (error) *error = q.lastError().text();
        return false;
      }
    }
  }
  q.prepare(u"INSERT OR REPLACE INTO sync_schema (module, version) VALUES (?, ?)"_s);
  q.addBindValue(module);
  q.addBindValue(static_cast<qlonglong>(steps.count()));
  if (!Run(q) || !transaction.Commit()) {
    if (error) *error = q.lastError().text();
    return false;
  }
  return true;

}

QString SyncState::Value(const QString &key, const QString &default_value) const {

  QSqlQuery q(db());
  q.prepare(u"SELECT value FROM sync_values WHERE key = ?"_s);
  q.addBindValue(key);
  return Run(q) && q.next() ? q.value(0).toString() : default_value;

}

bool SyncState::SetValue(const QString &key, const QString &value) {

  QSqlQuery q(db());
  q.prepare(u"INSERT OR REPLACE INTO sync_values (key, value) VALUES (?, ?)"_s);
  q.addBindValue(key);
  // A null string would be stored as NULL.
  q.addBindValue(value.isNull() ? u""_s : value);
  return Run(q);

}

qint64 SyncState::ReserveSeq(const QString &name, const QByteArray &content_hash) {

  QSqlQuery q(db());
  q.prepare(u"SELECT seq, hash FROM sync_files WHERE name = ?"_s);
  q.addBindValue(name);
  if (!Run(q)) return -1;
  qint64 seq = 0;
  if (q.next()) {
    seq = q.value(0).toLongLong();
    if (q.value(1).toByteArray() == content_hash) return seq;
  }
  q.finish();

  ++seq;
  q.prepare(u"INSERT OR REPLACE INTO sync_files (name, seq, hash) VALUES (?, ?, ?)"_s);
  q.addBindValue(name);
  q.addBindValue(seq);
  q.addBindValue(content_hash);
  return Run(q) ? seq : -1;

}

bool SyncState::ForgetSeqs(const QString &prefix) {

  QSqlQuery q(db());
  q.prepare(u"DELETE FROM sync_files WHERE substr(name, 1, ?) = ?"_s);
  q.addBindValue(static_cast<int>(prefix.length()));
  // A null string would be NULL, which is never equal.
  q.addBindValue(prefix.isNull() ? u""_s : prefix);
  return Run(q);

}

SyncState::Transaction::Transaction(const SyncState &state) : db_(state.db()), active_(db_.transaction()) {}

SyncState::Transaction::~Transaction() {
  if (active_) db_.rollback();
}

bool SyncState::Transaction::Commit() {

  if (!active_) return false;
  if (!db_.commit()) return false;
  active_ = false;
  return true;

}
