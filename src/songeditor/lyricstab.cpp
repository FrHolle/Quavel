/*
 * Strawberry Music Player
 * Copyright 2026, Jonas Kvinge <jonas@jkvinge.net>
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

#include "config.h"

#include <optional>

#include <QObject>
#include <QWidget>
#include <QLabel>
#include <QComboBox>
#include <QPushButton>
#include <QString>
#include <QStringList>
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QIODevice>
#include <QMessageBox>
#include <QSaveFile>
#include <QTextCursor>

#include "core/song.h"
#include "utilities/lrcutils.h"
#include "utilities/strutils.h"
#include "utilities/textencodingutils.h"
#include "utilities/transcriptutils.h"
#include "widgets/textedit.h"
#include "lyricssearchtype.h"
#include "lyricstab.h"
#include "ui_lyricstab.h"

using namespace Qt::Literals::StringLiterals;

LyricsTab::LyricsTab(const bool synced, QWidget *parent)
    : QWidget(parent),
      synced_(synced),
      ui_(new Ui_LyricsTab),
      song_length_ms_(0) {

  ui_->setupUi(this);

  // The object name of the editor is the field ID used by the editors.
  ui_->lyrics->setObjectName(field_id());
  ui_->label_lyrics->hide();

  // Where to save the lyrics, items are enabled per song depending on what the song supports.
  ui_->storage->addItem(tr("Database"), static_cast<int>(Song::StorageType::Database));
  ui_->storage->addItem(tr("Tag"), static_cast<int>(Song::StorageType::Tag));
  if (synced_) {
    ui_->storage->addItem(tr("LRC file"), static_cast<int>(Song::StorageType::File));
    ui_->label_storage->setText(tr("Save synced lyrics to"));
    ui_->storage->setAccessibleName(tr("Save synced lyrics to"));
    ui_->storage->setAccessibleDescription(tr("Where the synchronized lyrics are saved: the collection database only, the tags of the file or an LRC file next to it"));
    ui_->storage->setToolTip(tr("Save the synchronized lyrics to the collection database only, to the tags of the file or to an LRC file next to it"));
  }
  else {
    ui_->storage->setToolTip(tr("Save the lyrics to the collection database only or to the tags of the file"));
  }

  // The search controls are the same in both tabs, the editors keep them in sync.
  ui_->search_type->addItem(tr("Lyrics"), static_cast<int>(LyricsSearchType::Lyrics));
  ui_->search_type->addItem(tr("Synced lyrics"), static_cast<int>(LyricsSearchType::SyncedLyrics));
  ui_->search_type->addItem(tr("Both lyrics and synced lyrics"), static_cast<int>(LyricsSearchType::Both));
  QObject::connect(ui_->search_type, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &LyricsTab::SearchTypeChanged);

  ui_->import_lyrics->setToolTip(synced_ ? tr("Import an LRC file or a transcript (SRT or WebVTT) with times") : tr("Import a text file, an LRC file or a transcript (SRT or WebVTT) without its times"));
  ui_->export_lyrics->setToolTip(synced_ ? tr("Export to an LRC file, a transcript (SRT or WebVTT) or a text file") : tr("Export to a text file"));
  QObject::connect(ui_->import_lyrics, &QPushButton::clicked, this, &LyricsTab::ImportLyrics);
  QObject::connect(ui_->export_lyrics, &QPushButton::clicked, this, &LyricsTab::ExportLyrics);
  QObject::connect(ui_->lyrics, &QPlainTextEdit::textChanged, this, &LyricsTab::UpdateExport);
  SetSong(QString(), 0);

  QObject::connect(ui_->fetch, &QPushButton::clicked, this, &LyricsTab::FetchLyrics);
  QObject::connect(ui_->search, &QPushButton::clicked, this, &LyricsTab::SearchLyrics);
  // The editors block the signals while setting the current index, so only changes by the user are emitted.
  QObject::connect(ui_->storage, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &LyricsTab::StorageChanged);

}

LyricsTab::~LyricsTab() {
  delete ui_;
}

QString LyricsTab::field_id() const {
  return synced_ ? u"synced_lyrics"_s : u"lyrics"_s;
}

TextEdit *LyricsTab::lyrics() const { return ui_->lyrics; }
QLabel *LyricsTab::label() const { return ui_->label_lyrics; }
QComboBox *LyricsTab::storage() const { return ui_->storage; }
QComboBox *LyricsTab::search_type() const { return ui_->search_type; }
QPushButton *LyricsTab::fetch_button() const { return ui_->fetch; }
QPushButton *LyricsTab::search_button() const { return ui_->search; }
QLabel *LyricsTab::status() const { return ui_->status; }

void LyricsTab::SetSong(const QString &filename, const qint64 length_ms) {

  song_filename_ = filename;
  song_length_ms_ = length_ms;
  ui_->import_lyrics->setEnabled(!filename.isEmpty() && ui_->lyrics->isEnabled());
  UpdateExport();

}

void LyricsTab::UpdateExport() {
  ui_->export_lyrics->setEnabled(!song_filename_.isEmpty() && !ui_->lyrics->document()->isEmpty());
}

QString LyricsTab::ImportedLyrics(const QString &text, const bool synced) {

  const QString lrc = Utilities::TranscriptToLRC(text);
  if (!synced) return Utilities::LRCToText(lrc.isEmpty() ? text : lrc).trimmed();
  if (!lrc.isEmpty()) return lrc;
  const std::optional<Utilities::LRCLines> lines = Utilities::ParseLRC(text);
  return lines.has_value() && !lines->isEmpty() ? text.trimmed() : QString();

}

void LyricsTab::ImportLyrics() {

  const QString patterns = u"*.lrc *.srt *.vtt"_s + (synced_ ? QString() : u" *.txt"_s);
  const QString filename = QFileDialog::getOpenFileName(this, tr("Import lyrics"), QFileInfo(song_filename_).path(), tr("Lyrics and transcripts") + " ("_L1 + patterns + ");;"_L1 + tr("All files") + " (*)"_L1);
  if (filename.isEmpty()) return;

  // Read at most one byte more than the limit, so a larger file isn't read into memory.
  QFile file(filename);
  QByteArray file_data;
  if (QFileInfo(filename).isFile() && file.open(QIODevice::ReadOnly)) {
    file_data = file.read(Utilities::kMaxTranscriptFileSize + 1);
  }
  if (!file.isOpen()) {
    QMessageBox::warning(this, tr("Import lyrics"), Utilities::PlainTextForRichWidget(tr("Could not read the file %1.").arg(QDir::toNativeSeparators(filename))));
    return;
  }
  if (file_data.size() > Utilities::kMaxTranscriptFileSize) {
    QMessageBox::warning(this, tr("Import lyrics"), Utilities::PlainTextForRichWidget(tr("The file %1 is too large.").arg(QDir::toNativeSeparators(filename))));
    return;
  }
  const QString lyrics = ImportedLyrics(Utilities::TextFromData(file_data), synced_);
  if (lyrics.isEmpty()) {
    QMessageBox::warning(this, tr("Import lyrics"), Utilities::PlainTextForRichWidget(synced_ ? tr("The file %1 has no lyrics with times.").arg(QDir::toNativeSeparators(filename)) : tr("The file %1 has no lyrics.").arg(QDir::toNativeSeparators(filename))));
    return;
  }

  // Replaced like by typing, so it can be undone, and it's only saved with the dialog.
  QTextCursor cursor(ui_->lyrics->document());
  cursor.select(QTextCursor::Document);
  cursor.insertText(lyrics);

}

void LyricsTab::ExportLyrics() {

  const QString lyrics = ui_->lyrics->toPlainText();
  const QString filter_lrc = tr("LRC file") + " (*.lrc)"_L1;
  const QString filter_srt = tr("SRT transcript") + " (*.srt)"_L1;
  const QString filter_vtt = tr("WebVTT transcript") + " (*.vtt)"_L1;
  const QString filter_text = tr("Text file") + " (*.txt)"_L1;
  const std::optional<Utilities::LRCLines> lines = Utilities::ParseLRC(lyrics);
  QStringList filters;
  // Lyrics without times can only be exported as text.
  if (synced_ && lines.has_value() && !lines->isEmpty()) filters << filter_srt << filter_vtt << filter_lrc;
  filters << filter_text;

  const QFileInfo song_fileinfo(song_filename_);
  QString selected_filter = filters.first();
  const QString extension = selected_filter == filter_text ? u".txt"_s : u".srt"_s;
  QString filename = QFileDialog::getSaveFileName(this, tr("Export lyrics"), song_fileinfo.path() + u'/' + song_fileinfo.completeBaseName() + extension, filters.join(";;"_L1), &selected_filter);
  if (filename.isEmpty()) return;

  // The extension decides about the format, the filter is only used when there is none.
  QString suffix = QFileInfo(filename).suffix().toLower();
  if (suffix != "srt"_L1 && suffix != "vtt"_L1 && suffix != "lrc"_L1 && suffix != "txt"_L1) {
    suffix = selected_filter == filter_srt ? u"srt"_s : selected_filter == filter_vtt ? u"vtt"_s : selected_filter == filter_lrc ? u"lrc"_s : u"txt"_s;
    filename += u'.' + suffix;
    // The file dialog only asked for the name without the extension.
    if (QFile::exists(filename) && QMessageBox::question(this, tr("Export lyrics"), Utilities::PlainTextForRichWidget(tr("The file %1 exists already. Replace it?").arg(QDir::toNativeSeparators(filename)))) != QMessageBox::Yes) return;
  }

  QString text;
  if (suffix == "srt"_L1) text = Utilities::LRCToSRT(lyrics, song_length_ms_);
  else if (suffix == "vtt"_L1) text = Utilities::LRCToVTT(lyrics, song_length_ms_);
  else if (suffix == "lrc"_L1) text = filters.contains(filter_lrc) ? lyrics : QString();
  else text = Utilities::LRCToText(lyrics);
  if (text.isEmpty()) {
    QMessageBox::warning(this, tr("Export lyrics"), tr("Lyrics without times can only be exported as text."));
    return;
  }

  QSaveFile file(filename);
  const QByteArray file_data = text.toUtf8();
  if (!file.open(QIODevice::WriteOnly) || file.write(file_data) != file_data.size() || !file.commit()) {
    QMessageBox::warning(this, tr("Export lyrics"), Utilities::PlainTextForRichWidget(tr("Could not write the file %1.").arg(QDir::toNativeSeparators(filename))));
  }

}
