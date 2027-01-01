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
#include <utility>

#include <QAction>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QStyledItemDelegate>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

#include "collection/collectionbackend.h"
#include "tagtable/tagtablemodel.h"
#include "tagsyncdialog.h"

using namespace Qt::Literals::StringLiterals;

namespace {

constexpr int kRoleKind = Qt::UserRole;
constexpr int kRoleProposal = Qt::UserRole + 1;
constexpr int kRoleField = Qt::UserRole + 2;
constexpr int kRoleOptions = Qt::UserRole + 3;  // The texts of the decisions.
constexpr int kRoleCurrent = Qt::UserRole + 4;
constexpr int kRoleKey = Qt::UserRole + 5;
constexpr int kRoleConflict = Qt::UserRole + 6;
constexpr int kRoleDetails = Qt::UserRole + 7;
constexpr qsizetype kMaxTextLength = 200;

// The decision is chosen from a list in its cell.
class DecisionDelegate : public QStyledItemDelegate {
 public:
  using QStyledItemDelegate::QStyledItemDelegate;

  QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &option, const QModelIndex &idx) const override {
    Q_UNUSED(option)
    const QStringList texts = idx.data(kRoleOptions).toStringList();
    if (texts.isEmpty()) return nullptr;
    QComboBox *combobox = new QComboBox(parent);
    combobox->addItems(texts);
    DecisionDelegate *delegate = const_cast<DecisionDelegate*>(this);
    QObject::connect(combobox, &QComboBox::activated, delegate, [delegate, combobox]() {
      Q_EMIT delegate->commitData(combobox);
      Q_EMIT delegate->closeEditor(combobox);
    });
    return combobox;
  }
  void setEditorData(QWidget *editor, const QModelIndex &idx) const override {
    static_cast<QComboBox*>(editor)->setCurrentIndex(idx.data(kRoleCurrent).toInt());
  }
  void setModelData(QWidget *editor, QAbstractItemModel *model, const QModelIndex &idx) const override {
    model->setData(idx, static_cast<QComboBox*>(editor)->currentIndex(), kRoleCurrent);
  }
};

// Only the decision can be edited.
class NoEditDelegate : public QStyledItemDelegate {
 public:
  using QStyledItemDelegate::QStyledItemDelegate;
  QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &option, const QModelIndex &idx) const override {
    Q_UNUSED(parent)
    Q_UNUSED(option)
    Q_UNUSED(idx)
    return nullptr;
  }
};

QString VisibleText(const QString &text) {
  QString result;
  for (const QChar c : text) {
    const char16_t code = c.unicode();
    if ((code >= 0x202A && code <= 0x202E) || (code >= 0x2066 && code <= 0x2069) || code == 0x200E || code == 0x200F || code == 0x061C) {
      result += u"<U+%1>"_s.arg(QString::number(code, 16).toUpper().rightJustified(4, u'0'));
    }
    else {
      result += c;
    }
  }
  return result;
}

// The device that made the newest change of the version, and when.
QString VersionSource(const TagVersion &version) {
  const SyncTimestamp time = version.stamp.Time(version.device_id);
  const QString device = TagSyncDialog::tr("Device %1").arg(version.device_id.left(4));
  return time.is_valid() ? u"%1, %2"_s.arg(device, QLocale().toString(QDateTime::fromMSecsSinceEpoch(time.ms()), QLocale::ShortFormat)) : device;
}

QString FullText(const QString &field, const QStringList &values) {
  if (values.isEmpty()) return TagSyncDialog::tr("(empty)");
  return field == "position"_L1 ? TagSyncDialog::DisplayText(field, values) : VisibleText(values.join(u'\n'));
}

}  // namespace

TagSyncDialog::TagSyncDialog(TagSyncModule *module, const SharedPtr<CollectionBackend> collection_backend, QWidget *parent)
    : QDialog(parent),
      module_(module),
      collection_backend_(collection_backend),
      filter_(new QComboBox(this)),
      tree_(new QTreeWidget(this)),
      label_details_(new QLabel(this)),
      label_status_(new QLabel(this)),
      button_apply_(nullptr),
      updating_(false) {

  setWindowTitle(tr("Tag changes of other devices"));
  resize(1000, 600);

  filter_->addItem(tr("All"), static_cast<int>(Filter::All));
  filter_->addItem(tr("Can be taken over"), static_cast<int>(Filter::Ready));
  filter_->addItem(tr("Conflicts"), static_cast<int>(Filter::Conflicts));
  filter_->addItem(tr("No file found"), static_cast<int>(Filter::NotMatched));
  filter_->setAccessibleName(tr("Show"));

  tree_->setColumnCount(ColumnCount);
  tree_->setHeaderLabels(QStringList() << tr("File") << tr("Here") << tr("Before") << tr("Other device") << tr("State") << tr("Decision"));
  tree_->setItemDelegate(new NoEditDelegate(tree_));
  tree_->setItemDelegateForColumn(Column_Decision, new DecisionDelegate(tree_));
  tree_->setEditTriggers(QAbstractItemView::SelectedClicked | QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
  tree_->setContextMenuPolicy(Qt::CustomContextMenu);
  tree_->setUniformRowHeights(true);
  tree_->setTextElideMode(Qt::ElideRight);
  tree_->header()->setStretchLastSection(true);
  const int widths[] = { 260, 160, 130, 160, 130 };
  for (int i = 0; i < Column_Decision; ++i) tree_->setColumnWidth(i, widths[i]);

  label_details_->setTextFormat(Qt::PlainText);
  label_details_->setWordWrap(true);
  label_details_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
  label_details_->setMargin(6);
  label_details_->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
  label_status_->setTextFormat(Qt::PlainText);
  label_status_->setWordWrap(true);
  QScrollArea *details = new QScrollArea(this);
  details->setWidgetResizable(true);
  details->setWidget(label_details_);
  details->setMaximumHeight(140);

  QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
  button_apply_ = buttons->addButton(tr("Apply decisions"), QDialogButtonBox::ActionRole);
  button_apply_->setDefault(true);

  QHBoxLayout *filter_layout = new QHBoxLayout();
  QLabel *label_filter = new QLabel(tr("&Show:"), this);
  label_filter->setBuddy(filter_);
  filter_layout->addWidget(label_filter);
  filter_layout->addWidget(filter_);
  filter_layout->addStretch();
  QVBoxLayout *layout = new QVBoxLayout(this);
  layout->addLayout(filter_layout);
  layout->addWidget(tree_, 1);
  layout->addWidget(details);
  layout->addWidget(label_status_);
  layout->addWidget(buttons);

  QObject::connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
  QObject::connect(button_apply_, &QPushButton::clicked, this, &TagSyncDialog::Apply);
  QObject::connect(filter_, &QComboBox::currentIndexChanged, this, &TagSyncDialog::ApplyFilter);
  QObject::connect(tree_, &QTreeWidget::customContextMenuRequested, this, &TagSyncDialog::ShowMenu);
  QObject::connect(tree_, &QTreeWidget::currentItemChanged, this, &TagSyncDialog::ShowDetails);
  QObject::connect(tree_, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem *item, const int column) {
    if (!updating_ && column == Column_Decision) SetCurrent(item, item->data(Column_Decision, kRoleCurrent).toInt());
  });
  QObject::connect(module_, &TagSyncModule::ProposalsChanged, this, &TagSyncDialog::UpdateProposals);

  UpdateProposals();

}

QString TagSyncDialog::DisplayText(const QString &field, const QStringList &values) {

  if (values.isEmpty()) return tr("(empty)");
  QString text;
  if (field == "position"_L1) {
    const QString track = values.value(0);
    const QString disc = values.value(1);
    if (disc.isEmpty()) return track;
    return track.isEmpty() ? tr("Disc %1").arg(disc) : tr("%1 (disc %2)").arg(track, disc);
  }
  text = VisibleText(values.join(u"; "_s));
  text.replace(u'\n', u' ');
  return text.length() > kMaxTextLength ? text.left(kMaxTextLength) + u'\u2026' : text;

}

QString TagSyncDialog::FieldTitle(const QString &field) {

  if (field == "position"_L1) return tr("Track and disc");
  if (field == "synced_lyrics"_L1) return TagTableModel::FieldTitle(u"synced_lyrics_text"_s);
  return TagFieldValue::IsKnownField(field) ? TagTableModel::FieldTitle(field) : VisibleText(field.left(kMaxTextLength));

}

QTreeWidgetItem *TagSyncDialog::GroupItem(const QString &title, const bool expanded) {

  QTreeWidgetItem *item = groups_.value(title);
  if (item) return item;
  item = new QTreeWidgetItem(tree_, QStringList() << title);
  item->setData(Column_Name, kRoleKind, static_cast<int>(Kind::Group));
  item->setFirstColumnSpanned(true);
  item->setExpanded(expanded);
  groups_.insert(title, item);
  return item;

}

void TagSyncDialog::AddOptions(QTreeWidgetItem *item, const QList<Option> &options, const int current) {

  QStringList texts;
  for (const Option &option : options) texts << option.text;
  options_.insert(item, options);
  item->setData(Column_Decision, kRoleOptions, texts);
  item->setFlags(item->flags() | Qt::ItemIsEditable);
  const int chosen = chosen_.value(item->data(Column_Name, kRoleKey).toString(), current);
  item->setData(Column_Decision, kRoleCurrent, chosen < options.count() ? chosen : current);
  item->setText(Column_Decision, texts.value(item->data(Column_Decision, kRoleCurrent).toInt()));

}

void TagSyncDialog::SetCurrent(QTreeWidgetItem *item, const int current) {

  const QList<Option> options = options_.value(item);
  if (current < 0 || current >= options.count()) return;
  const bool was_updating = updating_;
  updating_ = true;
  item->setData(Column_Decision, kRoleCurrent, current);
  item->setText(Column_Decision, options.at(current).text);
  updating_ = was_updating;
  chosen_.insert(item->data(Column_Name, kRoleKey).toString(), current);
  if (!updating_) UpdateButtons();

}

const TagSyncDialog::Option *TagSyncDialog::CurrentOption(const QTreeWidgetItem *item) const {

  const auto options = options_.constFind(item);
  const int current = item->data(Column_Decision, kRoleCurrent).toInt();
  return options == options_.constEnd() || current < 0 || current >= options->count() ? nullptr : &options->at(current);

}

void TagSyncDialog::AddProposal(const TagProposal &proposal, const int index) {

  const bool certain = proposal.match == TagProposal::Match::Certain;
  const SongRef song = proposal.changes.isEmpty() ? SongRef() : proposal.changes.first().song;
  QString group;
  QString name;
  if (certain) {
    const QString artist = proposal.song.effective_albumartist();
    const QString album = proposal.song.album();
    group = album.isEmpty() ? tr("Without album") : artist.isEmpty() ? album : u"%1 - %2"_s.arg(artist, album);
    name = QFileInfo(proposal.song.url().toLocalFile()).fileName();
  }
  else {
    group = proposal.match == TagProposal::Match::Uncertain ? tr("Several files fit") : tr("Not on this computer");
    name = song.artist.isEmpty() ? song.title : u"%1 - %2"_s.arg(song.artist, song.title);
  }
  QTreeWidgetItem *group_item = GroupItem(DisplayText(QString(), QStringList() << group), proposal.match != TagProposal::Match::Missing);
  QTreeWidgetItem *file = new QTreeWidgetItem(group_item, QStringList() << DisplayText(QString(), QStringList() << name));
  file->setData(Column_Name, kRoleKind, static_cast<int>(Kind::File));
  file->setData(Column_Name, kRoleProposal, index);
  file->setExpanded(proposal.match != TagProposal::Match::Missing);
  if (certain && !proposal.writable) file->setText(Column_State, tr("The file can't be changed"));
  else if (proposal.match == TagProposal::Match::Uncertain) file->setText(Column_State, tr("Choose the file with the context menu"));

  const auto add_row = [file, index](const Kind kind, const QString &title) {
    QTreeWidgetItem *item = new QTreeWidgetItem(file, QStringList() << title);
    item->setData(Column_Name, kRoleKind, static_cast<int>(kind));
    item->setData(Column_Name, kRoleProposal, index);
    return item;
  };

  for (const TagProposal::Field &field : proposal.fields) {
    QTreeWidgetItem *item = add_row(Kind::Field, FieldTitle(field.field));
    item->setData(Column_Name, kRoleField, field.field);
    item->setText(Column_Here, DisplayText(field.field, field.here));
    const QList<TagVersion> &versions = field.decision.versions;
    const bool conflict = field.decision.result == TagDecision::Result::Conflict;
    item->setData(Column_Name, kRoleConflict, conflict);

    QStringList others;
    QString details = FieldTitle(field.field) + u"\n\n"_s + tr("Here:") + u'\n' + FullText(field.field, field.here);
    QCryptographicHash hash(QCryptographicHash::Sha1);
    hash.addData(field.here.join(QChar(0)).toUtf8());
    QList<QStringList> values;
    for (const TagVersion &version : versions) {
      if (!values.contains(version.value)) {
        values << version.value;
        others << DisplayText(field.field, version.value);
      }
      details += u"\n\n"_s + VersionSource(version) + u":\n"_s + FullText(field.field, version.value);
      hash.addData(QJsonDocument(version.stamp.ToJson()).toJson(QJsonDocument::Compact));
    }
    if (!versions.isEmpty() && !versions.first().old.isEmpty()) item->setText(Column_Before, DisplayText(field.field, versions.first().old.first()));
    item->setText(Column_Other, others.join(u" | "_s));
    item->setData(Column_Name, kRoleDetails, details);
    item->setData(Column_Name, kRoleKey, u"%1/%2/%3"_s.arg(proposal.song_id).arg(field.field, QString::fromLatin1(hash.result().toHex())));

    if (!field.supported) {
      item->setText(Column_State, tr("The file format doesn't have this field"));
      continue;
    }
    if (!conflict) item->setText(Column_State, tr("New"));
    else switch (field.decision.reason) {
      case TagDecision::Reason::ChangedOutside: item->setText(Column_State, tr("Conflict: changed here by another program")); break;
      case TagDecision::Reason::UnknownStart: item->setText(Column_State, tr("Conflict: there was another value before")); break;
      case TagDecision::Reason::Untrusted: item->setText(Column_State, tr("Conflict: the list of the device is not plausible")); break;
      case TagDecision::Reason::Independent:
      case TagDecision::Reason::None: item->setText(Column_State, tr("Conflict: changed on several devices")); break;
    }
    if (!proposal.writable) continue;

    QList<Option> options;
    options << Option{Action::Later, tr("Later"), QStringList()};
    for (const QStringList &value : std::as_const(values)) {
      if (value == field.here) continue;
      options << Option{Action::TakeOver, conflict ? tr("For all devices: %1").arg(DisplayText(field.field, value)) : tr("Take over"), value};
    }
    if (conflict) options << Option{Action::KeepForAll, tr("For all devices: the value here"), field.here};
    options << Option{Action::Decline, tr("Not on this computer"), QStringList()};
    AddOptions(item, options, conflict ? 0 : 1);
  }

  if (!certain) {
    for (const TagChange &change : proposal.changes) {
      for (auto it = change.fields.constBegin(); it != change.fields.constEnd(); ++it) {
        QTreeWidgetItem *item = add_row(Kind::Info, FieldTitle(it.key()));
        if (!it.value().old.isEmpty()) item->setText(Column_Before, DisplayText(it.key(), it.value().old.first()));
        item->setText(Column_Other, DisplayText(it.key(), it.value().value));
        item->setData(Column_Name, kRoleDetails, QString(FieldTitle(it.key()) + u"\n\n"_s + VersionSource(it.value()) + u":\n"_s + FullText(it.key(), it.value().value)));
      }
    }
  }
  for (const QString &field : proposal.unsupported) {
    add_row(Kind::Info, FieldTitle(field))->setText(Column_State, tr("Not supported by this version"));
  }
  if (proposal.cover != TagChange::Cover::Unchanged) {
    QTreeWidgetItem *item = add_row(Kind::Cover, tr("Cover"));
    item->setText(Column_State, proposal.cover == TagChange::Cover::Removed ? tr("Removed on the other device") : tr("Changed on the other device"));
    item->setData(Column_Name, kRoleDetails, tr("Covers are not in the sync folder. The cover can be searched with the context menu."));
    item->setData(Column_Name, kRoleKey, u"%1/cover/%2"_s.arg(proposal.song_id).arg(proposal.cover_time.ToString()));
    if (certain) AddOptions(item, QList<Option>() << Option{Action::Later, tr("Later"), QStringList()} << Option{Action::Seen, tr("Done"), QStringList()}, 0);
  }

}

void TagSyncDialog::UpdateProposals() {

  const int scroll = tree_->verticalScrollBar()->value();
  updating_ = true;
  tree_->setUpdatesEnabled(false);
  tree_->clear();
  groups_.clear();
  options_.clear();

  // What is here first, the ones without a file at the end.
  const QList<TagProposal> &proposals = module_->proposals();
  for (const TagProposal::Match match : {TagProposal::Match::Certain, TagProposal::Match::Uncertain, TagProposal::Match::Missing}) {
    QList<int> indexes;
    for (int i = 0; i < proposals.count(); ++i) {
      if (proposals.at(i).match == match) indexes << i;
    }
    std::stable_sort(indexes.begin(), indexes.end(), [&proposals](const int a, const int b) {
      const Song &song_a = proposals.at(a).song;
      const Song &song_b = proposals.at(b).song;
      const int albums = QString::localeAwareCompare(song_a.effective_albumartist() + song_a.album(), song_b.effective_albumartist() + song_b.album());
      return albums == 0 ? song_a.url() < song_b.url() : albums < 0;
    });
    for (const int index : std::as_const(indexes)) AddProposal(proposals.at(index), index);
  }

  tree_->setUpdatesEnabled(true);
  updating_ = false;
  tree_->verticalScrollBar()->setValue(scroll);
  ApplyFilter();
  ShowDetails();

}

QList<QTreeWidgetItem*> TagSyncDialog::DecisionItems() const {

  QList<QTreeWidgetItem*> items;
  for (int i = 0; i < tree_->topLevelItemCount(); ++i) {
    const QTreeWidgetItem *group = tree_->topLevelItem(i);
    for (int j = 0; j < group->childCount(); ++j) {
      const QTreeWidgetItem *file = group->child(j);
      for (int k = 0; k < file->childCount(); ++k) {
        if (options_.contains(file->child(k))) items << file->child(k);
      }
    }
  }
  return items;

}

void TagSyncDialog::ApplyFilter() {

  const Filter filter = static_cast<Filter>(filter_->currentData().toInt());
  const QList<TagProposal> &proposals = module_->proposals();
  for (int i = 0; i < tree_->topLevelItemCount(); ++i) {
    QTreeWidgetItem *group = tree_->topLevelItem(i);
    bool group_shown = false;
    for (int j = 0; j < group->childCount(); ++j) {
      QTreeWidgetItem *file = group->child(j);
      const bool matched = proposals.value(file->data(Column_Name, kRoleProposal).toInt()).match == TagProposal::Match::Certain;
      bool file_shown = filter == Filter::All || (filter == Filter::NotMatched && !matched);
      for (int k = 0; k < file->childCount(); ++k) {
        QTreeWidgetItem *item = file->child(k);
        const bool conflict = item->data(Column_Name, kRoleConflict).toBool();
        const bool shown = filter == Filter::All || (filter == Filter::NotMatched && !matched) || (filter == Filter::Conflicts && conflict) || (filter == Filter::Ready && matched && !conflict && options_.contains(item));
        item->setHidden(!shown);
        file_shown = file_shown || shown;
      }
      file->setHidden(!file_shown);
      group_shown = group_shown || file_shown;
    }
    group->setHidden(!group_shown);
  }
  UpdateButtons();

}

void TagSyncDialog::UpdateButtons() {

  int fields = 0;
  QSet<int> files;
  int conflicts = 0;
  const QList<QTreeWidgetItem*> items = DecisionItems();
  for (const QTreeWidgetItem *item : items) {
    const Option *option = CurrentOption(item);
    if (!option) continue;
    if (option->action == Action::Later) {
      if (item->data(Column_Name, kRoleConflict).toBool()) ++conflicts;
      continue;
    }
    ++fields;
    files.insert(item->data(Column_Name, kRoleProposal).toInt());
  }
  button_apply_->setEnabled(fields > 0);
  if (module_->proposals().isEmpty()) {
    label_status_->setText(tr("There are no open changes."));
    return;
  }
  QStringList texts;
  texts << tr("%n decision(s)", "", fields) + u' ' + tr("for %n file(s).", "", static_cast<int>(files.count()));
  if (conflicts > 0) texts << tr("%n conflict(s) not decided.", "", conflicts);
  if (files.count() > kMaxFiles) texts << tr("At most %1 files are applied at once.").arg(kMaxFiles);
  // The filter hides nothing from what is applied.
  const auto hidden = std::count_if(items.begin(), items.end(), [this](QTreeWidgetItem *item) {
    const Option *option = CurrentOption(item);
    return option && option->action != Action::Later && item->isHidden();
  });
  if (hidden > 0) texts << tr("%n of the decisions are hidden by the filter and are not applied.", "", static_cast<int>(hidden));
  label_status_->setText(texts.join(u' '));

}

void TagSyncDialog::ShowDetails() {

  const QTreeWidgetItem *item = tree_->currentItem();
  label_details_->setText(item ? item->data(Column_Name, kRoleDetails).toString() : QString());

}

void TagSyncDialog::SetAction(QTreeWidgetItem *item, const Action action) {

  for (int i = 0; i < item->childCount(); ++i) SetAction(item->child(i), action);
  if (item->isHidden() || item->data(Column_Name, kRoleKind).toInt() != static_cast<int>(Kind::Field)) return;
  const QList<Option> options = options_.value(item);
  QList<int> fitting;
  for (int i = 0; i < options.count(); ++i) {
    if (options.at(i).action == action) fitting << i;
  }
  // Which one of several values is meant isn't clear.
  if (fitting.count() == 1) SetCurrent(item, fitting.first());

}

void TagSyncDialog::ShowMenu(const QPoint &pos) {

  QTreeWidgetItem *item = tree_->itemAt(pos);
  if (!item) return;
  const Kind kind = static_cast<Kind>(item->data(Column_Name, kRoleKind).toInt());
  QMenu menu(this);

  if (kind != Kind::Group) {
    const TagProposal proposal = module_->proposals().value(item->data(Column_Name, kRoleProposal).toInt());
    if (proposal.match == TagProposal::Match::Certain) {
      if (kind == Kind::Cover) menu.addAction(tr("Search for the cover..."), this, [this, proposal]() { Q_EMIT SearchCover(proposal.song); });
    }
    else if (!proposal.changes.isEmpty()) {
      const TagChange change = proposal.changes.first();
      for (const qint64 id : proposal.candidates) {
        const QString filename = module_->FileName(id);
        if (!filename.isEmpty()) menu.addAction(DisplayText(QString(), QStringList() << filename).replace(u'&', "&&"_L1), this, [this, change, id]() { module_->ChooseSong(change, id); });
      }
      menu.addAction(tr("Choose a file..."), this, [this, change]() { ChooseFile(change); });
    }
  }
  if (kind == Kind::Group || kind == Kind::File || (kind == Kind::Field && options_.contains(item))) {
    if (!menu.isEmpty()) menu.addSeparator();
    menu.addAction(tr("Everything from the other device"), this, [this, item]() { SetAction(item, Action::TakeOver); UpdateButtons(); });
    menu.addAction(tr("Everything from here, for all devices"), this, [this, item]() { SetAction(item, Action::KeepForAll); UpdateButtons(); });
    menu.addAction(tr("Not on this computer"), this, [this, item]() { SetAction(item, Action::Decline); UpdateButtons(); });
    menu.addAction(tr("Later"), this, [this, item]() { SetAction(item, Action::Later); UpdateButtons(); });
  }
  if (!menu.isEmpty()) menu.exec(tree_->viewport()->mapToGlobal(pos));

}

void TagSyncDialog::ChooseFile(const TagChange &change) {

  const QString filename = QFileDialog::getOpenFileName(this, tr("Choose the file for \"%1\"").arg(DisplayText(QString(), QStringList() << change.song.title)));
  if (filename.isEmpty()) return;
  const qint64 id = module_->SongId(collection_backend_->GetSongByUrl(QUrl::fromLocalFile(filename)));
  if (id == -1) {
    label_status_->setText(tr("This file is not in the collection."));
    return;
  }
  module_->ChooseSong(change, id);

}

void TagSyncDialog::Apply() {

  const QList<TagProposal> proposals = module_->proposals();
  QList<TagSyncModule::Choice> accepted;
  QList<TagSyncModule::Choice> declined;
  QList<qint64> covers;
  SongList songs;
  QSet<int> files;
  QStringList done;
  const QList<QTreeWidgetItem*> items = DecisionItems();
  for (const QTreeWidgetItem *item : items) {
    const Option *option = CurrentOption(item);
    if (!option || option->action == Action::Later || item->isHidden()) continue;
    const int index = item->data(Column_Name, kRoleProposal).toInt();
    if (!files.contains(index) && files.count() >= kMaxFiles) continue;
    files.insert(index);
    const TagProposal proposal = proposals.value(index);
    TagSyncModule::Choice choice;
    choice.song_id = proposal.song_id;
    choice.field = item->data(Column_Name, kRoleField).toString();
    choice.value = option->value;
    done << item->data(Column_Name, kRoleKey).toString();
    switch (option->action) {
      case Action::TakeOver:
        if (songs.isEmpty() || songs.last().url() != proposal.song.url()) songs << proposal.song;
        accepted << choice;
        break;
      case Action::KeepForAll:
        accepted << choice;
        break;
      case Action::Decline:
        declined << choice;
        break;
      case Action::Seen:
        covers << proposal.song_id;
        break;
      case Action::Later:
        break;
    }
  }
  for (const QString &key : std::as_const(done)) chosen_.remove(key);

  if (!declined.isEmpty()) module_->Decline(declined);
  for (const qint64 id : std::as_const(covers)) module_->CoverSeen(id);
  if (accepted.isEmpty()) return;
  if (songs.isEmpty()) module_->Accept(accepted);
  else Q_EMIT TakeOver(songs, accepted);

}
