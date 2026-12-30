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

#include "tagsourcedialog.h"

#include <algorithm>

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QSplitter>
#include <QComboBox>
#include <QLineEdit>
#include <QLabel>
#include <QPushButton>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QHeaderView>
#include <QCheckBox>
#include <QGroupBox>
#include <QDialogButtonBox>
#include <QImage>
#include <QPixmap>
#include <QSet>
#include <QTime>
#include <QDropEvent>
#include <QFileInfo>
#include <QDir>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QTimer>
#include <QFont>
#include <QMenu>
#include <QAction>
#include <QEvent>
#include <QApplication>
#include <functional>
#include <limits>

#include "core/settings.h"
#include "utilities/strutils.h"
#include "credentialsmanager/credentialsmanager.h"

using namespace Qt::Literals::StringLiterals;

namespace {

constexpr char kSettingsGroup[] = "TagTableSources";
// The service name of the Discogs personal access token in the system keyring.
constexpr char kDiscogsCredentialsService[] = "discogs_token";
constexpr int kCoverSize = 140;
// The data of the items of the assignment: the row of the file, the index of the track, the index in the files without a track.
constexpr int kRowRole = Qt::UserRole;
constexpr int kTrackRole = Qt::UserRole + 1;
constexpr int kUnassignedRole = Qt::UserRole + 2;

// Selects the whole text when the line edit gets the focus, also by a click, so pasting replaces the text.
class SelectAllOnFocus : public QObject {
 public:
  explicit SelectAllOnFocus(QLineEdit *lineedit) : QObject(lineedit), lineedit_(lineedit) {}

 protected:
  bool eventFilter(QObject *object, QEvent *event) override {
    if (object == lineedit_ && event->type() == QEvent::FocusIn) {
      // The click which gave the focus sets the cursor after this event, the text is selected after it.
      QTimer::singleShot(0, lineedit_, [lineedit = lineedit_]() { lineedit->selectAll(); });
    }
    return QObject::eventFilter(object, event);
  }

 private:
  QLineEdit *lineedit_;
};

QString PrettyLength(const qint64 msec) {
  if (msec <= 0) return QString();
  const qint64 seconds = msec / 1000;
  return u"%1:%2"_s.arg(static_cast<int>(seconds / 60)).arg(static_cast<int>(seconds % 60), 2, 10, QLatin1Char('0'));
}

// A tree where a file can be dragged onto another track or file, their files are swapped.
class AssignmentTree : public QTreeWidget {
 public:
  explicit AssignmentTree(QWidget *parent) : QTreeWidget(parent) {
    setDragDropMode(QAbstractItemView::InternalMove);
    setDefaultDropAction(Qt::MoveAction);
    setDragEnabled(true);
    setAcceptDrops(true);
    setDropIndicatorShown(true);
  }
  std::function<void(QTreeWidgetItem *source, QTreeWidgetItem *target)> dropped;

 protected:
  void dropEvent(QDropEvent *e) override {
    // The items are not moved by the tree, the files of the dragged item and the item below the mouse are swapped instead.
    QTreeWidgetItem *source = currentItem();
    QTreeWidgetItem *target = itemAt(e->position().toPoint());
    e->ignore();
    stopAutoScroll();
    if (source && target && source != target && dropped) dropped(source, target);
  }
};

QString FilePath(const TagTableModel *model, const int row) {
  return model->entry(row).current.url().toLocalFile();
}

// Puts the rows into the free slots of the tracks in order, the rows without a free track are not assigned.
void FillFreeTracks(TagSourceDialog::Assignment *assignment, const QList<int> &track_indices, const QList<int> &rows) {
  qsizetype next = 0;
  for (const int row : rows) {
    while (next < track_indices.count() && assignment->track_rows.at(track_indices.at(next)) >= 0) ++next;
    if (next < track_indices.count()) {
      assignment->track_rows[track_indices.at(next)] = row;
    }
    else {
      assignment->unassigned << row;
    }
  }
}

}  // namespace

TagSourceDialog::TagSourceDialog(QNetworkAccessManager *network, CredentialsManager *credentials_manager, TagTableModel *model, const QList<int> &rows, QWidget *parent)
    : QDialog(parent),
      credentials_manager_(credentials_manager),
      save_token_failed_(false),
      search_(new TagSourceSearch(network, this)),
      model_(model),
      rows_(rows),
      disc_(0),
      match_method_(MatchMethod::Duration),
      release_loaded_(false),
      release_loading_(false),
      found_track_index_(-1),
      combobox_source_(new QComboBox(this)),
      lineedit_artist_(new QLineEdit(this)),
      lineedit_album_(new QLineEdit(this)),
      lineedit_title_(new QLineEdit(this)),
      button_search_(new QPushButton(tr("Search"), this)),
      label_discogs_token_(new QLabel(tr("Discogs token:"), this)),
      lineedit_discogs_token_(new QLineEdit(this)),
      label_discogs_hint_(new QLabel(tr("A Discogs personal access token is needed, it can be created on discogs.com under Settings - Developers."), this)),
      checkbox_show_discogs_token_(new QCheckBox(tr("Show token"), this)),
      tree_releases_(new QTreeWidget(this)),
      label_disc_(new QLabel(tr("Tracks of:"), this)),
      combobox_disc_(new QComboBox(this)),
      tree_assignment_(new AssignmentTree(this)),
      checkbox_cover_(new QCheckBox(tr("Apply the cover"), this)),
      checkbox_embed_cover_(new QCheckBox(tr("Embed the cover in the files"), this)),
      checkbox_cover_file_(new QCheckBox(tr("Save the cover as cover file in the album directory"), this)),
      label_cover_(new QLabel(this)),
      label_status_(new QLabel(this)),
      button_box_(new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this)) {

  setWindowTitle(tr("Tag sources"));
  setWindowFlags(windowFlags() | Qt::WindowMaximizeButtonHint);
  resize(1100, 720);

  QVBoxLayout *layout = new QVBoxLayout(this);

  // Search
  QGridLayout *search_layout = new QGridLayout;
  combobox_source_->addItem(TagSourceSearch::SourceName(TagSourceSearch::Source::MusicBrainz), static_cast<int>(TagSourceSearch::Source::MusicBrainz));
  combobox_source_->addItem(TagSourceSearch::SourceName(TagSourceSearch::Source::Discogs), static_cast<int>(TagSourceSearch::Source::Discogs));
  search_layout->addWidget(new QLabel(tr("Source:"), this), 0, 0);
  search_layout->addWidget(combobox_source_, 0, 1);
  search_layout->addWidget(new QLabel(tr("Artist:"), this), 0, 2);
  search_layout->addWidget(lineedit_artist_, 0, 3);
  search_layout->addWidget(new QLabel(tr("Album:"), this), 0, 4);
  search_layout->addWidget(lineedit_album_, 0, 5);
  search_layout->addWidget(new QLabel(tr("Title:"), this), 0, 6);
  search_layout->addWidget(lineedit_title_, 0, 7);
  search_layout->addWidget(button_search_, 0, 8);
  lineedit_title_->setPlaceholderText(tr("optional"));
  lineedit_title_->setToolTip(tr("Finds the releases containing a track with this title, for example when the release has more tracks than files are selected."));
  search_layout->addWidget(label_discogs_token_, 1, 0);
  lineedit_discogs_token_->setEchoMode(QLineEdit::Password);
  lineedit_discogs_token_->setToolTip(tr("The token is stored in the system keyring."));
  lineedit_discogs_token_->setClearButtonEnabled(true);
  // The saved token is hidden in the field, a token pasted into it would be added to the saved one, so the whole token is selected when the field gets the focus and pasting replaces it.
  lineedit_discogs_token_->installEventFilter(new SelectAllOnFocus(lineedit_discogs_token_));
  search_layout->addWidget(lineedit_discogs_token_, 1, 1, 1, 3);
  search_layout->addWidget(checkbox_show_discogs_token_, 1, 4);
  QObject::connect(checkbox_show_discogs_token_, &QCheckBox::toggled, this, [this](const bool show) {
    lineedit_discogs_token_->setEchoMode(show ? QLineEdit::Normal : QLineEdit::Password);
  });
  // The token is only shown for a moment: it's hidden again when the field is left, except to the checkbox, and when a search starts.
  QObject::connect(lineedit_discogs_token_, &QLineEdit::editingFinished, this, [this]() {
    if (QApplication::focusWidget() != checkbox_show_discogs_token_) checkbox_show_discogs_token_->setChecked(false);
  });
  label_discogs_hint_->setWordWrap(true);
  search_layout->addWidget(label_discogs_hint_, 1, 5, 1, 4);
  search_layout->setColumnStretch(3, 1);
  search_layout->setColumnStretch(5, 1);
  search_layout->setColumnStretch(7, 1);
  layout->addLayout(search_layout);

  // Releases and tracks
  tree_releases_->setAccessibleName(tr("Found releases"));
  tree_releases_->setRootIsDecorated(false);
  tree_releases_->setAlternatingRowColors(true);
  tree_releases_->setHeaderLabels(QStringList() << tr("Release") << tr("Artist") << tr("Year") << tr("Country") << tr("Format") << tr("Tracks") << tr("Label") << tr("Found track"));
  tree_releases_->setColumnHidden(7, true);
  tree_releases_->header()->setSectionResizeMode(QHeaderView::Interactive);
  tree_releases_->setColumnWidth(0, 260);
  tree_releases_->setColumnWidth(1, 180);

  QWidget *assignment_widget = new QWidget(this);
  QVBoxLayout *assignment_layout = new QVBoxLayout(assignment_widget);
  assignment_layout->setContentsMargins(0, 0, 0, 0);
  tree_assignment_->setAccessibleName(tr("Assignment of the tracks to the files"));
  tree_assignment_->setRootIsDecorated(false);
  tree_assignment_->setAlternatingRowColors(true);
  tree_assignment_->setHeaderLabels(QStringList() << tr("File") << tr("Track") << tr("Title") << tr("Artist") << tr("Length"));
  tree_assignment_->header()->setSectionResizeMode(QHeaderView::Interactive);
  tree_assignment_->setColumnWidth(0, 300);
  tree_assignment_->setColumnWidth(1, 60);
  tree_assignment_->setColumnWidth(2, 260);
  assignment_layout->addWidget(tree_assignment_);
  QHBoxLayout *order_layout = new QHBoxLayout;
  QPushButton *button_up = new QPushButton(tr("Move up"), this);
  QPushButton *button_down = new QPushButton(tr("Move down"), this);
  QPushButton *button_match_track = new QPushButton(tr("Match by track number"), this);
  QPushButton *button_match_order = new QPushButton(tr("Match in order"), this);
  QPushButton *button_match_duration = new QPushButton(tr("Match by length"), this);
  QPushButton *button_match_title = new QPushButton(tr("Match by title"), this);
  button_match_title->setToolTip(tr("Assigns each file the track whose title is the title of the file or is contained in its file name, the other files get no track."));
  button_up->setToolTip(tr("Swaps the file of the selected line with the line above, also with a track without a file."));
  button_down->setToolTip(tr("Swaps the file of the selected line with the line below, also with a track without a file."));
  button_match_track->setToolTip(tr("Assigns each file the track with the same disc and track number."));
  button_match_order->setToolTip(tr("Assigns the files sorted by file name to the shown tracks in order."));
  button_match_duration->setToolTip(tr("Assigns the files to the shown tracks with the closest lengths."));
  combobox_disc_->setToolTip(tr("Only the tracks of this disc are shown and assigned, for example when only the files of the second disc are selected."));
  order_layout->addWidget(button_up);
  order_layout->addWidget(button_down);
  order_layout->addStretch();
  order_layout->addWidget(label_disc_);
  order_layout->addWidget(combobox_disc_);
  order_layout->addWidget(button_match_track);
  order_layout->addWidget(button_match_order);
  order_layout->addWidget(button_match_duration);
  order_layout->addWidget(button_match_title);
  assignment_layout->addLayout(order_layout);

  QSplitter *splitter = new QSplitter(Qt::Vertical, this);
  splitter->addWidget(tree_releases_);
  splitter->addWidget(assignment_widget);
  splitter->setStretchFactor(0, 1);
  splitter->setStretchFactor(1, 2);
  layout->addWidget(splitter, 1);

  // Fields and cover
  QHBoxLayout *options_layout = new QHBoxLayout;
  QGroupBox *group_fields = new QGroupBox(tr("Fields to apply:"), this);
  QGridLayout *fields_layout = new QGridLayout(group_fields);
  const QStringList fields = {u"title"_s, u"artist"_s, u"album"_s, u"albumartist"_s, u"track"_s, u"disc"_s, u"year"_s, u"genre"_s};
  for (int i = 0; i < fields.count(); ++i) {
    QCheckBox *checkbox = new QCheckBox(TagTableModel::FieldTitle(fields.at(i)), group_fields);
    checkbox->setChecked(true);
    fields_layout->addWidget(checkbox, i / 4, i % 4);
    field_checkboxes_.insert(fields.at(i), checkbox);
  }
  options_layout->addWidget(group_fields, 1);

  QGroupBox *group_cover = new QGroupBox(tr("Cover"), this);
  QHBoxLayout *cover_layout = new QHBoxLayout(group_cover);
  label_cover_->setFixedSize(kCoverSize, kCoverSize);
  label_cover_->setAlignment(Qt::AlignCenter);
  label_cover_->setFrameShape(QFrame::StyledPanel);
  cover_layout->addWidget(label_cover_);
  QVBoxLayout *cover_options_layout = new QVBoxLayout;
  cover_options_layout->addWidget(checkbox_cover_);
  cover_options_layout->addWidget(checkbox_embed_cover_);
  cover_options_layout->addWidget(checkbox_cover_file_);
  QLabel *label_cover_written = new QLabel(tr("The cover and the tags are written when you save in the table."), this);
  label_cover_written->setWordWrap(true);
  cover_options_layout->addWidget(label_cover_written);
  cover_options_layout->addStretch();
  cover_layout->addLayout(cover_options_layout);
  options_layout->addWidget(group_cover, 1);
  layout->addLayout(options_layout);

  // The status shows texts from the online sources and the keyring, they are never interpreted as rich text, which could load local files like /dev/zero as images.
  label_status_->setTextFormat(Qt::PlainText);
  label_status_->setWordWrap(true);
  label_cover_->setTextFormat(Qt::PlainText);
  layout->addWidget(label_status_);
  button_box_->button(QDialogButtonBox::Ok)->setText(tr("Apply"));
  layout->addWidget(button_box_);

  // Prefill the search with the album artist or artist and the album of the first file.
  if (!rows_.isEmpty()) {
    QString artist = model_->Value(rows_.first(), u"albumartist"_s);
    if (artist.isEmpty()) artist = model_->Value(rows_.first(), u"artist"_s);
    lineedit_artist_->setText(artist);
    lineedit_album_->setText(model_->Value(rows_.first(), u"album"_s));
  }

  QObject::connect(button_search_, &QPushButton::clicked, this, &TagSourceDialog::Search);
  QObject::connect(lineedit_artist_, &QLineEdit::returnPressed, this, &TagSourceDialog::Search);
  QObject::connect(lineedit_album_, &QLineEdit::returnPressed, this, &TagSourceDialog::Search);
  QObject::connect(lineedit_title_, &QLineEdit::returnPressed, this, &TagSourceDialog::Search);
  QObject::connect(combobox_source_, &QComboBox::currentIndexChanged, this, &TagSourceDialog::SourceChanged);
  QObject::connect(tree_releases_, &QTreeWidget::itemSelectionChanged, this, &TagSourceDialog::ReleaseSelected);
  QObject::connect(search_, &TagSourceSearch::ReleasesFound, this, &TagSourceDialog::ReleasesFound);
  QObject::connect(search_, &TagSourceSearch::ReleaseLoaded, this, &TagSourceDialog::ReleaseLoaded);
  QObject::connect(search_, &TagSourceSearch::CoverLoaded, this, &TagSourceDialog::CoverLoaded);
  QObject::connect(search_, &TagSourceSearch::Retrying, this, [this](const TagSourceSearch::Source source, const int retry, const int max_retries) {
    label_status_->setText(tr("%1 is busy, trying again (try %2 of %3)...").arg(TagSourceSearch::SourceName(source)).arg(retry).arg(max_retries));
  });
  // After loading the tracks failed, the release is loaded again when it's clicked.
  QObject::connect(tree_releases_, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem *item) {
    if (item == tree_releases_->currentItem() && !release_loaded_ && !release_loading_) ReleaseSelected();
  });
  QObject::connect(button_up, &QPushButton::clicked, this, &TagSourceDialog::MoveUp);
  QObject::connect(button_down, &QPushButton::clicked, this, &TagSourceDialog::MoveDown);
  QObject::connect(button_match_track, &QPushButton::clicked, this, &TagSourceDialog::MatchByTrackNumber);
  QObject::connect(button_match_order, &QPushButton::clicked, this, &TagSourceDialog::MatchInOrder);
  QObject::connect(button_match_duration, &QPushButton::clicked, this, &TagSourceDialog::MatchByDuration);
  QObject::connect(button_match_title, &QPushButton::clicked, this, &TagSourceDialog::MatchByTitle);
  // A file is chosen for a track, or a track for a file, in a menu opened by right click or double click.
  tree_assignment_->setContextMenuPolicy(Qt::CustomContextMenu);
  QObject::connect(tree_assignment_, &QTreeWidget::customContextMenuRequested, this, &TagSourceDialog::ShowAssignmentMenu);
  QObject::connect(tree_assignment_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *item) {
    ShowAssignmentMenu(tree_assignment_->visualItemRect(item).bottomLeft());
  });
  QObject::connect(combobox_disc_, &QComboBox::currentIndexChanged, this, &TagSourceDialog::DiscChanged);
  static_cast<AssignmentTree*>(tree_assignment_)->dropped = [this](QTreeWidgetItem *source, QTreeWidgetItem *target) {
    // The items are rebuilt after the drop event, not while the tree still handles it.
    const int source_index = tree_assignment_->indexOfTopLevelItem(source);
    const int target_index = tree_assignment_->indexOfTopLevelItem(target);
    QTimer::singleShot(0, this, [this, source_index, target_index]() {
      SwapItems(tree_assignment_->topLevelItem(source_index), tree_assignment_->topLevelItem(target_index));
      UpdateAssignment();
      tree_assignment_->setCurrentItem(tree_assignment_->topLevelItem(target_index));
    });
  };
  tree_assignment_->setToolTip(tr("Double click or right click a line to choose its file or track, or drag a file onto another track to swap their files."));
  QObject::connect(checkbox_cover_, &QCheckBox::toggled, checkbox_embed_cover_, &QCheckBox::setEnabled);
  QObject::connect(checkbox_cover_, &QCheckBox::toggled, checkbox_cover_file_, &QCheckBox::setEnabled);
  QObject::connect(lineedit_discogs_token_, &QLineEdit::editingFinished, this, &TagSourceDialog::SaveDiscogsToken);
  QObject::connect(button_box_, &QDialogButtonBox::accepted, this, &TagSourceDialog::accept);
  QObject::connect(button_box_, &QDialogButtonBox::rejected, this, &TagSourceDialog::reject);

  LoadSettings();
  SourceChanged();
  UpdateDiscs();
  UpdateAssignment();

}

TagSourceDialog::~TagSourceDialog() {
  search_->CancelAll();
}

void TagSourceDialog::LoadSettings() {

  Settings s;
  s.beginGroup(QLatin1String(kSettingsGroup));
  const int source_index = combobox_source_->findData(s.value("source", static_cast<int>(TagSourceSearch::Source::MusicBrainz)).toInt());
  if (source_index >= 0) combobox_source_->setCurrentIndex(source_index);
  // Older versions stored the token in the settings file, it's moved to the keyring.
  const QString settings_token = TagSourceSearch::CleanDiscogsToken(s.value("discogs_token").toString());
  if (s.contains("fields")) {
    const QStringList fields = s.value("fields").toStringList();
    for (auto it = field_checkboxes_.constBegin(); it != field_checkboxes_.constEnd(); ++it) {
      it.value()->setChecked(fields.contains(it.key()));
    }
  }
  checkbox_cover_->setChecked(s.value("cover", true).toBool());
  checkbox_embed_cover_->setChecked(s.value("embed_cover", true).toBool());
  checkbox_cover_file_->setChecked(s.value("cover_file", false).toBool());
  if (s.contains("geometry")) restoreGeometry(s.value("geometry").toByteArray());
  s.endGroup();

  checkbox_embed_cover_->setEnabled(checkbox_cover_->isChecked());
  checkbox_cover_file_->setEnabled(checkbox_cover_->isChecked());

  if (settings_token.isEmpty()) {
    ReadDiscogsToken();
  }
  else {
    lineedit_discogs_token_->setText(settings_token);
    SaveDiscogsToken();
  }

}

void TagSourceDialog::SaveSettings() {

  Settings s;
  s.beginGroup(QLatin1String(kSettingsGroup));
  s.setValue("source", combobox_source_->currentData().toInt());
  s.setValue("fields", SelectedFields());
  s.setValue("cover", checkbox_cover_->isChecked());
  s.setValue("embed_cover", checkbox_embed_cover_->isChecked());
  s.setValue("cover_file", checkbox_cover_file_->isChecked());
  s.setValue("geometry", saveGeometry());
  s.endGroup();

}

void TagSourceDialog::ReadDiscogsToken() {

  if (!credentials_manager_) return;

  read_token_reply_ = credentials_manager_->ReadPasswordAsync(QLatin1String(kDiscogsCredentialsService));
  QObject::connect(&*read_token_reply_, &CredentialsReply::Finished, this, &TagSourceDialog::DiscogsTokenRead);

}

void TagSourceDialog::DiscogsTokenRead() {

  if (!read_token_reply_ || sender() != &*read_token_reply_) return;

  const CredentialsResult result = read_token_reply_->result();
  read_token_reply_.reset();

  if (!result.success()) {
    if (result.status == CredentialsResult::Status::Error) {
      label_status_->setText(tr("The Discogs token could not be read from the keyring: %1").arg(result.error));
    }
    return;
  }

  // Don't overwrite a token the user entered while it was being read.
  if (!lineedit_discogs_token_->text().isEmpty()) return;

  // A token which was saved with spaces, quotes or a prefix is cleaned, and saved cleaned with the next search.
  saved_discogs_token_ = result.password;
  lineedit_discogs_token_->setText(TagSourceSearch::CleanDiscogsToken(result.password));
  ShowInsecureTokenStorage();

}

namespace {

bool SettingsContainDiscogsToken() {

  Settings s;
  s.beginGroup(QLatin1String(kSettingsGroup));
  const bool contains = s.contains("discogs_token");
  s.endGroup();
  return contains;

}

}  // namespace

void TagSourceDialog::SaveDiscogsToken() {

  // The token is saved right away, so it's kept even when the dialog is cancelled.
  // It's stored with the credentials manager in the system keyring, only when no keyring is available it's stored obfuscated in the settings file, which is shown in the status.
  if (!credentials_manager_) return;

  const QString token = TagSourceSearch::CleanDiscogsToken(lineedit_discogs_token_->text());
  // The same token is not saved again while it's being saved, or after saving it failed, so a failing keyring doesn't ask again with each search.
  // A token stored in plain text by older versions is saved, so it's moved to the keyring.
  if (token == saved_discogs_token_ && (save_token_reply_ || save_token_failed_ || !SettingsContainDiscogsToken())) return;

  // A pending read would finish with the old token and overwrite the new one.
  if (read_token_reply_) {
    QObject::disconnect(&*read_token_reply_, nullptr, this, nullptr);
    read_token_reply_.reset();
  }
  if (save_token_reply_) {
    QObject::disconnect(&*save_token_reply_, nullptr, this, nullptr);
  }

  saved_discogs_token_ = token;
  save_token_failed_ = false;
  save_token_reply_ = credentials_manager_->SavePasswordAsync(QLatin1String(kDiscogsCredentialsService), token);
  // The plain text copy of older versions is removed from the settings file when the token is in the keyring.
  // The credentials manager is the receiver, so it's also removed when the dialog was closed before the token was saved.
  const CredentialsReply *reply = &*save_token_reply_;
  QObject::connect(reply, &CredentialsReply::Finished, credentials_manager_, [reply]() {
    if (!reply->success()) return;
    Settings s;
    s.beginGroup(QLatin1String(kSettingsGroup));
    s.remove("discogs_token");
    s.endGroup();
  });
  QObject::connect(reply, &CredentialsReply::Finished, this, &TagSourceDialog::DiscogsTokenSaved);

}

void TagSourceDialog::DiscogsTokenSaved() {

  if (!save_token_reply_ || sender() != &*save_token_reply_) return;

  const CredentialsResult result = save_token_reply_->result();
  save_token_reply_.reset();

  if (!result.success()) {
    // It's saved again when the token is changed.
    save_token_failed_ = true;
    label_status_->setText(tr("The Discogs token could not be saved in the keyring: %1").arg(result.error));
    return;
  }

  if (!saved_discogs_token_.isEmpty()) ShowInsecureTokenStorage();

}

QString TagSourceDialog::DiscogsTokenErrorText(const TagSourceSearch::TokenError token_error, const QString &token) {

  switch (token_error) {
    case TagSourceSearch::TokenError::None:
      return QString();
    case TagSourceSearch::TokenError::Missing:
      return tr("Discogs did not receive a token. Enter the personal access token from discogs.com under Settings - Developers.");
    case TagSourceSearch::TokenError::Rejected:
      // Discogs replies "Invalid consumer token. Please register an app", which is misleading, the consumer key of an app is not what is needed.
      // The length helps to see a token which was pasted after the saved one, a Discogs token has 40 characters.
      return tr("Discogs did not accept the token. Enter the personal access token from discogs.com under Settings - Developers (\"Generate new token\"), not the consumer key or secret of an application. A token stops working when a new one is generated.") + u' ' + tr("The entered token has %1 characters.").arg(token.size());
  }
  return QString();

}

void TagSourceDialog::ShowInsecureTokenStorage() {

  if (!credentials_manager_ || credentials_manager_->SecureBackend()) return;

  label_status_->setText(tr("No system keyring is available, so the Discogs token is only stored obfuscated in the settings file, not securely."));
  lineedit_discogs_token_->setToolTip(tr("No system keyring is available, the token is stored obfuscated in the settings file."));

}

TagSourceSearch::Source TagSourceDialog::CurrentSource() const {
  return static_cast<TagSourceSearch::Source>(combobox_source_->currentData().toInt());
}

QStringList TagSourceDialog::SelectedFields() const {

  QStringList fields;
  for (auto it = field_checkboxes_.constBegin(); it != field_checkboxes_.constEnd(); ++it) {
    if (it.value()->isChecked()) fields << it.key();
  }
  return fields;

}

void TagSourceDialog::SourceChanged() {

  const bool discogs = CurrentSource() == TagSourceSearch::Source::Discogs;
  label_discogs_token_->setVisible(discogs);
  lineedit_discogs_token_->setVisible(discogs);
  label_discogs_hint_->setVisible(discogs);
  checkbox_show_discogs_token_->setVisible(discogs);

}

void TagSourceDialog::Search() {

  const QString artist = lineedit_artist_->text().trimmed();
  const QString album = lineedit_album_->text().trimmed();
  const QString title = lineedit_title_->text().trimmed();
  if (artist.isEmpty() && album.isEmpty() && title.isEmpty()) {
    label_status_->setText(tr("Enter an artist, an album or a title."));
    return;
  }

  const QString token = TagSourceSearch::CleanDiscogsToken(lineedit_discogs_token_->text());
  if (CurrentSource() == TagSourceSearch::Source::Discogs) {
    if (token.isEmpty()) {
      label_status_->setText(tr("A Discogs personal access token is needed, it can be created on discogs.com under Settings - Developers.") + u' ' + tr("Enter it above in the field \"Discogs token\"."));
      lineedit_discogs_token_->setFocus();
      return;
    }
    // Spaces, line breaks, quotes or a "Discogs token=" prefix copied with the token are removed.
    if (token != lineedit_discogs_token_->text()) lineedit_discogs_token_->setText(token);
    if (!TagSourceSearch::ValidDiscogsToken(token)) {
      label_status_->setText(tr("The Discogs token contains characters a token can't have. Copy the personal access token again from discogs.com under Settings - Developers."));
      lineedit_discogs_token_->setFocus();
      return;
    }
  }

  checkbox_show_discogs_token_->setChecked(false);
  search_->set_discogs_token(token);
  SaveDiscogsToken();
  tree_releases_->clear();
  releases_.clear();
  release_ = TagSourceSearch::Release();
  release_loaded_ = false;
  release_loading_ = false;
  cover_data_.clear();
  label_cover_->clear();
  UpdateDiscs();
  UpdateAssignment();
  button_search_->setEnabled(false);
  label_status_->setText(tr("Searching..."));

  search_title_ = title;
  search_->SearchReleases(CurrentSource(), artist, album, title);

}

void TagSourceDialog::ReleasesFound(const TagSourceSearch::ReleaseList &releases, const QString &error) {

  button_search_->setEnabled(true);
  releases_ = releases;

  if (!error.isEmpty()) {
    const QString token_error = DiscogsTokenErrorText(search_->token_error(), search_->discogs_token());
    label_status_->setText(token_error.isEmpty() ? tr("Search failed: %1").arg(error) : token_error);
    if (!token_error.isEmpty()) lineedit_discogs_token_->setFocus();
    return;
  }
  if (releases.isEmpty()) {
    label_status_->setText(tr("No releases found."));
    return;
  }

  for (int i = 0; i < releases.count(); ++i) {
    const TagSourceSearch::Release &release = releases.at(i);
    QTreeWidgetItem *item = new QTreeWidgetItem(tree_releases_);
    item->setText(0, release.title);
    item->setText(1, release.artist);
    item->setText(2, release.year > 0 ? QString::number(release.year) : QString());
    item->setText(3, release.country);
    item->setText(4, release.format);
    item->setText(5, release.track_count > 0 ? QString::number(release.track_count) : QString());
    item->setText(6, release.label);
    item->setText(7, release.found_track);
    item->setData(0, Qt::UserRole, i);
  }
  tree_releases_->setColumnHidden(7, search_title_.isEmpty());
  label_status_->setText(tr("%1 releases found.").arg(releases.count()));
  tree_releases_->setCurrentItem(tree_releases_->topLevelItem(0));

}

void TagSourceDialog::ReleaseSelected() {

  QTreeWidgetItem *item = tree_releases_->currentItem();
  if (!item) return;
  const int i = item->data(0, Qt::UserRole).toInt();
  if (i < 0 || i >= releases_.count()) return;

  release_ = releases_.at(i);
  release_loaded_ = false;
  found_track_index_ = -1;
  cover_data_.clear();
  cover_mimetype_.clear();
  label_cover_->clear();
  UpdateDiscs();
  UpdateAssignment();
  label_status_->setText(tr("Loading the tracks..."));
  release_loading_ = true;
  search_->LoadRelease(release_);

}

void TagSourceDialog::ReleaseLoaded(const TagSourceSearch::Release &release, const QString &error) {

  release_loading_ = false;
  if (!error.isEmpty()) {
    const QString token_error = DiscogsTokenErrorText(search_->token_error(), search_->discogs_token());
    label_status_->setText(token_error.isEmpty() ? tr("Loading the tracks failed: %1. Click the release to try again.").arg(error) : token_error);
    return;
  }

  release_ = release;
  release_loaded_ = true;
  UpdateDiscs();
  // With only the files of one disc of a release with several discs selected, only the tracks of that disc are shown.
  QString message;
  const int disc = DetectDisc(model_, rows_, release_);
  if (disc > 0) {
    const QSignalBlocker blocker(combobox_disc_);
    combobox_disc_->setCurrentIndex(std::max(0, combobox_disc_->findData(disc)));
    disc_ = combobox_disc_->currentData().toInt();
    message = tr("The selected files belong to disc %1, only its tracks are shown.").arg(disc_);
  }

  // After a search by title, the track with that title is marked, a single selected file gets it.
  found_track_index_ = search_title_.isEmpty() ? -1 : TagSourceSearch::FindTrackByTitle(release_, search_title_);
  if (found_track_index_ >= 0 && rows_.count() == 1) {
    const TagSourceSearch::Track &track = release_.tracks.at(found_track_index_);
    {
      const QSignalBlocker blocker(combobox_disc_);
      const int index = release_.disc_count > 1 ? combobox_disc_->findData(track.disc) : -1;
      combobox_disc_->setCurrentIndex(std::max(0, index));
      disc_ = combobox_disc_->currentData().toInt();
    }
    match_method_ = MatchMethod::TrackNumber;
    assignment_ = Assignment();
    assignment_.track_rows = QList<int>(release_.tracks.count(), -1);
    assignment_.track_rows[found_track_index_] = rows_.first();
    UpdateAssignment();
    tree_assignment_->scrollToItem(tree_assignment_->topLevelItem(TrackIndices(release_, disc_).indexOf(found_track_index_)), QAbstractItemView::PositionAtCenter);
    label_status_->setText(tr("The file got the found track \"%1\".").arg(track.title));
  }
  else {
    // The files are assigned by length when the files and the tracks have lengths, this works also when the track numbers or titles of the files are wrong.
    // Otherwise the titles are used when they give more files a track than the track numbers, for example when the release is split differently.
    if (LengthsKnown(model_, rows_, release_, disc_)) {
      ApplyMatch(MatchMethod::Duration, message);
    }
    else {
      const bool by_title = AssignByTitle(model_, rows_, release_, disc_).assigned_count() > AssignByTrackNumber(model_, rows_, release_, disc_).assigned_count();
      ApplyMatch(by_title ? MatchMethod::Title : MatchMethod::TrackNumber, message);
    }
  }

  if (release.cover_url.isValid() && !release.cover_url.isEmpty()) {
    label_cover_->setText(tr("Loading the cover..."));
    search_->LoadCover(release.cover_url);
  }
  else {
    label_cover_->setText(tr("No cover"));
  }

}

void TagSourceDialog::CoverLoaded(const QUrl &url, const QByteArray &image_data, const QString &mimetype, const QString &error) {

  if (url != release_.cover_url) return;

  QImage image;
  if (error.isEmpty()) image.loadFromData(image_data);
  if (image.isNull()) {
    cover_data_.clear();
    label_cover_->setText(tr("No cover"));
    return;
  }
  cover_data_ = image_data;
  cover_mimetype_ = mimetype;
  label_cover_->setPixmap(QPixmap::fromImage(image.scaled(kCoverSize, kCoverSize, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
  label_cover_->setToolTip(u"%1 x %2"_s.arg(image.width()).arg(image.height()));

}

QList<int> TagSourceDialog::DefaultOrder(const TagTableModel *model, const QList<int> &rows) {

  QList<int> ordered = rows;

  // Use the track numbers when all files have one and they are unique.
  QSet<QPair<int, int>> positions;
  bool unique = true;
  for (const int row : rows) {
    const Song &song = model->entry(row).current;
    const QPair<int, int> position(std::max(song.disc(), 1), song.track());
    if (song.track() <= 0 || positions.contains(position)) {
      unique = false;
      break;
    }
    positions << position;
  }

  if (unique) {
    std::stable_sort(ordered.begin(), ordered.end(), [model](const int a, const int b) {
      const Song &song_a = model->entry(a).current;
      const Song &song_b = model->entry(b).current;
      return std::make_pair(std::max(song_a.disc(), 1), song_a.track()) < std::make_pair(std::max(song_b.disc(), 1), song_b.track());
    });
  }
  else {
    std::stable_sort(ordered.begin(), ordered.end(), [model](const int a, const int b) {
      return model->entry(a).current.url().toLocalFile().compare(model->entry(b).current.url().toLocalFile(), Qt::CaseInsensitive) < 0;
    });
  }

  return ordered;

}

int TagSourceDialog::Assignment::assigned_count() const {
  return static_cast<int>(std::count_if(track_rows.begin(), track_rows.end(), [](const int row) { return row >= 0; }));
}

QList<int> TagSourceDialog::TrackIndices(const TagSourceSearch::Release &release, const int disc) {

  QList<int> indices;
  for (int i = 0; i < release.tracks.count(); ++i) {
    if (disc <= 0 || release.tracks.at(i).disc == disc) indices << i;
  }
  return indices;

}

int TagSourceDialog::DiscFromPath(const QString &path) {

  // "CD 2", "CD2", "cd-02", "Disc 2", "Disk 2", but not "Disco 2" or "MCD 2".
  static const QRegularExpression regex(u"(?<![\\p{L}\\d])(?:cd|disc|disk)\\s*[-_.]?\\s*(\\d{1,2})(?!\\d)"_s, QRegularExpression::CaseInsensitiveOption);

  // The file name first, then the directory and its parent.
  const QFileInfo fileinfo(path);
  QStringList names = QStringList() << fileinfo.completeBaseName();
  QDir dir = fileinfo.dir();
  for (int i = 0; i < 2 && !dir.dirName().isEmpty(); ++i) {
    names << dir.dirName();
    if (!dir.cdUp()) break;
  }
  for (const QString &name : std::as_const(names)) {
    const QRegularExpressionMatch match = regex.match(name);
    if (match.hasMatch()) return match.captured(1).toInt();
  }
  return 0;

}

int TagSourceDialog::DetectDisc(const TagTableModel *model, const QList<int> &rows, const TagSourceSearch::Release &release) {

  if (release.disc_count <= 1 || rows.isEmpty()) return 0;

  // The disc must exist in the release and have enough tracks for the files.
  const auto fits = [&release, &rows](const int disc) {
    return disc > 0 && TrackIndices(release, disc).count() >= rows.count();
  };
  // The value when it is the same for all files, or 0.
  const auto same = [&rows](const std::function<int(int row)> &value) {
    const int first = value(rows.first());
    for (const int row : rows) {
      if (value(row) != first) return 0;
    }
    return std::max(first, 0);
  };

  const int tag_disc = same([model](const int row) { return model->entry(row).current.disc(); });
  // A disc tag 1 is often set for the files of all discs, so the file names are checked before.
  if (tag_disc > 1 && fits(tag_disc)) return tag_disc;
  const int path_disc = same([model](const int row) { return DiscFromPath(FilePath(model, row)); });
  if (fits(path_disc)) return path_disc;
  if (fits(tag_disc)) return tag_disc;
  return 0;

}

TagSourceDialog::Assignment TagSourceDialog::AssignByTrackNumber(const TagTableModel *model, const QList<int> &rows, const TagSourceSearch::Release &release, const int disc) {

  Assignment assignment;
  assignment.track_rows = QList<int>(release.tracks.count(), -1);
  const QList<int> track_indices = TrackIndices(release, disc);

  QList<int> unmatched;
  for (const int row : DefaultOrder(model, rows)) {
    const Song &song = model->entry(row).current;
    bool matched = false;
    if (song.track() > 0) {
      for (const int i : track_indices) {
        const TagSourceSearch::Track &track = release.tracks.at(i);
        if (assignment.track_rows.at(i) >= 0 || track.track != song.track()) continue;
        // With one disc shown, or a release with one disc, only the track numbers are compared, files without disc tag are on disc 1.
        if (disc <= 0 && release.disc_count > 1 && track.disc != std::max(song.disc(), 1)) continue;
        assignment.track_rows[i] = row;
        matched = true;
        break;
      }
    }
    if (!matched) unmatched << row;
  }
  FillFreeTracks(&assignment, track_indices, unmatched);
  return assignment;

}

TagSourceDialog::Assignment TagSourceDialog::AssignInOrder(const TagTableModel *model, const QList<int> &rows, const TagSourceSearch::Release &release, const int disc) {

  QList<int> ordered = rows;
  std::stable_sort(ordered.begin(), ordered.end(), [model](const int a, const int b) {
    return FilePath(model, a).compare(FilePath(model, b), Qt::CaseInsensitive) < 0;
  });

  Assignment assignment;
  assignment.track_rows = QList<int>(release.tracks.count(), -1);
  FillFreeTracks(&assignment, TrackIndices(release, disc), ordered);
  return assignment;

}

bool TagSourceDialog::LengthsKnown(const TagTableModel *model, const QList<int> &rows, const TagSourceSearch::Release &release, const int disc) {

  const QList<int> track_indices = TrackIndices(release, disc);
  if (rows.isEmpty() || track_indices.isEmpty()) return false;
  for (const int row : rows) {
    if (model->entry(row).current.length_nanosec() <= 0) return false;
  }
  for (const int i : track_indices) {
    if (release.tracks.at(i).length_msec <= 0) return false;
  }
  return true;

}

TagSourceDialog::Assignment TagSourceDialog::AssignByDuration(const TagTableModel *model, const QList<int> &rows, const TagSourceSearch::Release &release, const int disc) {

  Assignment assignment;
  assignment.track_rows = QList<int>(release.tracks.count(), -1);
  const QList<int> track_indices = TrackIndices(release, disc);
  const QList<int> ordered = DefaultOrder(model, rows);

  // All pairs of a file and a track with a length, the pairs with the smallest differences are taken first.
  struct Pair {
    qint64 difference;
    int file;
    int track;
  };
  QList<Pair> pairs;
  for (int f = 0; f < ordered.count(); ++f) {
    const qint64 length_msec = model->entry(ordered.at(f)).current.length_nanosec() / 1000000;
    if (length_msec <= 0) continue;
    for (const int i : track_indices) {
      const qint64 track_length_msec = release.tracks.at(i).length_msec;
      if (track_length_msec <= 0) continue;
      pairs << Pair{std::abs(length_msec - track_length_msec), f, i};
    }
  }
  std::stable_sort(pairs.begin(), pairs.end(), [](const Pair &a, const Pair &b) { return a.difference < b.difference; });

  QList<bool> file_assigned(ordered.count(), false);
  for (const Pair &pair : std::as_const(pairs)) {
    if (file_assigned.at(pair.file) || assignment.track_rows.at(pair.track) >= 0) continue;
    assignment.track_rows[pair.track] = ordered.at(pair.file);
    file_assigned[pair.file] = true;
  }

  // The files without a length get the remaining tracks.
  QList<int> remaining;
  for (int f = 0; f < ordered.count(); ++f) {
    if (!file_assigned.at(f)) remaining << ordered.at(f);
  }
  FillFreeTracks(&assignment, track_indices, remaining);
  return assignment;

}

QList<TagTableModel::Change> TagSourceDialog::ChangesForRelease(const TagSourceSearch::Release &release, const QList<int> &track_rows, const QStringList &fields) {

  QList<TagTableModel::Change> changes;
  for (int i = 0; i < track_rows.count() && i < release.tracks.count(); ++i) {
    const int row = track_rows.at(i);
    if (row < 0) continue;
    const TagSourceSearch::Track &track = release.tracks.at(i);
    const auto add = [&](const QString &field, const QString &value) {
      if (fields.contains(field)) changes << TagTableModel::Change{row, field, value};
    };
    add(u"title"_s, track.title);
    add(u"artist"_s, track.artist);
    add(u"album"_s, release.title);
    add(u"albumartist"_s, release.artist);
    add(u"track"_s, track.track > 0 ? QString::number(track.track) : QString());
    // The disc number is only set for releases with several discs.
    if (release.disc_count > 1) add(u"disc"_s, track.disc > 0 ? QString::number(track.disc) : QString());
    if (release.year > 0) add(u"year"_s, QString::number(release.year));
    if (!release.genre.isEmpty()) add(u"genre"_s, release.genre);
  }
  return changes;

}

QList<TagTableModel::Change> TagSourceDialog::Changes() const {

  if (!release_loaded_) return QList<TagTableModel::Change>();
  return ChangesForRelease(release_, assignment_.track_rows, SelectedFields());

}

void TagSourceDialog::UpdateDiscs() {

  // The disc selection is only shown for releases with several discs.
  const QSignalBlocker blocker(combobox_disc_);
  combobox_disc_->clear();
  disc_ = 0;
  QList<int> discs;
  if (release_loaded_ && release_.disc_count > 1) {
    for (const TagSourceSearch::Track &track : std::as_const(release_.tracks)) {
      if (track.disc > 0 && !discs.contains(track.disc)) discs << track.disc;
    }
    std::sort(discs.begin(), discs.end());
  }
  combobox_disc_->addItem(tr("All discs"), 0);
  for (const int disc : std::as_const(discs)) {
    combobox_disc_->addItem(tr("Disc %1").arg(disc), disc);
  }
  label_disc_->setVisible(discs.count() > 1);
  combobox_disc_->setVisible(discs.count() > 1);

}

void TagSourceDialog::DiscChanged() {

  disc_ = combobox_disc_->currentData().toInt();
  if (!release_loaded_) return;
  // The files are assigned again with the last method, only to the tracks of the disc.
  ApplyMatch(match_method_);

}

void TagSourceDialog::ApplyMatch(const MatchMethod method, const QString &message) {

  if (!release_loaded_) {
    label_status_->setText(tr("Select a release first."));
    return;
  }

  match_method_ = method;
  QString prefix;
  switch (method) {
    case MatchMethod::TrackNumber:
      assignment_ = AssignByTrackNumber(model_, rows_, release_, disc_);
      prefix = tr("Matched by track number:");
      break;
    case MatchMethod::Order:
      assignment_ = AssignInOrder(model_, rows_, release_, disc_);
      prefix = tr("Matched in order:");
      break;
    case MatchMethod::Duration:
      assignment_ = AssignByDuration(model_, rows_, release_, disc_);
      prefix = tr("Matched by length:");
      break;
    case MatchMethod::Title:
      assignment_ = AssignByTitle(model_, rows_, release_, disc_);
      prefix = tr("Matched by title:");
      break;
  }
  UpdateAssignment();
  // The first assigned track is shown.
  for (int i = 0; i < tree_assignment_->topLevelItemCount(); ++i) {
    if (tree_assignment_->topLevelItem(i)->data(0, kRowRole).toInt() >= 0) {
      tree_assignment_->scrollToItem(tree_assignment_->topLevelItem(i), QAbstractItemView::PositionAtTop);
      break;
    }
  }

  QString status = prefix + u' ' + AssignmentStatus();
  if (!message.isEmpty()) status = message + u' ' + status;
  label_status_->setText(status);

}

QString TagSourceDialog::AssignmentStatus() const {

  QString status = tr("%1 of %2 files have a track.").arg(assignment_.assigned_count()).arg(rows_.count());
  if (!assignment_.unassigned.isEmpty()) {
    status += u' ' + tr("The files without a track are not changed.");
  }
  return status;

}

void TagSourceDialog::UpdateAssignment() {

  const int current = tree_assignment_->currentItem() ? tree_assignment_->indexOfTopLevelItem(tree_assignment_->currentItem()) : -1;
  tree_assignment_->clear();

  if (!release_loaded_) {
    assignment_ = Assignment();
    assignment_.unassigned = DefaultOrder(model_, rows_);
  }

  const auto add_item = [this](const int row, const int track_index, const int unassigned_index) {
    QTreeWidgetItem *item = new QTreeWidgetItem(tree_assignment_);
    item->setData(0, kRowRole, row);
    item->setData(0, kTrackRole, track_index);
    item->setData(0, kUnassignedRole, unassigned_index);
    item->setFlags((item->flags() | Qt::ItemIsDropEnabled) & ~Qt::ItemIsDragEnabled);
    if (row >= 0) {
      item->setText(0, model_->Value(row, u"filename"_s) + u'.' + TagTableModel::Extension(model_->entry(row).current));
      item->setToolTip(0, Utilities::PlainTextForRichWidget(FilePath(model_, row)));
      item->setFlags(item->flags() | Qt::ItemIsDragEnabled);
    }
    if (track_index >= 0) {
      const TagSourceSearch::Track &track = release_.tracks.at(track_index);
      item->setText(1, release_.disc_count > 1 ? u"%1-%2"_s.arg(track.disc).arg(track.track) : QString::number(track.track));
      item->setText(2, track.title);
      item->setText(3, track.artist);
      item->setText(4, PrettyLength(track.length_msec));
      if (track_index == found_track_index_) {
        QFont font = item->font(0);
        font.setBold(true);
        for (int column = 0; column < tree_assignment_->columnCount(); ++column) item->setFont(column, font);
        item->setToolTip(2, tr("The track with the searched title"));
      }
    }
  };

  // The tracks of the shown disc with their files, then the files without a track.
  if (release_loaded_) {
    for (const int i : TrackIndices(release_, disc_)) {
      add_item(assignment_.track_rows.value(i, -1), i, -1);
    }
  }
  for (int i = 0; i < assignment_.unassigned.count(); ++i) {
    add_item(assignment_.unassigned.at(i), -1, i);
  }

  if (current >= 0 && current < tree_assignment_->topLevelItemCount()) {
    tree_assignment_->setCurrentItem(tree_assignment_->topLevelItem(current));
  }

  if (release_loaded_) label_status_->setText(AssignmentStatus());
  button_box_->button(QDialogButtonBox::Ok)->setEnabled(release_loaded_);

}

void TagSourceDialog::SwapItems(QTreeWidgetItem *item1, QTreeWidgetItem *item2) {

  if (!release_loaded_ || !item1 || !item2 || item1 == item2) return;

  const int row1 = item1->data(0, kRowRole).toInt();
  const int row2 = item2->data(0, kRowRole).toInt();
  if (row1 < 0 && row2 < 0) return;

  int track1 = item1->data(0, kTrackRole).toInt();
  int track2 = item2->data(0, kTrackRole).toInt();
  int unassigned1 = item1->data(0, kUnassignedRole).toInt();
  int unassigned2 = item2->data(0, kUnassignedRole).toInt();

  if (track1 >= 0 && track2 >= 0) {
    assignment_.track_rows.swapItemsAt(track1, track2);
  }
  else if (unassigned1 >= 0 && unassigned2 >= 0) {
    assignment_.unassigned.swapItemsAt(unassigned1, unassigned2);
  }
  else {
    // A track and a file without a track, the file of the track becomes a file without a track.
    if (track1 < 0) {
      std::swap(track1, track2);
      std::swap(unassigned1, unassigned2);
    }
    const int track_row = assignment_.track_rows.at(track1);
    assignment_.track_rows[track1] = assignment_.unassigned.at(unassigned2);
    if (track_row >= 0) {
      assignment_.unassigned[unassigned2] = track_row;
    }
    else {
      assignment_.unassigned.removeAt(unassigned2);
    }
  }

}

void TagSourceDialog::MoveCurrent(const int offset) {

  QTreeWidgetItem *item = tree_assignment_->currentItem();
  if (!item) return;
  const int i = tree_assignment_->indexOfTopLevelItem(item);
  const int j = i + offset;
  if (i < 0 || j < 0 || j >= tree_assignment_->topLevelItemCount()) return;
  SwapItems(item, tree_assignment_->topLevelItem(j));
  UpdateAssignment();
  if (j < tree_assignment_->topLevelItemCount()) {
    tree_assignment_->setCurrentItem(tree_assignment_->topLevelItem(j));
    tree_assignment_->scrollToItem(tree_assignment_->topLevelItem(j));
  }

}

void TagSourceDialog::MoveUp() {
  MoveCurrent(-1);
}

void TagSourceDialog::MoveDown() {
  MoveCurrent(1);
}

void TagSourceDialog::MatchByTrackNumber() {
  ApplyMatch(MatchMethod::TrackNumber);
}

void TagSourceDialog::MatchInOrder() {
  ApplyMatch(MatchMethod::Order);
}

void TagSourceDialog::MatchByDuration() {
  ApplyMatch(MatchMethod::Duration);
}

void TagSourceDialog::MatchByTitle() {
  ApplyMatch(MatchMethod::Title);
}

TagSourceDialog::Assignment TagSourceDialog::AssignByTitle(const TagTableModel *model, const QList<int> &rows, const TagSourceSearch::Release &release, const int disc) {

  Assignment assignment;
  assignment.track_rows = QList<int>(release.tracks.count(), -1);
  const QList<int> track_indices = TrackIndices(release, disc);
  const QList<int> ordered = DefaultOrder(model, rows);

  // The pairs of a file and a track with a matching title, an equal title tag is best, then a title tag or a file name containing the track title.
  // Longer track titles are preferred, so "Magic Rings" wins over "Rings".
  struct Pair {
    int score;
    int file;
    int track;
  };
  QList<Pair> pairs;
  for (int f = 0; f < ordered.count(); ++f) {
    const Song &song = model->entry(ordered.at(f)).current;
    const QString title = TagSourceSearch::NormalizedTitle(song.title());
    const QString filename = TagSourceSearch::NormalizedTitle(QFileInfo(song.url().toLocalFile()).completeBaseName());
    for (const int i : track_indices) {
      const QString track_title = TagSourceSearch::NormalizedTitle(release.tracks.at(i).title);
      if (track_title.length() < 3) continue;
      int score = 0;
      if (title == track_title) score = 3000;
      else if (title.length() >= 3 && (title.contains(track_title) || track_title.contains(title))) score = 2000;
      else if (filename.contains(track_title)) score = 1000;
      if (score > 0) pairs << Pair{score + static_cast<int>(track_title.length()), f, i};
    }
  }
  std::stable_sort(pairs.begin(), pairs.end(), [](const Pair &a, const Pair &b) { return a.score > b.score; });

  QList<bool> file_assigned(ordered.count(), false);
  for (const Pair &pair : std::as_const(pairs)) {
    if (file_assigned.at(pair.file) || assignment.track_rows.at(pair.track) >= 0) continue;
    assignment.track_rows[pair.track] = ordered.at(pair.file);
    file_assigned[pair.file] = true;
  }
  for (int f = 0; f < ordered.count(); ++f) {
    if (!file_assigned.at(f)) assignment.unassigned << ordered.at(f);
  }
  return assignment;

}

void TagSourceDialog::AssignFileToTrack(Assignment *assignment, const int row, const int track_index) {

  if (row >= 0) {
    // The file leaves its track or the files without a track.
    const qsizetype i = assignment->track_rows.indexOf(row);
    if (i >= 0) assignment->track_rows[i] = -1;
    assignment->unassigned.removeAll(row);
  }
  if (track_index < 0 || track_index >= assignment->track_rows.count()) {
    if (row >= 0) assignment->unassigned << row;
    return;
  }
  const int previous = assignment->track_rows.at(track_index);
  if (previous >= 0 && previous != row) assignment->unassigned << previous;
  assignment->track_rows[track_index] = row;

}

void TagSourceDialog::ShowAssignmentMenu(const QPoint &pos) {

  QTreeWidgetItem *item = tree_assignment_->itemAt(pos);
  if (!item || !release_loaded_) return;
  const int row = item->data(0, kRowRole).toInt();
  const int track_index = item->data(0, kTrackRole).toInt();

  const auto filename = [this](const int r) -> QString {
    return model_->Value(r, u"filename"_s) + u'.' + TagTableModel::Extension(model_->entry(r).current);
  };
  const auto assign = [this](const int r, const int t) {
    AssignFileToTrack(&assignment_, r, t);
    UpdateAssignment();
  };

  QMenu menu(this);
  if (track_index >= 0) {
    QMenu *menu_files = menu.addMenu(tr("File for this track"));
    for (const int r : DefaultOrder(model_, rows_)) {
      QAction *action = menu_files->addAction(filename(r));
      action->setCheckable(true);
      action->setChecked(r == row);
      QObject::connect(action, &QAction::triggered, this, [assign, r, track_index]() { assign(r, track_index); });
    }
    menu_files->addSeparator();
    QAction *action_none = menu_files->addAction(tr("No file"));
    action_none->setEnabled(row >= 0);
    QObject::connect(action_none, &QAction::triggered, this, [assign, track_index]() { assign(-1, track_index); });
  }
  if (row >= 0) {
    QMenu *menu_tracks = menu.addMenu(tr("Track for this file"));
    for (const int i : TrackIndices(release_, disc_)) {
      const TagSourceSearch::Track &track = release_.tracks.at(i);
      const QString position = release_.disc_count > 1 ? u"%1-%2"_s.arg(track.disc).arg(track.track) : QString::number(track.track);
      const QString length = PrettyLength(track.length_msec);
      QAction *action = menu_tracks->addAction(position + u"  "_s + track.title + (length.isEmpty() ? QString() : u" ("_s + length + u')'));
      action->setCheckable(true);
      action->setChecked(i == track_index);
      QObject::connect(action, &QAction::triggered, this, [assign, row, i]() { assign(row, i); });
    }
    menu_tracks->addSeparator();
    QAction *action_none = menu_tracks->addAction(tr("No track"));
    action_none->setEnabled(track_index >= 0);
    QObject::connect(action_none, &QAction::triggered, this, [assign, row]() { assign(row, -1); });
  }
  menu.exec(tree_assignment_->viewport()->mapToGlobal(pos));

}

bool TagSourceDialog::apply_cover() const {
  return checkbox_cover_->isChecked() && !cover_data_.isEmpty() && (checkbox_embed_cover_->isChecked() || checkbox_cover_file_->isChecked());
}

bool TagSourceDialog::embed_cover() const {
  return apply_cover() && checkbox_embed_cover_->isChecked();
}

bool TagSourceDialog::save_cover_file() const {
  return apply_cover() && checkbox_cover_file_->isChecked();
}

void TagSourceDialog::accept() {

  SaveSettings();
  QDialog::accept();

}
