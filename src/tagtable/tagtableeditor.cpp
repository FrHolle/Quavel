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

#include "config.h"

#include "tagtableeditor.h"

#include <memory>
#include <optional>
#include <algorithm>

#include <QBoxLayout>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QSplitter>
#include <QScrollArea>
#include <QTableView>
#include <QHeaderView>
#include <QStandardItemModel>
#include <QItemSelectionModel>
#include <QItemSelection>
#include <QComboBox>
#include <QLineEdit>
#include <QTimer>
#include <QAbstractItemDelegate>
#include <QLabel>
#include <QPushButton>
#include <QToolBar>
#include <QToolButton>
#include <QAction>
#include <QMenu>
#include <QMessageBox>
#include <QUndoStack>
#include <QCloseEvent>
#include <QFile>
#include <QSaveFile>
#include <QFileInfo>
#include <QDir>
#include <QImage>
#include <QPixmap>
#include <QKeySequence>
#include <QSet>
#include <QHash>
#include <QUrl>
#include <QFileDialog>
#include <QStandardPaths>
#include <QTextStream>
#include <QProgressDialog>
#include <QMimeData>
#include <QClipboard>
#include <QGuiApplication>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QContextMenuEvent>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QFocusEvent>
#include <QPalette>
#include <QBuffer>
#include <QImageReader>
#include <QDirIterator>
#include <QCollator>

#include "core/settings.h"
#include "utilities/imageutils.h"
#include "utilities/mimeutils.h"
#include "utilities/strutils.h"
#include "constants/filefilterconstants.h"
#include "constants/timeconstants.h"
#include "covermanager/albumcoverloaderoptions.h"
#include "covermanager/animatedcoverdialog.h"
#include "utilities/coverutils.h"
#include "core/logging.h"
#include "core/iconloader.h"
#include "tagger/taggerclient.h"
#include "tagger/taggerreply.h"
#include "tagger/taggerresult.h"
#include "collection/collectionbackend.h"
#include "songeditor/tageditor.h"
#include "songeditor/lyricseditor.h"
#include "tagtablemodel.h"
#include "tagmultivalues.h"
#include "tagtablefiltermodel.h"
#include "plaintextmessagebox.h"
#include "tagconverterdialog.h"
#include "tagformatparser.h"
#include "extendedtagsdialog.h"
#include "tagsourcedialog.h"
#include "tagactions.h"
#include "tagactionsdialog.h"
#include "tagexport.h"
#include "tagexporttemplatedialog.h"
#include "tagplaylist.h"
#include "tagtempodialog.h"
#include "core/mimedata.h"
#include "core/networkaccessmanager.h"
#include "tagger/savetagcoverdata.h"
#ifdef HAVE_TAGFETCHER
#  include "tagfetcher/tagfetcher.h"
#  include "songeditor/trackselectiondialog.h"
#endif

using namespace Qt::Literals::StringLiterals;
using std::make_shared;

namespace {

constexpr char kSettingsGroup[] = "TagTableEditor";
// The field of the combo boxes of the field panel.
constexpr char kFieldProperty[] = "tag_field";
constexpr char kColumnsState[] = "columns_state_2";
// The state from before the table had the additional fields, versions without them still use it.
constexpr char kColumnsStateWithoutAdditional[] = "columns_state";
// The state from before the table had the BPM. Versions without the BPM still use it, with a state with more columns they would show an empty column.
constexpr char kOldColumnsState[] = "table_state";
constexpr int kMaxComboValues = 50;
constexpr int kCoverSize = 160;

QString KeepText() { return QObject::tr("<keep>"); }
QString BlankText() { return QObject::tr("<blank>"); }
QString CoverWrittenText() { return TagTableEditor::tr("A cover is written to the files right away, other changes only when saving."); }
QString SameFilenameText() { return TagTableEditor::tr("The same file name can't be set for several files, use the converter Tag - Filename instead."); }

// Takes over the columns from a state which was saved when the table had fewer columns.
// The state is not restored in the table itself: Qt 6.9 and newer add the missing columns without adding them to the length of the header, the state saved afterwards can't be restored anymore.
void RestoreColumnsFromOldState(QHeaderView *header, const QByteArray &state, const int old_column_count) {

  QStandardItemModel old_model(0, old_column_count);
  QHeaderView old_header(Qt::Horizontal);
  old_header.setModel(&old_model);
  if (!old_header.restoreState(state)) return;

  for (int visual_index = 0; visual_index < old_column_count; ++visual_index) {
    const int column = old_header.logicalIndex(visual_index);
    if (column < 0) continue;
    const bool hidden = old_header.isSectionHidden(column);
    // The size of a hidden column is 0.
    old_header.setSectionHidden(column, false);
    header->resizeSection(column, old_header.sectionSize(column));
    header->setSectionHidden(column, hidden);
    header->moveSection(header->visualIndex(column), visual_index);
  }
  header->setSortIndicator(old_header.sortIndicatorSection(), old_header.sortIndicatorOrder());

}

}  // namespace

TagTableEditor::TagTableEditor(const SharedPtr<NetworkAccessManager> network,
                               const SharedPtr<TaggerClient> tagger_client,
                               const SharedPtr<CollectionBackend> collection_backend,
                               const SharedPtr<AlbumCoverLoader> albumcover_loader,
                               const SharedPtr<CurrentAlbumCoverLoader> current_albumcover_loader,
                               const SharedPtr<CoverProviders> cover_providers,
                               const SharedPtr<LyricsProviders> lyrics_providers,
                               const SharedPtr<StreamingServices> streaming_services,
                               const SharedPtr<CredentialsManager> credentials_manager,
                               QWidget *parent)
    : QDialog(parent),
      network_(network),
      tagger_client_(tagger_client),
      collection_backend_(collection_backend),
      albumcover_loader_(albumcover_loader),
      current_albumcover_loader_(current_albumcover_loader),
      cover_providers_(cover_providers),
      lyrics_providers_(lyrics_providers),
      streaming_services_(streaming_services),
      credentials_manager_(credentials_manager),
      model_(new TagTableModel(this)),
      proxy_(new TagTableFilterModel(model_, this)),
      table_(new QTableView(this)),
      toolbar_(new QToolBar(this)),
      action_save_(nullptr),
      action_undo_(nullptr),
      action_redo_(nullptr),
      action_undo_save_(nullptr),
      action_compact_(nullptr),
      table_panel_(nullptr),
      panel_layout_(nullptr),
      button_previous_(new QPushButton(IconLoader::Load(u"go-previous"_s), tr("Previous"), this)),
      button_next_(new QPushButton(IconLoader::Load(u"go-next"_s), tr("Next"), this)),
      compact_(false),
      button_undo_save_(new QToolButton(this)),
      menu_checks_(new QMenu(this)),
      button_checks_(new QToolButton(this)),
      button_check_again_(new QToolButton(this)),
      button_show_all_(new QToolButton(this)),
      label_checks_(new QLabel(this)),
      left_out_(0),
      restoring_selection_(false),
      button_more_fields_(new QToolButton(this)),
      panel_more_fields_(new QWidget(this)),
      label_cover_(new QLabel(this)),
      label_cover_info_(new QLabel(this)),
      label_status_(new QLabel(this)),
      updating_field_panel_(false),
      updating_checks_(false),
      save_pending_(0),
      close_after_save_(false),
      updating_rows_(false),
      saved_without_undo_(0),
      undone_files_(0) {

  setWindowTitle(tr("Edit tags"));
  setWindowFlags(windowFlags() | Qt::WindowMaximizeButtonHint | Qt::WindowMinimizeButtonHint);
  resize(1200, 720);

  QVBoxLayout *layout = new QVBoxLayout(this);
  layout->setContentsMargins(6, 6, 6, 6);

  // Toolbar
  toolbar_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
  QMenu *menu_folder = new QMenu(this);
  QAction *action_open_folder = menu_folder->addAction(IconLoader::Load(u"document-open-folder"_s), tr("Open folder..."), this, qOverload<>(&TagTableEditor::OpenFolder));
  action_open_folder->setShortcut(QKeySequence::Open);
  addAction(action_open_folder);
  QAction *action_subdirectories = menu_folder->addAction(tr("Include subfolders"));
  action_subdirectories->setCheckable(true);
  action_subdirectories->setObjectName(u"action_subdirectories"_s);
  {
    Settings s;
    s.beginGroup(QLatin1String(kSettingsGroup));
    action_subdirectories->setChecked(s.value("folder_subdirectories", true).toBool());
    s.endGroup();
  }
  QObject::connect(action_subdirectories, &QAction::toggled, this, [](const bool checked) {
    Settings s;
    s.beginGroup(QLatin1String(kSettingsGroup));
    s.setValue("folder_subdirectories", checked);
    s.endGroup();
  });
  QToolButton *button_folder = new QToolButton(this);
  button_folder->setText(tr("Open folder"));
  button_folder->setToolTip(tr("Opens the audio files of a folder, without adding them to the collection."));
  button_folder->setIcon(IconLoader::Load(u"document-open-folder"_s));
  button_folder->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
  button_folder->setPopupMode(QToolButton::MenuButtonPopup);
  button_folder->setDefaultAction(action_open_folder);
  button_folder->setMenu(menu_folder);
  toolbar_->addWidget(button_folder);
  action_save_ = toolbar_->addAction(IconLoader::Load(u"document-save"_s), tr("Save"), this, &TagTableEditor::Save);
  action_save_->setShortcut(QKeySequence::Save);
  action_undo_ = model_->undo_stack()->createUndoAction(this, tr("Undo"));
  action_undo_->setIcon(IconLoader::Load(u"edit-undo"_s));
  action_undo_->setShortcut(QKeySequence::Undo);
  toolbar_->addAction(action_undo_);
  // Not with the shortcut of undo, which only changes the table, this writes to the files.
  action_undo_save_ = new QAction(IconLoader::Load(u"edit-undo"_s), tr("Take back last save"), this);
  action_undo_save_->setObjectName(u"action_undo_save"_s);
  action_undo_save_->setToolTip(UndoLastSaveToolTip());
  QObject::connect(action_undo_save_, &QAction::triggered, this, &TagTableEditor::UndoLastSave);
  if (QToolButton *button_undo = qobject_cast<QToolButton*>(toolbar_->widgetForAction(action_undo_))) {
    QMenu *menu_undo = new QMenu(button_undo);
    menu_undo->setToolTipsVisible(true);
    menu_undo->addAction(action_undo_save_);
    button_undo->setMenu(menu_undo);
    button_undo->setPopupMode(QToolButton::MenuButtonPopup);
  }
  action_redo_ = model_->undo_stack()->createRedoAction(this, tr("Redo"));
  action_redo_->setIcon(IconLoader::Load(u"edit-redo"_s));
  action_redo_->setShortcut(QKeySequence::Redo);
  toolbar_->addAction(action_redo_);
  QAction *action_reload = toolbar_->addAction(IconLoader::Load(u"view-refresh"_s), tr("Reload"), this, &TagTableEditor::Reload);
  action_reload->setShortcut(QKeySequence::Refresh);
  toolbar_->addSeparator();

  QMenu *menu_converters = new QMenu(this);
  QAction *action_filename_to_tag = menu_converters->addAction(tr("Filename - Tag..."), this, &TagTableEditor::FilenameToTag);
  action_filename_to_tag->setShortcut(Qt::ALT | Qt::Key_1);
  QAction *action_tag_to_filename = menu_converters->addAction(tr("Tag - Filename..."), this, &TagTableEditor::TagToFilename);
  action_tag_to_filename->setShortcut(Qt::ALT | Qt::Key_2);
  QAction *action_tag_to_tag = menu_converters->addAction(tr("Tag - Tag..."), this, &TagTableEditor::TagToTag);
  action_tag_to_tag->setShortcut(Qt::ALT | Qt::Key_3);
  addActions(menu_converters->actions());
  QToolButton *button_converters = new QToolButton(this);
  button_converters->setText(tr("Converters"));
  button_converters->setIcon(IconLoader::Load(u"edit-rename"_s));
  button_converters->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
  button_converters->setPopupMode(QToolButton::InstantPopup);
  button_converters->setMenu(menu_converters);
  toolbar_->addWidget(button_converters);

  QAction *action_extended = toolbar_->addAction(IconLoader::Load(u"document-properties"_s), tr("Extended tags..."), this, &TagTableEditor::ExtendedTags);
  action_extended->setShortcut(Qt::ALT | Qt::Key_T);
  QMenu *menu_actions = new QMenu(this);
  QAction *action_actions = menu_actions->addAction(tr("Actions..."), this, &TagTableEditor::Actions);
  action_actions->setShortcut(Qt::ALT | Qt::Key_6);
  QAction *action_quick = menu_actions->addAction(tr("Quick action..."), this, &TagTableEditor::QuickAction);
  action_quick->setShortcut(Qt::ALT | Qt::Key_5);
  QAction *action_tempo = menu_actions->addAction(tr("Estimate tempo (BPM)..."), this, &TagTableEditor::EstimateTempo);
  action_tempo->setShortcut(Qt::ALT | Qt::Key_7);
  addAction(action_actions);
  addAction(action_quick);
  addAction(action_tempo);
  QObject::connect(menu_actions, &QMenu::aboutToShow, this, [this, menu_actions, action_actions, action_quick, action_tempo]() {
    // The action groups can be run directly from the menu.
    const QList<QAction*> actions = menu_actions->actions();
    for (QAction *action : actions) {
      if (action != action_actions && action != action_quick && action != action_tempo) {
        menu_actions->removeAction(action);
        action->deleteLater();
      }
    }
    const QList<TagActions::Group> groups = TagActions::LoadGroups();
    if (!groups.isEmpty()) menu_actions->addSeparator();
    for (int i = 0; i < groups.count(); ++i) {
      menu_actions->addAction(groups.at(i).name, this, [this, i]() { RunActionGroup(i); });
    }
  });
  QToolButton *button_actions = new QToolButton(this);
  button_actions->setText(tr("Actions"));
  button_actions->setIcon(IconLoader::Load(u"edit-find"_s));
  button_actions->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
  button_actions->setPopupMode(QToolButton::InstantPopup);
  button_actions->setMenu(menu_actions);
  toolbar_->addWidget(button_actions);

  QMenu *menu_sources = new QMenu(this);
  menu_sources->setToolTipsVisible(true);
  QAction *action_sources = menu_sources->addAction(tr("Search album (MusicBrainz, Discogs)..."), this, &TagTableEditor::TagSources);
  action_sources->setObjectName(u"action_tag_sources"_s);
  action_sources->setShortcut(Qt::ALT | Qt::Key_S);
  action_sources->setEnabled(network_ != nullptr);
  addAction(action_sources);
#ifdef HAVE_TAGFETCHER
  QAction *action_identify = menu_sources->addAction(tr("Identify songs by their sound (fingerprint)..."), this, &TagTableEditor::IdentifySongs);
  action_identify->setObjectName(u"action_identify"_s);
  action_identify->setToolTip(tr("Sends a fingerprint and the length of each file to AcoustID, and gets the tags from MusicBrainz. The files themselves are not sent."));
  action_identify->setEnabled(network_ != nullptr);
#endif
  QToolButton *button_sources = new QToolButton(this);
  button_sources->setText(tr("Search online"));
  button_sources->setIcon(IconLoader::Load(u"search"_s));
  button_sources->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
  button_sources->setPopupMode(QToolButton::InstantPopup);
  button_sources->setMenu(menu_sources);
  QAction *action_button_sources = toolbar_->addWidget(button_sources);
  QAction *action_lyrics = toolbar_->addAction(IconLoader::Load(u"view-media-lyrics"_s), tr("Lyrics..."), this, &TagTableEditor::EditLyrics);
  QAction *action_cover = toolbar_->addAction(IconLoader::Load(u"edit-rename"_s), tr("Cover and details..."), this, &TagTableEditor::EditCoverAndDetails);
  toolbar_->addSeparator();

  QMenu *menu_export = new QMenu(this);
  menu_export->addAction(tr("Export as CSV..."), this, &TagTableEditor::ExportCsv);
  menu_export->addAction(tr("Export as HTML..."), this, &TagTableEditor::ExportHtml);
  menu_export->addAction(tr("Export with template..."), this, &TagTableEditor::ExportTemplate);
  menu_export->addSeparator();
  menu_export->addAction(IconLoader::Load(u"document-new"_s), tr("New playlist from files"), this, &TagTableEditor::CreatePlaylist);
  menu_export->addAction(tr("Save playlist as M3U file..."), this, &TagTableEditor::SavePlaylistFile);
  QToolButton *button_export = new QToolButton(this);
  button_export->setText(tr("Export"));
  button_export->setIcon(IconLoader::Load(u"document-save-all"_s));
  button_export->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
  button_export->setPopupMode(QToolButton::InstantPopup);
  button_export->setMenu(menu_export);
  toolbar_->addWidget(button_export);

  QToolButton *button_columns = new QToolButton(this);
  button_columns->setText(tr("Columns"));
  button_columns->setToolButtonStyle(Qt::ToolButtonTextOnly);
  button_columns->setPopupMode(QToolButton::InstantPopup);
  QMenu *menu_columns = new QMenu(this);
  for (int column = 0; column < TagTableModel::ColumnCount; ++column) {
    QAction *action = menu_columns->addAction(TagTableModel::FieldTitle(TagTableModel::FieldForColumn(column)));
    action->setCheckable(true);
    action->setChecked(true);
    QObject::connect(action, &QAction::toggled, this, [this, column](const bool checked) { table_->setColumnHidden(column, !checked); });
  }
  QObject::connect(menu_columns, &QMenu::aboutToShow, this, [this, menu_columns]() {
    const QList<QAction*> actions = menu_columns->actions();
    for (int column = 0; column < actions.count(); ++column) {
      actions.at(column)->setChecked(!table_->isColumnHidden(column));
    }
  });
  button_columns->setMenu(menu_columns);
  toolbar_->addWidget(button_columns);

  // The tags which don't have a field have their own windows, also for one file.
  const QList<QAction*> compact_actions = QList<QAction*>() << action_save_ << action_undo_ << action_redo_ << action_extended << action_lyrics << action_cover << action_button_sources;
  const QList<QAction*> toolbar_actions = toolbar_->actions();
  for (QAction *action : toolbar_actions) {
    if (!compact_actions.contains(action)) table_actions_ << action;
  }
  for (QAction *action : {action_undo_, action_redo_}) {
    if (QToolButton *button = qobject_cast<QToolButton*>(toolbar_->widgetForAction(action))) button->setToolButtonStyle(Qt::ToolButtonIconOnly);
  }
  action_compact_ = new QAction(tr("Compact"), this);
  action_compact_->setObjectName(u"action_compact"_s);
  QObject::connect(action_compact_, &QAction::triggered, this, [this]() { SetCompact(!compact_); });
  // Next to the toolbar, so it's always visible, also when the window is too narrow for all actions.
  QToolButton *button_compact = new QToolButton(this);
  button_compact->setDefaultAction(action_compact_);
  button_compact->setToolButtonStyle(Qt::ToolButtonTextOnly);
  QHBoxLayout *toolbar_layout = new QHBoxLayout;
  toolbar_layout->addWidget(toolbar_, 1);
  toolbar_layout->addWidget(button_compact);
  layout->addLayout(toolbar_layout);

  // Field panel
  QWidget *panel = new QWidget(this);
  // The cover is below the fields, or next to them in the compact view.
  panel_layout_ = new QBoxLayout(QBoxLayout::TopToBottom, panel);
  panel_layout_->setContentsMargins(0, 0, 0, 0);
  QVBoxLayout *panel_layout = new QVBoxLayout;
  QVBoxLayout *cover_layout = new QVBoxLayout;
  QFormLayout *form = new QFormLayout;
  form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
  QFormLayout *form_more = new QFormLayout(panel_more_fields_);
  form_more->setContentsMargins(0, 0, 0, 0);
  form_more->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
  const QStringList additional_fields = TagTableModel::AdditionalFields();
  for (const QString &field : TagTableModel::EditableFields()) {
    QComboBox *combo = new QComboBox(panel);
    combo->setEditable(true);
    combo->setInsertPolicy(QComboBox::NoInsert);
    combo->setMinimumWidth(170);
    combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    combo->setMinimumContentsLength(16);
    (additional_fields.contains(field) ? form_more : form)->addRow(TagTableModel::FieldTitle(field) + u':', combo);
    // The label is only the name of the combo box, not of the line edit in it.
    combo->lineEdit()->setAccessibleName(TagTableModel::FieldTitle(field));
    if (field == "rating"_L1) combo->setToolTip(tr("The number of stars, from 0.5 to 5."));
    field_combos_.insert(field, combo);
    QObject::connect(combo, &QComboBox::editTextChanged, this, [this, field]() {
      if (updating_field_panel_) return;
      if (!field_panel_dirty_.contains(field)) field_panel_dirty_ << field;
      MarkFieldError(field, QString());
      // The text is applied before saving.
      if (save_pending_ == 0) action_save_->setEnabled(true);
    });
    // Queued, since the values of the list are set again when the value is applied.
    QObject::connect(combo, &QComboBox::activated, this, [this, field]() { FinishField(field, false); }, Qt::QueuedConnection);
    // The combo box has the focus, and gives the events to its line edit.
    combo->setProperty(kFieldProperty, field);
    combo->installEventFilter(this);
  }
  panel_layout->addLayout(form);
  button_more_fields_->setObjectName(u"button_more_fields"_s);
  button_more_fields_->setText(tr("More fields"));
  button_more_fields_->setToolTip(tr("Shows the fields for sorting, the compilation and the rating."));
  button_more_fields_->setCheckable(true);
  button_more_fields_->setAutoRaise(true);
  button_more_fields_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
  button_more_fields_->setArrowType(Qt::RightArrow);
  panel_more_fields_->setVisible(false);
  QObject::connect(button_more_fields_, &QToolButton::toggled, this, [this](const bool checked) {
    button_more_fields_->setArrowType(checked ? Qt::DownArrow : Qt::RightArrow);
    panel_more_fields_->setVisible(checked);
  });
  // Aligned, otherwise the fields could not get wider than they need to be.
  panel_layout->addWidget(button_more_fields_, 0, Qt::AlignLeft);
  panel_layout->addWidget(panel_more_fields_);

  label_cover_->setFixedSize(kCoverSize, kCoverSize);
  // The labels show file names and tags, they are never interpreted as rich text.
  label_cover_->setTextFormat(Qt::PlainText);
  label_cover_info_->setTextFormat(Qt::PlainText);
  label_status_->setTextFormat(Qt::PlainText);
  label_cover_->setAlignment(Qt::AlignCenter);
  label_cover_->setFrameShape(QFrame::StyledPanel);
  label_cover_->setObjectName(u"label_cover"_s);
  label_cover_->setAcceptDrops(true);
  label_cover_->setContextMenuPolicy(Qt::CustomContextMenu);
  label_cover_->setToolTip(tr("Right click to change the cover, double click to open the cover and details, or drop an image here.") + u'\n' + CoverWrittenText());
  label_cover_->installEventFilter(this);
  QObject::connect(label_cover_, &QLabel::customContextMenuRequested, this, &TagTableEditor::ShowCoverMenu);
  label_cover_info_->setWordWrap(true);
  label_cover_info_->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
  panel_layout->addStretch();
  cover_layout->addWidget(label_cover_, 0, Qt::AlignHCenter);
  cover_layout->addWidget(label_cover_info_);
  cover_layout->addStretch();
  panel_layout_->addLayout(panel_layout);
  panel_layout_->addSpacing(8);
  panel_layout_->addLayout(cover_layout, 1);

  QScrollArea *scroll = new QScrollArea(this);
  scroll->setWidget(panel);
  scroll->setWidgetResizable(true);
  scroll->setMinimumWidth(300);

  // Table
  proxy_->setSortRole(Qt::EditRole);
  proxy_->setSortCaseSensitivity(Qt::CaseInsensitive);
  table_->setModel(proxy_);
  table_->setAccessibleName(tr("Files"));
  if (QAbstractButton *button_select_all = table_->findChild<QAbstractButton*>()) button_select_all->setAccessibleName(tr("Select all"));
  table_->setSortingEnabled(true);
  table_->sortByColumn(-1, Qt::AscendingOrder);
  table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  table_->setSelectionMode(QAbstractItemView::ExtendedSelection);
  table_->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed | QAbstractItemView::SelectedClicked);
  table_->setAlternatingRowColors(true);
  table_->setWordWrap(false);
  table_->verticalHeader()->setDefaultSectionSize(table_->fontMetrics().height() + 6);
  table_->horizontalHeader()->setSectionsMovable(true);
  table_->horizontalHeader()->setStretchLastSection(true);

  // Checks for incomplete tags, above the table
  const QList<TagTableFilterModel::Check> checks = TagTableFilterModel::Checks();
  for (const TagTableFilterModel::Check check : checks) {
    QAction *action = menu_checks_->addAction(TagTableFilterModel::CheckTitle(check), this, &TagTableEditor::ApplyChecks);
    action->setCheckable(true);
    action->setData(static_cast<int>(check));
    action->setToolTip(TagTableFilterModel::CheckToolTip(check));
  }
  menu_checks_->setToolTipsVisible(true);
  QObject::connect(menu_checks_, &QMenu::aboutToShow, this, &TagTableEditor::UpdateChecksMenu);
  button_checks_->setText(tr("Incomplete tags"));
  button_checks_->setToolTip(tr("Shows only the files found by at least one of the selected checks."));
  button_checks_->setIcon(IconLoader::Load(u"edit-find"_s));
  button_checks_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
  button_checks_->setPopupMode(QToolButton::InstantPopup);
  button_checks_->setMenu(menu_checks_);
  button_show_all_->setText(tr("Show all files"));
  QObject::connect(button_show_all_, &QToolButton::clicked, this, &TagTableEditor::ShowAllFiles);
  button_check_again_->setText(tr("Check again"));
  button_check_again_->setToolTip(tr("Edited files stay in the table until the files are checked again."));
  QObject::connect(button_check_again_, &QToolButton::clicked, this, &TagTableEditor::ApplyChecks);
  label_checks_->setTextFormat(Qt::PlainText);
  label_checks_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);

  QWidget *table_panel = new QWidget(this);
  QVBoxLayout *table_layout = new QVBoxLayout(table_panel);
  table_layout->setContentsMargins(0, 0, 0, 0);
  QHBoxLayout *checks_layout = new QHBoxLayout;
  checks_layout->addWidget(button_checks_);
  checks_layout->addWidget(label_checks_, 1);
  checks_layout->addWidget(button_check_again_);
  checks_layout->addWidget(button_show_all_);
  table_layout->addLayout(checks_layout);
  table_layout->addWidget(table_, 1);

  QSplitter *splitter = new QSplitter(Qt::Horizontal, this);
  splitter->addWidget(scroll);
  splitter->addWidget(table_panel);
  table_panel_ = table_panel;
  splitter->setStretchFactor(0, 0);
  splitter->setStretchFactor(1, 1);
  splitter->setObjectName(u"splitter"_s);
  layout->addWidget(splitter, 1);

  QHBoxLayout *bottom = new QHBoxLayout;
  button_previous_->setObjectName(u"button_previous"_s);
  button_previous_->setShortcut(QKeySequence::Back);
  button_next_->setObjectName(u"button_next"_s);
  button_next_->setShortcut(QKeySequence::Forward);
  for (QPushButton *button : {button_previous_, button_next_}) {
    // The field which is edited keeps the focus, so the same field of the next file can be edited.
    button->setFocusPolicy(Qt::NoFocus);
    button->hide();
    bottom->addWidget(button);
  }
  QObject::connect(button_previous_, &QPushButton::clicked, this, &TagTableEditor::PreviousFile);
  QObject::connect(button_next_, &QPushButton::clicked, this, &TagTableEditor::NextFile);
  bottom->addWidget(label_status_, 1);
  button_undo_save_->setObjectName(u"button_undo_save"_s);
  button_undo_save_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
  button_undo_save_->setDefaultAction(action_undo_save_);
  bottom->addWidget(button_undo_save_);
  QPushButton *button_tag_editor = new QPushButton(IconLoader::Load(u"edit-rename"_s), tr("Edit track details..."), this);
  button_tag_editor->setObjectName(u"button_tag_editor"_s);
  button_tag_editor->setAutoDefault(false);
  button_tag_editor->setToolTip(tr("Closes this window and opens all its files in the editor with the cover, the rating, the statistics and the fields for sorting."));
  QObject::connect(button_tag_editor, &QPushButton::clicked, this, &TagTableEditor::SwitchToTagEditor);
  bottom->addWidget(button_tag_editor);
  QPushButton *button_close = new QPushButton(tr("Close"), this);
  QObject::connect(button_close, &QPushButton::clicked, this, &TagTableEditor::reject);
  bottom->addWidget(button_close);
  layout->addLayout(bottom);

  QObject::connect(table_->selectionModel(), &QItemSelectionModel::selectionChanged, this, &TagTableEditor::TableSelectionChanged);
  // When many rows are changed one after the other, the status is updated once at the end.
  QObject::connect(model_, &TagTableModel::dataChanged, this, [this]() { if (save_pending_ == 0 && !updating_rows_) UpdateStatus(); });
  QObject::connect(model_, &TagTableModel::modelReset, this, &TagTableEditor::UpdateStatus);
  QObject::connect(model_->undo_stack(), &QUndoStack::indexChanged, this, &TagTableEditor::SongsChanged);

  // Enter is for the fields and the cells, it must not click on a button like Close.
  const QList<QPushButton*> buttons = findChildren<QPushButton*>();
  for (QPushButton *button : buttons) button->setAutoDefault(false);

  LoadSettings();
  UpdateStatus();

}

TagTableEditor::~TagTableEditor() {

  // The undo stack is cleared when it's deleted, after the members used by the slots.
  QObject::disconnect(model_->undo_stack(), nullptr, this, nullptr);
  SaveSettings();

}

void TagTableEditor::LoadSettings() {

  Settings s;
  s.beginGroup(QLatin1String(kSettingsGroup));
  if (s.contains("geometry")) restoreGeometry(s.value("geometry").toByteArray());
  QHeaderView *header = table_->horizontalHeader();
  if (s.contains(kColumnsState)) {
    header->restoreState(s.value(kColumnsState).toByteArray());
  }
  else {
    if (s.contains(kColumnsStateWithoutAdditional)) {
      RestoreColumnsFromOldState(header, s.value(kColumnsStateWithoutAdditional).toByteArray(), TagTableModel::Column_TitleSort);
    }
    else {
      if (s.contains(kOldColumnsState)) RestoreColumnsFromOldState(header, s.value(kOldColumnsState).toByteArray(), TagTableModel::Column_Bpm);
      // The BPM come after the first columns in the model, but are shown after the genre.
      header->moveSection(header->visualIndex(TagTableModel::Column_Bpm), header->visualIndex(TagTableModel::Column_Genre) + 1);
    }
    const QStringList fields = TagTableModel::AdditionalFields();
    for (const QString &field : fields) header->setSectionHidden(TagTableModel::ColumnForField(field), true);
  }
  button_more_fields_->setChecked(s.value("more_fields", false).toBool());
  if (QSplitter *splitter = findChild<QSplitter*>(u"splitter"_s)) {
    if (s.contains("splitter_state")) splitter->restoreState(s.value("splitter_state").toByteArray());
  }
  compact_size_ = s.value("compact_size").toSize();
  s.endGroup();

}

void TagTableEditor::SaveSettings() {

  Settings s;
  s.beginGroup(QLatin1String(kSettingsGroup));
  s.setValue("geometry", compact_ ? table_geometry_ : saveGeometry());
  if (compact_ || compact_size_.isValid()) s.setValue("compact_size", compact_ && !isMaximized() ? size() : compact_size_);
  s.setValue(kColumnsState, table_->horizontalHeader()->saveState());
  s.setValue("more_fields", button_more_fields_->isChecked());
  if (QSplitter *splitter = findChild<QSplitter*>(u"splitter"_s)) {
    s.setValue("splitter_state", compact_ ? table_splitter_state_ : splitter->saveState());
  }
  s.endGroup();

}

bool TagTableEditor::IsSupported(const Song &song) {
  return song.IsEditable() && song.url().isLocalFile() && !song.has_cue() && !song.is_stream();
}

bool TagTableEditor::SetSongs(const SongList &songs, const std::function<void()> &opened) {

  if (!MaybeSave(tr("The tag table has unsaved changes. Save them before opening other files?"), [this, songs, opened]() { SetSongs(SongsWithNewUrls(songs), opened); })) return false;

  SongList supported;
  QSet<QString> filenames;
  int left_out = 0;
  for (const Song &song : songs) {
    if (!IsSupported(song)) {
      ++left_out;
      continue;
    }
    const QString filename = song.url().toLocalFile();
    if (filenames.contains(filename)) continue;
    filenames << filename;
    supported << ReloadTableSong(song);
  }

  folder_.clear();
  left_out_ = left_out;
  ShowSongs(supported);
  if (opened) opened();

  return true;

}

SongList TagTableEditor::SongsWithNewUrls(const SongList &songs) const {

  SongList new_songs = songs;
  for (Song &song : new_songs) {
    const QUrl url = renamed_files_.value(song.url());
    if (url.isEmpty()) continue;
    song.set_url(url);
    song.set_basefilename(QFileInfo(url.toLocalFile()).fileName());
  }
  return new_songs;

}

void TagTableEditor::ShowSongs(const SongList &table_songs) {

  field_panel_dirty_.clear();
  field_panel_rows_.clear();
  // The checks were selected for the previous files.
  ShowAllFiles();
  model_->SetSongs(table_songs);
  table_->resizeColumnsToContents();
  for (int column = 0; column < TagTableModel::ColumnCount; ++column) {
    if (table_->columnWidth(column) > 320) table_->setColumnWidth(column, 320);
  }
  // The last saving can only be taken back as long as its files are open.
  QSet<QUrl> urls;
  for (const Song &song : table_songs) urls << song.url();
  if (!std::all_of(undo_save_items_.begin(), undo_save_items_.end(), [&urls](const TagSaveUndo::Item &item) { return urls.contains(item.new_url); })) undo_save_items_.clear();
  UpdateUndoLastSave();
  ShowViewRow(0);
  SelectionChanged();
  SetCompact(model_->rowCount() == 1);
  UpdateStatus();

}

bool TagTableEditor::SetCompact(const bool compact) {

  if (compact == compact_) return true;
  // What was typed is for the files which are selected now.
  if (!ApplyInput()) return false;

  QSplitter *splitter = findChild<QSplitter*>(u"splitter"_s);
  if (compact) {
    table_geometry_ = saveGeometry();
    table_size_ = size();
    table_splitter_state_ = splitter->saveState();
    // Only one file is shown.
    if (proxy_->rowCount() > 0) ShowViewRow(qMax(CurrentViewRow(), 0));
  }
  else if (!isMaximized()) {
    compact_size_ = size();
  }

  compact_ = compact;
  table_panel_->setVisible(!compact);
  for (QAction *action : std::as_const(table_actions_)) action->setVisible(!compact);
  button_previous_->setVisible(compact);
  button_next_->setVisible(compact);
  panel_layout_->setDirection(compact ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom);
  // The fields get the width of the compact view, the cover keeps its size.
  panel_layout_->setStretch(0, compact ? 1 : 0);
  panel_layout_->setStretch(2, compact ? 0 : 1);
  action_compact_->setText(compact ? tr("Table") : tr("Compact"));
  action_compact_->setToolTip(compact ? tr("Shows all open files in a table.") : tr("Shows only the fields and the cover of one file."));

  if (compact) {
    if (isMaximized()) showNormal();
    resize(compact_size_.isValid() ? compact_size_ : QSize(760, 620));
  }
  else {
    // The window stays where it is.
    const QPoint position = pos();
    restoreGeometry(table_geometry_);
    if (!isMaximized()) {
      // Qt makes a window which is larger than the screen smaller when restoring it.
      resize(table_size_);
      move(position);
    }
    splitter->restoreState(table_splitter_state_);
    table_->scrollTo(table_->currentIndex());
  }
  UpdateStatus();
  return true;

}

int TagTableEditor::CurrentViewRow() const {

  const QModelIndexList indexes = table_->selectionModel()->selectedRows();
  if (indexes.isEmpty()) return -1;
  // The current row of a selection of several files.
  if (table_->selectionModel()->isRowSelected(table_->currentIndex().row(), QModelIndex())) return table_->currentIndex().row();
  return indexes.first().row();

}

void TagTableEditor::ShowViewRow(const int view_row) {

  if (view_row < 0 || view_row >= proxy_->rowCount()) return;
  // QTableView::selectRow() needs the layout of the table, which it doesn't have while it's hidden.
  int column = 0;
  while (column < TagTableModel::ColumnCount - 1 && table_->isColumnHidden(column)) ++column;
  table_->selectionModel()->setCurrentIndex(proxy_->index(view_row, column), QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);

}

void TagTableEditor::PreviousFile() {

  if (save_pending_ > 0 || !ApplyInput()) return;
  ShowViewRow(CurrentViewRow() - 1);

}

void TagTableEditor::NextFile() {

  if (save_pending_ > 0 || !ApplyInput()) return;
  ShowViewRow(CurrentViewRow() + 1);

}

QStringList TagTableEditor::AudioFilesInFolder(const QString &directory, const bool subdirectories, const qsizetype max_files) {

  QStringList filenames;
  // Links to directories are not followed, a link to a parent directory would be a loop.
  QDirIterator it(directory, QDir::Files | QDir::Readable | QDir::NoDotAndDotDot, subdirectories ? QDirIterator::Subdirectories : QDirIterator::NoIteratorFlags);
  while (it.hasNext() && filenames.count() < max_files) {
    const QString filename = it.next();
    const QString extension = QFileInfo(filename).suffix().toLower();
    if (Song::kAcceptedExtensions.contains(extension)) filenames << filename;
  }

  // Sorted like in a file manager, "2 Title" before "10 Title", the files of a directory before its subdirectories.
  QCollator collator;
  // The collator of the C locale ignores the numeric mode.
  if (collator.locale().language() == QLocale::C) collator.setLocale(QLocale(QLocale::English));
  collator.setNumericMode(true);
  collator.setCaseSensitivity(Qt::CaseInsensitive);
  std::sort(filenames.begin(), filenames.end(), [&collator](const QString &a, const QString &b) {
    const QFileInfo info_a(a);
    const QFileInfo info_b(b);
    if (info_a.path() != info_b.path()) {
      if (info_b.path().startsWith(info_a.path() + u'/')) return true;
      if (info_a.path().startsWith(info_b.path() + u'/')) return false;
      return collator.compare(info_a.path(), info_b.path()) < 0;
    }
    return collator.compare(info_a.fileName(), info_b.fileName()) < 0;
  });
  return filenames;

}

void TagTableEditor::OpenFolder() {

  if (save_pending_ > 0) return;

  Settings s;
  s.beginGroup(QLatin1String(kSettingsGroup));
  const QString last_directory = s.value("folder_directory", QStandardPaths::writableLocation(QStandardPaths::MusicLocation)).toString();
  s.endGroup();

  const QString directory = QFileDialog::getExistingDirectory(this, tr("Open folder"), last_directory);
  if (directory.isEmpty()) return;

  s.beginGroup(QLatin1String(kSettingsGroup));
  s.setValue("folder_directory", directory);
  s.endGroup();

  const QAction *action_subdirectories = findChild<QAction*>(u"action_subdirectories"_s);
  OpenFolder(directory, !action_subdirectories || action_subdirectories->isChecked());

}

bool TagTableEditor::OpenFolder(const QString &directory, const bool subdirectories) {

  if (!MaybeSave(tr("The tag table has unsaved changes. Save them before opening other files?"), [this, directory, subdirectories]() { OpenFolder(directory, subdirectories); })) return false;

  QStringList filenames = AudioFilesInFolder(directory, subdirectories, kMaxFolderFiles + 1);
  if (filenames.isEmpty()) {
    label_status_->setText(tr("No audio files in %1").arg(QDir::toNativeSeparators(directory)));
    return false;
  }
  if (filenames.count() > kMaxFolderFiles) {
    filenames.erase(filenames.begin() + kMaxFolderFiles, filenames.end());
    PlainTextMessageBox::Warning(this, tr("Edit tags"), tr("The folder has more than %1 audio files, only the first %1 are opened.").arg(kMaxFolderFiles));
  }

  QProgressDialog progress(tr("Reading files..."), tr("Cancel"), 0, static_cast<int>(filenames.count()), this);
  progress.setWindowModality(Qt::WindowModal);
  progress.setMinimumDuration(500);

  SongList table_songs;
  for (qsizetype i = 0; i < filenames.count(); ++i) {
    progress.setValue(static_cast<int>(i));
    if (progress.wasCanceled()) return false;
    const QString &filename = filenames.at(i);
    Song song(Song::Source::LocalFile);
    song.set_url(QUrl::fromLocalFile(filename));
    song.set_basefilename(QFileInfo(filename).fileName());
    Song read_song;
    const Song table_song = ReloadTableSong(song, &read_song);
    // Files which can't be read or written, like a broken file or a format without tags, are left out.
    if (!IsSupported(read_song)) continue;
    table_songs << table_song;
  }
  progress.setValue(static_cast<int>(filenames.count()));

  if (table_songs.isEmpty()) {
    label_status_->setText(tr("No audio files with tags in %1").arg(QDir::toNativeSeparators(directory)));
    return false;
  }

  folder_ = directory;
  left_out_ = 0;
  ShowSongs(table_songs);
  Q_EMIT FolderOpened();

  return true;

}

Song TagTableEditor::ReloadSong(const Song &table_song, QMap<QString, QStringList> *properties) const {

  // The song can be from the tag table, with the values of a field joined with the separator.
  Song song(table_song);
  TagMultiValues::Unjoin(&song);
  Song copy(song);
  // The tagger only sets the embedded cover when the file has one, so a removed embedded cover would still be shown.
  copy.set_art_embedded(false);
  const TaggerResult result = tagger_client_->ReadFileBlocking(copy.url().toLocalFile(), copy, properties);
  if (!result.success() || !copy.is_valid()) {
    if (properties) properties->clear();
    qLog(Warning) << "Could not reload" << song.url().toLocalFile() << result.error_string();
    return song;
  }
  copy.MergeUserSetData(song, false, false);
  // Lyrics which are not stored in the tags are only in the song from the collection.
  if (song.lyrics_storage_type() == Song::StorageType::Database) {
    copy.set_lyrics(song.lyrics());
    copy.set_lyrics_storage_type(song.lyrics_storage_type());
  }
  if (song.synced_lyrics_storage_type() == Song::StorageType::Database || (song.synced_lyrics_storage_type() == Song::StorageType::File && !song.synced_lyrics().isEmpty())) {
    copy.set_synced_lyrics(song.synced_lyrics());
    copy.set_synced_lyrics_storage_type(song.synced_lyrics_storage_type());
  }
  return copy;

}

Song TagTableEditor::TableSong(const Song &song, const QMap<QString, QStringList> &properties) {

  Song table_song(song);
  TagMultiValues::ApplyProperties(properties, &table_song);
  TagMultiValues::ApplyBpm(properties, &table_song);
  return table_song;

}

Song TagTableEditor::ReloadTableSong(const Song &table_song, Song *song) const {

  QMap<QString, QStringList> properties;
  const Song reloaded = ReloadSong(table_song, &properties);
  if (song) *song = reloaded;
  return TableSong(reloaded, properties);

}

QList<int> TagTableEditor::SelectedRows() const {

  QList<int> rows;
  const QModelIndexList indexes = table_->selectionModel()->selectedRows();
  for (const QModelIndex &idx : indexes) {
    rows << proxy_->mapToSource(idx).row();
  }
  std::sort(rows.begin(), rows.end());
  return rows;

}

QList<int> TagTableEditor::SelectedOrAllRows() const {

  QList<int> rows = SelectedRows();
  if (rows.isEmpty()) {
    for (int row = 0; row < model_->rowCount(); ++row) {
      if (proxy_->IsRowShown(row)) rows << row;
    }
  }
  return rows;

}

void TagTableEditor::UpdateChecksMenu() {

  const QList<QAction*> actions = menu_checks_->actions();
  for (QAction *action : actions) {
    const TagTableFilterModel::Check check = static_cast<TagTableFilterModel::Check>(action->data().toInt());
    const int count = proxy_->MatchCount(check);
    action->setText(u"%1 (%2)"_s.arg(TagTableFilterModel::CheckTitle(check)).arg(count));
    // A selected check can always be deselected, also when all files it found were corrected.
    action->setEnabled(count > 0 || action->isChecked());
  }

}

void TagTableEditor::ShowAllFiles() {

  const QList<QAction*> actions = menu_checks_->actions();
  for (QAction *action : actions) action->setChecked(false);
  ApplyChecks();

}

void TagTableEditor::ApplyChecks() {

  // The selected files can be hidden by the checks.
  if (!ApplyInput()) {
    const QList<TagTableFilterModel::Check> previous_checks = proxy_->checks();
    const QList<QAction*> check_actions = menu_checks_->actions();
    for (QAction *action : check_actions) action->setChecked(previous_checks.contains(static_cast<TagTableFilterModel::Check>(action->data().toInt())));
    return;
  }

  QList<TagTableFilterModel::Check> checks;
  const QList<QAction*> actions = menu_checks_->actions();
  for (const QAction *action : actions) {
    if (action->isChecked()) checks << static_cast<TagTableFilterModel::Check>(action->data().toInt());
  }

  if (!checks.isEmpty() || proxy_->is_filtered()) {
    const QList<int> rows = SelectedRows();
    // The selection is restored at once, otherwise the field panel and the cover would be updated for every removed range of rows.
    updating_checks_ = true;
    table_->clearSelection();
    proxy_->SetChecks(checks);
    SelectRows(rows);
    updating_checks_ = false;
    SelectionChanged();
  }

  UpdateStatus();

}

void TagTableEditor::SelectRows(const QList<int> &rows) {

  QList<int> proxy_rows;
  for (const int row : rows) {
    const QModelIndex idx = proxy_->mapFromSource(model_->index(row, 0));
    if (idx.isValid()) proxy_rows << idx.row();
  }
  std::sort(proxy_rows.begin(), proxy_rows.end());
  // Adjacent rows are selected as one range, so it's also fast when many files are selected.
  QItemSelection selection;
  for (int first = 0; first < proxy_rows.count();) {
    int last = first;
    while (last + 1 < proxy_rows.count() && proxy_rows.at(last + 1) == proxy_rows.at(last) + 1) ++last;
    selection.select(proxy_->index(proxy_rows.at(first), 0), proxy_->index(proxy_rows.at(last), 0));
    first = last + 1;
  }
  table_->selectionModel()->select(selection, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);

}

void TagTableEditor::TableSelectionChanged() {

  if (updating_checks_) return;

  if (!field_panel_dirty_.isEmpty()) {
    if (!FieldPanelError().isEmpty()) {
      // The files are selected again after the table is done with the selection.
      if (!restoring_selection_) {
        restoring_selection_ = true;
        QTimer::singleShot(0, this, &TagTableEditor::RestoreFieldPanelSelection);
      }
      return;
    }
    ApplyFieldPanel();
  }
  SelectionChanged();

}

void TagTableEditor::RestoreFieldPanelSelection() {

  restoring_selection_ = false;
  const QString error = FieldPanelError();
  if (error.isEmpty()) {
    TableSelectionChanged();
    return;
  }

  updating_checks_ = true;
  SelectRows(field_panel_rows_);
  updating_checks_ = false;
  UpdateStatus();
  for (const QString &field : std::as_const(field_panel_dirty_)) {
    if (FieldError(field).isEmpty()) continue;
    field_combos_.value(field)->setFocus();
    field_combos_.value(field)->lineEdit()->selectAll();
    MarkFieldError(field, FieldError(field));
    break;
  }
  PlainTextMessageBox::Warning(this, tr("Edit tags"), error);

}

void TagTableEditor::SelectionChanged() {

  if (updating_checks_) return;

  field_panel_dirty_.clear();
  SongsChanged();

}

void TagTableEditor::SongsChanged() {

  if (updating_checks_) return;

  const QList<int> rows = SelectedRows();
  UpdateFieldPanel(rows);
  UpdateCoverPreview(rows);
  // The status shows the number of selected files.
  UpdateStatus();

}

void TagTableEditor::UpdateFieldPanel(const QList<int> &rows) {

  field_panel_rows_ = rows;
  updating_field_panel_ = true;
  for (auto it = field_combos_.constBegin(); it != field_combos_.constEnd(); ++it) {
    const QString &field = it.key();
    if (field_panel_dirty_.contains(field)) continue;
    QComboBox *combo = it.value();
    MarkFieldError(field, QString());
    combo->clear();
    // Only the files whose format has the field can get a value.
    QList<int> field_rows;
    for (const int row : rows) {
      if (TagTableModel::IsFieldSupported(model_->entry(row).current, field)) field_rows << row;
    }
    combo->setEnabled(!field_rows.isEmpty());
    if (field_rows.isEmpty()) continue;

    QSet<QString> unique_values;
    for (const int row : std::as_const(field_rows)) unique_values << model_->Value(row, field);
    const QStringList values = unique_values.values();
    const bool same = values.count() == 1;
    combo->addItem(KeepText());
    combo->addItem(BlankText());
    QStringList sorted_values = values;
    sorted_values.removeAll(QString());
    sorted_values.sort(Qt::CaseInsensitive);
    if (field == "compilation"_L1) sorted_values = QStringList() << TagTableModel::DisplayText(field, u"1"_s) << TagTableModel::DisplayText(field, QString());
    if (field == "rating"_L1) {
      for (int stars = 1; stars <= 5; ++stars) {
        const QString text = QString::number(stars);
        if (!sorted_values.contains(text)) sorted_values << text;
      }
      sorted_values.sort();
    }
    for (int i = 0; i < sorted_values.count() && i < kMaxComboValues; ++i) {
      combo->addItem(sorted_values.at(i));
    }
    combo->setEditText(same ? field == "compilation"_L1 ? TagTableModel::DisplayText(field, values.first()) : values.first() : KeepText());
    QFont font = combo->font();
    font.setItalic(!same);
    combo->lineEdit()->setFont(font);
  }
  updating_field_panel_ = false;

}

std::optional<QString> TagTableEditor::FieldPanelValue(const QString &field) const {

  const QString value = field_combos_.value(field)->currentText();
  if (value == KeepText()) return std::nullopt;
  if (value == BlankText() || value.isEmpty()) {
    // A file always has a name.
    if (field == "filename"_L1) return std::nullopt;
    return QString();
  }
  // A text which can't be used is found by FieldPanelError().
  return TagTableModel::ValueFromText(field, value).value_or(value);

}

bool TagTableEditor::FieldPanelHasChanges() const {

  const QList<int> &rows = field_panel_rows_;
  for (const QString &field : field_panel_dirty_) {
    const std::optional<QString> value = FieldPanelValue(field);
    if (!value.has_value()) continue;
    for (const int row : rows) {
      if (model_->Value(row, field) != value.value()) return true;
    }
  }
  return false;

}

QString TagTableEditor::FieldPanelError() const {

  for (const QString &field : field_panel_dirty_) {
    const QString error = FieldError(field);
    if (!error.isEmpty()) return error;
  }
  return QString();

}

QString TagTableEditor::FieldError(const QString &field) const {

  if (field_panel_rows_.isEmpty()) return QString();

  const std::optional<QString> value = FieldPanelValue(field);
  if (!value.has_value() || value->isEmpty()) return QString();
  // The same name for several files in one directory would overwrite them when renaming.
  if (field == "filename"_L1 && field_panel_rows_.count() > 1) return SameFilenameText();
  return ValueError(field, value.value());

}

void TagTableEditor::MarkFieldError(const QString &field, const QString &error) {

  QLineEdit *lineedit = field_combos_.value(field)->lineEdit();
  // The value can be from the tags of a file, the tooltip would show it as rich text.
  const QString tooltip = Utilities::PlainTextForRichWidget(error);
  if (lineedit->toolTip() == tooltip) return;
  lineedit->setToolTip(tooltip);
  // The red text can't be heard.
  field_combos_.value(field)->setAccessibleDescription(error);
  QPalette palette;
  if (!error.isEmpty()) palette.setColor(QPalette::Text, Qt::red);
  lineedit->setPalette(palette);

}

void TagTableEditor::FinishField(const QString &field, const bool show_warning) {

  // The rows are set again after saving.
  if (save_pending_ > 0 || !field_panel_dirty_.contains(field)) return;

  const QString error = FieldError(field);
  if (error.isEmpty()) {
    ApplyFields(QStringList() << field);
    return;
  }
  MarkFieldError(field, error);
  label_status_->setText(error);
  if (show_warning) PlainTextMessageBox::Warning(this, tr("Edit tags"), error);

}

void TagTableEditor::FinishFieldsWithoutFocus() {

  const QStringList fields = field_panel_dirty_;
  for (const QString &field : fields) {
    if (!field_combos_.value(field)->hasFocus()) FinishField(field, false);
  }

}

QString TagTableEditor::ValueError(const QString &field, const QString &value) const {

  // An empty value clears the field, but a file always has a name.
  if (value.isEmpty() && field != "filename"_L1) return QString();

  const bool valid = field == "filename"_L1 ? !TagFormatParser::SanitizeFilename(value, TagFormatParser::LoadFilenameCharacters()).isEmpty() : TagTableModel::ValueFromText(field, value).has_value();
  return valid ? QString() : tr("\"%1\" can't be used for the field %2.").arg(value, TagTableModel::FieldTitle(field));

}

bool TagTableEditor::CommitCellEditor() {

  QLineEdit *editor = nullptr;
  const QList<QLineEdit*> editors = table_->viewport()->findChildren<QLineEdit*>(QString(), Qt::FindDirectChildrenOnly);
  for (QLineEdit *e : editors) {
    // A closed editor is hidden until it's deleted.
    if (!e->isHidden()) editor = e;
  }
  const QModelIndex idx = proxy_->mapToSource(table_->currentIndex());
  if (!editor || !idx.isValid()) return true;

  const QString field = TagTableModel::FieldForColumn(idx.column());
  const QString value = editor->text();
  const QString error = value == model_->Value(idx.row(), field) ? QString() : ValueError(field, value);
  QAbstractItemDelegate *delegate = table_->itemDelegate();
  if (!error.isEmpty()) {
    // Closed before the warning is shown, the editor would write its text when it loses the focus.
    Q_EMIT delegate->closeEditor(editor, QAbstractItemDelegate::RevertModelCache);
    PlainTextMessageBox::Warning(this, tr("Edit tags"), error);
    return false;
  }
  Q_EMIT delegate->commitData(editor);
  Q_EMIT delegate->closeEditor(editor, QAbstractItemDelegate::NoHint);
  return true;

}

void TagTableEditor::ApplyFieldPanel() {
  ApplyFields(QStringList(field_panel_dirty_));
}

void TagTableEditor::ApplyFields(const QStringList &fields) {

  if (fields.isEmpty()) return;

  const QList<int> rows = field_panel_rows_;
  QList<TagTableModel::Change> changes;
  for (const QString &field : fields) {
    field_panel_dirty_.removeAll(field);
    const std::optional<QString> value = FieldPanelValue(field);
    if (!value.has_value() || (field == "filename"_L1 && rows.count() > 1)) continue;
    for (const int row : rows) {
      if (model_->Value(row, field) != value.value()) changes << TagTableModel::Change{row, field, value.value()};
    }
  }

  // The fields are updated when the undo history changes, otherwise they show the values of the files again.
  const int undo_index = model_->undo_stack()->index();
  model_->ApplyChanges(changes, tr("Edit %n file(s)", "", static_cast<int>(rows.count())));
  if (model_->undo_stack()->index() == undo_index) SongsChanged();

}

void TagTableEditor::UpdateCoverPreview(const QList<int> &rows) {

  if (rows.isEmpty()) {
    label_cover_->clear();
    label_cover_info_->clear();
    return;
  }

  int embedded = 0;
  for (const int row : rows) {
    if (model_->entry(row).current.art_embedded()) ++embedded;
  }

  const Song &song = model_->entry(rows.first()).current;
  QImage image;
  if (song.art_embedded()) {
    tagger_client_->LoadCoverImageBlocking(song.url().toLocalFile(), image);
  }
  if (image.isNull()) {
    label_cover_->setText(tr("No embedded cover"));
    label_cover_->setPixmap(QPixmap());
  }
  else {
    label_cover_->setPixmap(QPixmap::fromImage(image.scaled(kCoverSize, kCoverSize, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
  }

  QString info;
  if (!image.isNull()) info = u"%1 x %2"_s.arg(image.width()).arg(image.height());
  if (rows.count() > 1) {
    if (!info.isEmpty()) info += u"\n"_s;
    info += tr("%1 of %2 selected files have an embedded cover").arg(embedded).arg(rows.count());
  }
  label_cover_info_->setText(info);

}

void TagTableEditor::UpdateStatus() {

  const int modified = model_->ModifiedCount();
  int hidden_modified = 0;
  if (proxy_->is_filtered()) {
    if (modified > 0) {
      for (int row = 0; row < model_->rowCount(); ++row) {
        if (!proxy_->IsRowShown(row) && model_->IsModified(row)) ++hidden_modified;
      }
    }
    QStringList titles;
    const QList<TagTableFilterModel::Check> checks = proxy_->checks();
    for (const TagTableFilterModel::Check check : checks) titles << TagTableFilterModel::CheckTitle(check);
    label_checks_->setText(tr("%1 of %2 files shown: %3").arg(proxy_->rowCount()).arg(model_->rowCount()).arg(titles.join(u", "_s)));
  }
  else {
    label_checks_->clear();
  }
  button_check_again_->setVisible(proxy_->is_filtered());
  button_show_all_->setVisible(proxy_->is_filtered());

  const int view_row = compact_ ? CurrentViewRow() : -1;
  button_previous_->setEnabled(view_row > 0 && save_pending_ == 0);
  button_next_->setEnabled(view_row != -1 && view_row + 1 < proxy_->rowCount() && save_pending_ == 0);
  QString status = view_row != -1 && proxy_->rowCount() > 1 ? tr("File %1 of %2").arg(view_row + 1).arg(proxy_->rowCount()) : tr("%n file(s)", "", model_->rowCount());
  const int selected = compact_ ? 0 : static_cast<int>(table_->selectionModel()->selectedRows().count());
  if (selected > 0) status += u", "_s + tr("%n selected", "", selected);
  if (modified > 0) status += u", "_s + tr("%n modified, not saved yet", "", modified);
  // Saving writes all modified files, also the ones which are not shown.
  if (hidden_modified > 0) status += u", "_s + tr("%n of them not shown", "", hidden_modified);
  const int changed_in_file = model_->ChangedInFileCount();
  if (changed_in_file > 0) status += u", "_s + tr("%n of them changed in the file too", "", changed_in_file);
  if (left_out_ > 0) status += u", "_s + tr("%n left out, only local files can be edited here, no streams and no tracks of a cue sheet", "", left_out_);
  label_status_->setText(status);
  action_save_->setEnabled((modified > 0 || !field_panel_dirty_.isEmpty()) && save_pending_ == 0);
  // The title shows the folder the files were opened from.
  QString title = folder_.isEmpty() ? tr("Edit tags") : tr("Edit tags - %1").arg(QDir::toNativeSeparators(folder_));
  // The compact view shows the file.
  if (view_row != -1) title = tr("Edit tags - %1").arg(QFileInfo(model_->entry(proxy_->mapToSource(proxy_->index(view_row, 0)).row()).original.url().toLocalFile()).fileName());
  setWindowTitle(modified > 0 ? title + u" *"_s : title);

}

void TagTableEditor::RunConverter(const TagConverterDialog::Mode mode) {

  if (!ApplyInput()) return;
  const QList<int> rows = SelectedOrAllRows();
  if (rows.isEmpty()) return;

  TagConverterDialog dialog(mode, model_, rows, this);
  if (dialog.exec() != QDialog::Accepted) return;

  const QList<TagTableModel::Change> changes = dialog.Changes();
  model_->ApplyChanges(changes, dialog.windowTitle());
  SelectionChanged();

}

void TagTableEditor::FilenameToTag() { RunConverter(TagConverterDialog::Mode::FilenameToTag); }

void TagTableEditor::TagToFilename() { RunConverter(TagConverterDialog::Mode::TagToFilename); }

void TagTableEditor::TagToTag() { RunConverter(TagConverterDialog::Mode::TagToTag); }

bool TagTableEditor::ApplyInput() {

  // The rows are set again when their files are saved, changes made in the meantime would be lost.
  if (save_pending_ > 0) return false;

  if (!CommitCellEditor()) return false;
  const QString error = FieldPanelError();
  if (!error.isEmpty()) {
    PlainTextMessageBox::Warning(this, tr("Edit tags"), error);
    return false;
  }
  ApplyFieldPanel();
  return true;

}

bool TagTableEditor::MaybeSave(const QString &question, const std::function<void()> &continue_action) {

  if (save_pending_ > 0) {
    // Only the last action is continued.
    after_save_ = continue_action;
    return false;
  }

  if (!CommitCellEditor()) return false;
  if (!HasUnsavedChanges()) return true;

  const QMessageBox::StandardButton button = QMessageBox::question(this, tr("Edit tags"), question, QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
  if (button == QMessageBox::Cancel) return false;
  if (button == QMessageBox::Discard) {
    // Revert the changes, also values typed in the field panel, the files are not changed.
    model_->DiscardChanges();
    SelectionChanged();
    return true;
  }

  // Values which can't be used stay in the field panel, so they can be corrected.
  if (!ApplyInput()) return false;
  if (!model_->HasChanges()) return true;

  // Saving is asynchronous, SaveFinished() continues the action when everything was saved.
  after_save_ = continue_action;
  Save();
  // The saving was not started because a file can't be renamed.
  if (save_pending_ == 0 && model_->HasChanges()) after_save_ = nullptr;
  return false;

}

void TagTableEditor::ExtendedTags() {

  const QList<int> rows = SelectedOrAllRows();
  if (rows.isEmpty()) return;
  if (!MaybeSave(tr("The tag table has unsaved changes. They need to be saved before editing the extended tags. Save them now?"), [this]() { ExtendedTags(); })) return;

  QStringList filenames;
  for (const int row : rows) {
    filenames << model_->entry(row).current.url().toLocalFile();
  }

  ExtendedTagsDialog dialog(tagger_client_, filenames, this);
  if (dialog.exec() != QDialog::Accepted || dialog.written_files().isEmpty()) return;

  const SongList songs = RefreshRows(rows);

  // The extended tags can include fields of the collection, like the title, so the collection is updated.
  SongList collection_songs;
  QList<QUrl> urls;
  for (const Song &song : songs) {
    urls << song.url();
    if (song.is_local_collection_song()) collection_songs << song;
  }
  if (!collection_songs.isEmpty()) collection_backend_->AddOrUpdateSongsAsync(collection_songs);
  Q_EMIT SongsSaved(urls, songs, QSet<QUrl>());

}

void TagTableEditor::TagSources() {

  const QList<int> rows = SelectedOrAllRows();
  if (rows.isEmpty() || !network_ || save_pending_ > 0) return;
  // The search uses the values of the table, and its result is added to the changes.
  if (!ApplyInput()) return;

  TagSourceDialog dialog(&*network_, credentials_manager_ ? &*credentials_manager_ : nullptr, model_, rows, this);
  if (dialog.exec() != QDialog::Accepted) return;

  const QList<TagTableModel::Change> changes = dialog.Changes();

  // The cover is written to the files right away, the tags go to the table and are written when saving.
  if (dialog.apply_cover()) {
    const QStringList errors = WriteCover(rows, dialog.cover_data(), dialog.cover_mimetype(), dialog.embed_cover(), dialog.save_cover_file());
    if (!errors.isEmpty()) PlainTextMessageBox::Warning(this, tr("Tag sources"), errors.join(u"\n"_s));
  }

  model_->ApplyChanges(changes, tr("Tag sources"));
  SelectionChanged();
  if (!changes.isEmpty()) {
    label_status_->setText(tr("The tags were applied to the tag table, press Save to write them to the files."));
  }

}

void TagTableEditor::IdentifySongs() {

#ifdef HAVE_TAGFETCHER

  const QList<int> rows = SelectedOrAllRows();
  if (rows.isEmpty() || !network_ || save_pending_ > 0) return;
  // The results are shown next to the values of the table.
  if (!ApplyInput()) return;

  SongList songs;
  for (const int row : rows) songs << model_->entry(row).current;

  QList<std::pair<Song, Song>> identified_songs;
  TagFetcher tag_fetcher(network_, credentials_manager_);
  TrackSelectionDialog dialog(tagger_client_, this);
  QObject::connect(&tag_fetcher, &TagFetcher::ResultAvailable, &dialog, &TrackSelectionDialog::FetchTagFinished, Qt::QueuedConnection);
  QObject::connect(&tag_fetcher, &TagFetcher::Progress, &dialog, &TrackSelectionDialog::FetchTagProgress);
  QObject::connect(&dialog, &TrackSelectionDialog::finished, &tag_fetcher, &TagFetcher::Cancel);
  QObject::connect(&dialog, &TrackSelectionDialog::SongChosen, this, [&identified_songs](const Song &original_song, const Song &new_metadata) { identified_songs << std::make_pair(original_song, new_metadata); });
  dialog.Init(songs);
  tag_fetcher.StartFetch(songs);
  if (dialog.exec() != QDialog::Accepted) return;

  ApplyIdentifiedSongs(identified_songs);

#endif  // HAVE_TAGFETCHER

}

void TagTableEditor::ApplyIdentifiedSongs(const QList<std::pair<Song, Song>> &identified_songs) {

  static const QStringList fields = QStringList() << u"title"_s << u"artist"_s << u"artistsort"_s << u"album"_s << u"albumartist"_s << u"albumartistsort"_s << u"track"_s << u"year"_s;

  // The rows are found by the files, the table can have other rows since.
  QHash<QUrl, int> rows;
  for (int row = 0; row < model_->rowCount(); ++row) rows.insert(model_->entry(row).original.url(), row);

  QList<TagTableModel::Change> changes;
  for (const std::pair<Song, Song> &identified_song : identified_songs) {
    const int row = rows.value(identified_song.first.url(), -1);
    if (row == -1) continue;
    for (const QString &field : fields) {
      // What was not found keeps its value, also the album artist, which the result only has when it's different from the artist.
      const QString value = TagTableModel::FieldValue(identified_song.second, field);
      if (!value.isEmpty() && value != model_->Value(row, field)) changes << TagTableModel::Change{row, field, value};
    }
  }
  if (changes.isEmpty()) return;

  model_->ApplyChanges(changes, tr("Identify songs"));
  SelectionChanged();
  label_status_->setText(tr("The tags were applied to the tag table, press Save to write them to the files."));

}

QStringList TagTableEditor::WriteCover(const QList<int> &rows, const QByteArray &image_data, const QString &mimetype, const bool embed, const bool save_cover_file, bool *written) {

  // An animated cover can lose its animation when it's embedded, these files get the cover file in the album folder instead when the user chose that.
  bool animated_cover_file = false;
  if (embed && std::any_of(rows.begin(), rows.end(), [this](const int row) { return AnimatedCoverDialog::SongLosesAnimation(model_->entry(row).current); }) && ImageUtils::AnimationLostInMP4(image_data)) {
    switch (AnimatedCoverDialog::Ask(this)) {
      case AnimatedCoverDialog::Answer::StillImage:
        break;
      case AnimatedCoverDialog::Answer::File:
        animated_cover_file = true;
        break;
      case AnimatedCoverDialog::Answer::Cancel:
        return QStringList();
    }
  }
  const auto save_as_file = [this, animated_cover_file](const int row) { return animated_cover_file && AnimatedCoverDialog::SongLosesAnimation(model_->entry(row).current); };

  QStringList errors;
  // The cover is converted once to the image format from the settings, data already in that format is kept.
  QString cover_format;
  int cover_quality = -1;
  CoverUtils::LoadSaveFormat(&cover_format, &cover_quality);
  // An animated cover is kept in its own format, converting it would keep only the first frame.
  const QString animated_format = ImageUtils::AnimatedCoverImageFormat(image_data);
  if (!animated_format.isEmpty()) cover_format = animated_format;
  QByteArray cover_data = image_data;
  if (animated_format.isEmpty() && (ImageUtils::CoverImageFormatFromMimeType(mimetype) != cover_format || !QImage().loadFromData(cover_data, cover_format.toLatin1().constData()))) {
    QImage image;
    cover_data = image.loadFromData(image_data) ? ImageUtils::SaveImageToData(image, cover_format, cover_quality) : QByteArray();
  }
  const QString cover_mimetype = ImageUtils::CoverImageFormatMimeType(cover_format);
  if (cover_data.isEmpty()) {
    errors << tr("Could not convert the cover to %1").arg(ImageUtils::CoverImageFormatName(cover_format));
  }
  else if (embed) {
    QProgressDialog progress(tr("Writing tags..."), QString(), 0, static_cast<int>(rows.count()), this);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(500);
    for (int i = 0; i < rows.count(); ++i) {
      progress.setValue(i);
      if (save_as_file(rows.at(i))) continue;
      const QString filename = model_->entry(rows.at(i)).current.url().toLocalFile();
      const TaggerResult result = tagger_client_->SaveCoverBlocking(filename, SaveTagCoverData(cover_data, cover_mimetype));
      if (!result.success()) errors << tr("Could not embed the cover in %1: %2").arg(filename, result.error_string());
    }
    progress.setValue(static_cast<int>(rows.count()));
  }
  // The directories with the new cover file.
  QSet<QString> cover_directories;
  if (!cover_data.isEmpty() && (save_cover_file || animated_cover_file)) {
    QSet<QString> directories;
    for (const int row : rows) {
      if (!save_cover_file && !save_as_file(row)) continue;
      directories << QFileInfo(model_->entry(row).current.url().toLocalFile()).path();
    }
    QStringList filenames;
    QStringList existing_filenames;
    for (const QString &directory : std::as_const(directories)) {
      const QString filename = QDir(directory).filePath(u"cover."_s + cover_format);
      const QFileInfo fileinfo(filename);
      if (fileinfo.exists() || fileinfo.isSymLink()) {
        // A cover file with the same data is left alone, only other files are replaced, and only after asking.
        // Only a regular file of the same size is read, so a named pipe or a large file is never read.
        bool same_data = false;
        if (fileinfo.isFile() && fileinfo.size() == cover_data.size()) {
          QFile file(filename);
          same_data = file.open(QIODevice::ReadOnly) && file.read(cover_data.size() + 1) == cover_data;
        }
        if (same_data) {
          cover_directories << directory;
        }
        else {
          existing_filenames << filename;
        }
        continue;
      }
      filenames << filename;
    }
    if (!existing_filenames.isEmpty()) {
      std::sort(existing_filenames.begin(), existing_filenames.end());
      QStringList names;
      for (const QString &filename : std::as_const(existing_filenames)) {
        // The file a link points to is the one which is replaced.
        const QFileInfo fileinfo(filename);
        names << (fileinfo.isSymLink() ? tr("%1 (a link to %2)").arg(filename, fileinfo.symLinkTarget()) : filename);
      }
      const QString question = tr("These cover files exist already. Replace them with the new cover?") + u"\n\n"_s + names.join(u"\n"_s);
      if (PlainTextMessageBox::Question(this, tr("Cover"), question, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes) {
        filenames << existing_filenames;
      }
    }
    for (const QString &filename : std::as_const(filenames)) {
      // QSaveFile discards the file if it is not committed, so an existing cover is not left truncated.
      QSaveFile file(filename);
      if (!file.open(QIODevice::WriteOnly) || file.write(cover_data) != cover_data.size() || !file.commit()) {
        errors << tr("Could not save the cover to %1").arg(filename);
        continue;
      }
      cover_directories << QFileInfo(filename).path();
    }
  }
  if (written) *written = (embed && !cover_data.isEmpty()) || !cover_directories.isEmpty();
  // Found before reloading, which reads the songs again.
  QHash<int, QUrl> cover_files;
  for (const int row : rows) {
    if (!save_as_file(row)) continue;
    const QString directory = QFileInfo(model_->entry(row).current.url().toLocalFile()).path();
    cover_files.insert(row, cover_directories.contains(directory) ? QUrl::fromLocalFile(QDir(directory).filePath(u"cover."_s + cover_format)) : QUrl());
  }
  const SongList songs = RefreshRows(rows);
  const bool cover_embedded = !cover_data.isEmpty() && embed;
  const AlbumCoverLoaderOptions::Types cover_types = AlbumCoverLoaderOptions::LoadTypes();
  SongList collection_songs;
  QStringList hidden_by_files;
  for (qsizetype i = 0; i < rows.count(); ++i) {
    const int row = rows.at(i);
    // The song as it is in the file, changes which are not saved are not written to the collection.
    Song song = songs.at(i);
    if (!song.is_local_collection_song()) continue;
    if (cover_files.contains(row)) {
      // The cover file is used instead of an embedded cover already in the file, the cover is not changed when the cover file wasn't saved.
      const QUrl cover_url = cover_files.value(row);
      if (cover_url.isEmpty()) continue;
      song.set_art_embedded(false);
      song.set_art_manual(cover_url);
      song.set_art_unset(false);
    }
    else if (cover_embedded) {
      // The new embedded cover replaces the manual cover, like in the tag editor, otherwise the previous manual cover would be shown before it.
      song.clear_art_manual();
      song.set_art_unset(false);
      // A cover file in the album folder can't be replaced, so it's shown in its place when it comes first in the cover settings.
      if (AlbumCoverLoaderOptions::CoverShownInstead(cover_types, song, AlbumCoverLoaderOptions::Type::Embedded) == AlbumCoverLoaderOptions::Type::Automatic) {
        const QString filename = song.art_automatic().toLocalFile();
        if (!hidden_by_files.contains(filename)) hidden_by_files << filename;
      }
    }
    collection_songs << song;
  }
  if (!collection_songs.isEmpty() && collection_backend_) collection_backend_->AddOrUpdateSongsAsync(collection_songs);
  if (!hidden_by_files.isEmpty()) {
    errors << tr("The cover was embedded, but these cover files in the album folder are shown before embedded covers, the order of the covers is set in the cover settings:") + u"\n"_s + hidden_by_files.join(u"\n"_s);
  }
  return errors;

}

bool TagTableEditor::eventFilter(QObject *o, QEvent *e) {

  if (o == label_cover_) {
    switch (e->type()) {
      case QEvent::MouseButtonDblClick:
        if (static_cast<QMouseEvent*>(e)->button() == Qt::LeftButton) {
          EditCoverAndDetails();
          return true;
        }
        break;
      case QEvent::DragEnter:{
        QDragEnterEvent *drag_enter_event = static_cast<QDragEnterEvent*>(e);
        // The image is only read and decoded when it's dropped.
        if (!SelectedRows().isEmpty() && MimeDataHasCover(drag_enter_event->mimeData())) {
          drag_enter_event->acceptProposedAction();
          return true;
        }
        break;
      }
      case QEvent::Drop:{
        QDropEvent *drop_event = static_cast<QDropEvent*>(e);
        QString mimetype;
        const QByteArray image_data = CoverDataFromMimeData(drop_event->mimeData(), &mimetype);
        if (!image_data.isEmpty()) {
          drop_event->acceptProposedAction();
          EmbedCover(image_data, mimetype);
          return true;
        }
        break;
      }
      default:
        break;
    }
  }

  const QString field = o->property(kFieldProperty).toString();
  if (!field.isEmpty()) {
    QLineEdit *lineedit = field_combos_.value(field)->lineEdit();
    switch (e->type()) {
      case QEvent::FocusOut:{
        // Not when only another window or the menu of the field is opened.
        const Qt::FocusReason reason = static_cast<QFocusEvent*>(e)->reason();
        if (reason != Qt::ActiveWindowFocusReason && reason != Qt::PopupFocusReason && reason != Qt::MenuBarFocusReason) FinishField(field, false);
        break;
      }
      case QEvent::ShortcutOverride:{
        // The line edit takes the shortcuts also when it has nothing to undo, then they are for the changes of the table.
        QKeyEvent *key_event = static_cast<QKeyEvent*>(e);
        if ((key_event->matches(QKeySequence::Undo) && !lineedit->isUndoAvailable()) || (key_event->matches(QKeySequence::Redo) && !lineedit->isRedoAvailable())) {
          key_event->ignore();
          return true;
        }
        break;
      }
      case QEvent::KeyPress:
        if (static_cast<QKeyEvent*>(e)->key() == Qt::Key_Return || static_cast<QKeyEvent*>(e)->key() == Qt::Key_Enter) {
          FinishField(field, true);
          lineedit->selectAll();
          return true;
        }
        // Shows the values of the files again, instead of closing the window.
        if (static_cast<QKeyEvent*>(e)->key() == Qt::Key_Escape && field_panel_dirty_.contains(field)) {
          field_panel_dirty_.removeAll(field);
          SongsChanged();
          lineedit->selectAll();
          return true;
        }
        break;
      default:
        break;
    }
  }

  return QDialog::eventFilter(o, e);

}

void TagTableEditor::ShowCoverMenu(const QPoint &pos) {

  const QList<int> rows = SelectedRows();
  bool has_cover = false;
  for (const int row : rows) {
    if (model_->entry(row).current.art_embedded()) {
      has_cover = true;
      break;
    }
  }
  const bool can_paste = MimeDataHasCover(QGuiApplication::clipboard()->mimeData());
  const bool first_has_cover = !rows.isEmpty() && model_->entry(rows.first()).current.art_embedded();

  QMenu menu(this);
  menu.addAction(IconLoader::Load(u"document-open"_s), tr("Load cover from file..."), this, &TagTableEditor::LoadCoverFromFile)->setEnabled(!rows.isEmpty());
  menu.addAction(IconLoader::Load(u"edit-paste"_s), tr("Paste cover"), this, &TagTableEditor::PasteCover)->setEnabled(!rows.isEmpty() && can_paste);
  menu.addAction(IconLoader::Load(u"edit-copy"_s), tr("Copy cover"), this, &TagTableEditor::CopyCover)->setEnabled(first_has_cover);
  menu.addAction(IconLoader::Load(u"document-save"_s), tr("Save cover to file..."), this, &TagTableEditor::SaveCoverToFile)->setEnabled(first_has_cover);
  menu.addAction(IconLoader::Load(u"list-remove"_s), tr("Remove embedded cover"), this, &TagTableEditor::RemoveCover)->setEnabled(has_cover);
  menu.addSeparator();
  menu.addAction(IconLoader::Load(u"search"_s), tr("Search cover online..."), this, &TagTableEditor::TagSources)->setEnabled(!rows.isEmpty() && network_);
  menu.addAction(IconLoader::Load(u"edit-rename"_s), tr("Cover and details..."), this, &TagTableEditor::EditCoverAndDetails)->setEnabled(!rows.isEmpty());
  menu.exec(label_cover_->mapToGlobal(pos));

}

namespace {

// Returns whether the file can be a cover file: only regular files are read, a named pipe blocks when it's opened, and a device like /dev/zero never ends.
// QFileInfo follows symbolic links, so a link to an image file can be used.
bool IsCoverFileCandidate(const QString &filename) {

  const QFileInfo fileinfo(filename);
  return fileinfo.isFile() && fileinfo.size() > 0 && fileinfo.size() <= TagTableEditor::kMaxCoverFileSize;

}

}  // namespace

bool TagTableEditor::MimeDataHasCover(const QMimeData *mime_data) {

  if (!mime_data) return false;

  if (mime_data->hasUrls()) {
    const QList<QUrl> urls = mime_data->urls();
    for (const QUrl &url : urls) {
      if (!url.isLocalFile()) continue;
      const QString filename = url.toLocalFile();
      if (IsCoverFileCandidate(filename) && QImageReader(filename).canRead()) return true;
    }
  }

  return mime_data->hasImage();

}

QByteArray TagTableEditor::CoverDataFromMimeData(const QMimeData *mime_data, QString *mimetype) {

  if (!mime_data) return QByteArray();

  // A local image file, like one dropped from the file manager, is used as it is.
  if (mime_data->hasUrls()) {
    const QList<QUrl> urls = mime_data->urls();
    for (const QUrl &url : urls) {
      if (!url.isLocalFile()) continue;
      const QString filename = url.toLocalFile();
      if (!IsCoverFileCandidate(filename)) continue;
      QFile file(filename);
      if (!file.open(QIODevice::ReadOnly)) continue;
      // Read at most one byte more than the limit, so the limit holds even if the file grows after its size was checked.
      const QByteArray image_data = file.read(kMaxCoverFileSize + 1);
      file.close();
      if (image_data.size() > kMaxCoverFileSize || QImage::fromData(image_data).isNull()) continue;
      if (mimetype) *mimetype = Utilities::MimeTypeFromData(image_data);
      return image_data;
    }
  }

  // An image without its data, like one dropped from a browser or copied, is encoded without loss, it's converted to the format from the settings when it's written.
  if (mime_data->hasImage()) {
    const QImage image = qvariant_cast<QImage>(mime_data->imageData());
    if (!image.isNull()) {
      QByteArray image_data;
      QBuffer buffer(&image_data);
      if (buffer.open(QIODevice::WriteOnly) && image.save(&buffer, "PNG")) {
        if (mimetype) *mimetype = u"image/png"_s;
        return image_data;
      }
    }
  }

  return QByteArray();

}

void TagTableEditor::EmbedCover(const QByteArray &image_data, const QString &mimetype) {

  const QList<int> rows = SelectedRows();
  if (rows.isEmpty() || image_data.isEmpty()) return;
  if (save_pending_ > 0 || !CommitCellEditor()) return;

  bool written = false;
  const QStringList errors = WriteCover(rows, image_data, mimetype, true, false, &written);
  if (written && errors.isEmpty()) label_status_->setText(HasUnsavedChanges() ? tr("The cover was written to the files, the other changes are not saved yet.") : tr("The cover was written to the files."));
  if (!errors.isEmpty()) PlainTextMessageBox::Warning(this, tr("Cover"), errors.join(u"\n"_s));

}

void TagTableEditor::LoadCoverFromFile() {

  const QList<int> rows = SelectedRows();
  if (rows.isEmpty()) return;

  const QString directory = QFileInfo(model_->entry(rows.first()).current.url().toLocalFile()).path();
  const QString filename = QFileDialog::getOpenFileName(this, tr("Load cover from file"), directory, tr(kLoadImageFileFilter) + u";;"_s + tr(kAllFilesFilterSpec));
  if (filename.isEmpty()) return;

  // Like a dropped file, only a regular file up to the size limit is read, a named pipe or a device like /dev/zero would block or never end.
  if (!IsCoverFileCandidate(filename)) {
    PlainTextMessageBox::Warning(this, tr("Cover"), tr("%1 is not an image file which can be used, it must be a regular file of at most %2 MB.").arg(filename).arg(kMaxCoverFileSize / (1024 * 1024)));
    return;
  }
  QFile file(filename);
  if (!file.open(QIODevice::ReadOnly)) {
    PlainTextMessageBox::Warning(this, tr("Cover"), tr("Could not open %1: %2").arg(filename, file.errorString()));
    return;
  }
  // Read at most one byte more than the limit, so the limit holds even if the file grows after its size was checked.
  const QByteArray image_data = file.read(kMaxCoverFileSize + 1);
  file.close();
  if (image_data.size() > kMaxCoverFileSize || QImage::fromData(image_data).isNull()) {
    PlainTextMessageBox::Warning(this, tr("Cover"), tr("%1 is not an image which can be read.").arg(filename));
    return;
  }

  EmbedCover(image_data, Utilities::MimeTypeFromData(image_data));

}

void TagTableEditor::PasteCover() {

  QString mimetype;
  const QByteArray image_data = CoverDataFromMimeData(QGuiApplication::clipboard()->mimeData(), &mimetype);
  if (image_data.isEmpty()) return;
  EmbedCover(image_data, mimetype);

}

void TagTableEditor::CopyCover() {

  const QList<int> rows = SelectedRows();
  if (rows.isEmpty()) return;

  QImage image;
  tagger_client_->LoadCoverImageBlocking(model_->entry(rows.first()).current.url().toLocalFile(), image);
  if (!image.isNull()) QGuiApplication::clipboard()->setImage(image);

}

void TagTableEditor::SaveCoverToFile() {

  const QList<int> rows = SelectedRows();
  if (rows.isEmpty()) return;

  const Song &song = model_->entry(rows.first()).current;
  QByteArray image_data;
  tagger_client_->LoadCoverDataBlocking(song.url().toLocalFile(), image_data);
  if (image_data.isEmpty()) return;

  // The cover is saved as it is embedded, in its own format.
  const QString format = ImageUtils::CoverImageFormatFromMimeType(Utilities::MimeTypeFromData(image_data));
  const QString extension = format.isEmpty() ? u"jpg"_s : format;
  const QString initial_filename = QFileInfo(song.url().toLocalFile()).dir().filePath(u"cover."_s + extension);
  const QString filename = QFileDialog::getSaveFileName(this, tr("Save cover to file"), initial_filename, tr(kSaveImageFileFilter) + u";;"_s + tr(kAllFilesFilterSpec));
  if (filename.isEmpty()) return;

  QSaveFile file(filename);
  if (!file.open(QIODevice::WriteOnly) || file.write(image_data) != image_data.size() || !file.commit()) {
    PlainTextMessageBox::Warning(this, tr("Cover"), tr("Could not save the cover to %1").arg(filename));
  }

}

void TagTableEditor::RemoveCover() {

  QList<int> rows;
  const QList<int> selected_rows = SelectedRows();
  for (const int row : selected_rows) {
    if (model_->entry(row).current.art_embedded()) rows << row;
  }
  if (rows.isEmpty() || save_pending_ > 0 || !CommitCellEditor()) return;

  const QString question = tr("Remove the embedded cover from %n file(s)? Cover files in the album folders are kept.", "", static_cast<int>(rows.count())) + u"\n\n"_s + tr("The cover is removed from the files right away, other changes are only written when saving.");
  if (QMessageBox::question(this, tr("Remove embedded cover"), question, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;

  QStringList errors;
  for (const int row : std::as_const(rows)) {
    const QString filename = model_->entry(row).current.url().toLocalFile();
    // Empty cover data removes the embedded cover.
    const TaggerResult result = tagger_client_->SaveCoverBlocking(filename, SaveTagCoverData());
    if (!result.success()) errors << tr("Could not remove the cover from %1: %2").arg(filename, result.error_string());
  }
  const SongList songs = RefreshRows(rows);

  SongList collection_songs;
  for (const Song &song : songs) {
    if (song.is_local_collection_song()) collection_songs << song;
  }
  if (!collection_songs.isEmpty() && collection_backend_) collection_backend_->AddOrUpdateSongsAsync(collection_songs);
  if (!errors.isEmpty()) PlainTextMessageBox::Warning(this, tr("Cover"), errors.join(u"\n"_s));

}

void TagTableEditor::Actions() {

  if (!ApplyInput()) return;
  const QList<int> rows = SelectedOrAllRows();
  if (rows.isEmpty()) return;

  TagActionsDialog dialog(model_, rows, this);
  if (dialog.exec() != QDialog::Accepted) return;
  model_->ApplyChanges(dialog.Changes(), dialog.CheckedGroupNames());
  SelectionChanged();

}

void TagTableEditor::QuickAction() {

  if (!ApplyInput()) return;
  const QList<int> rows = SelectedOrAllRows();
  if (rows.isEmpty()) return;

  TagActionEditDialog dialog(TagActions::Action(), this);
  dialog.setWindowTitle(tr("Quick action"));
  if (dialog.exec() != QDialog::Accepted) return;
  const TagActions::Action action = dialog.action();
  model_->ApplyChanges(TagActions::Apply(QList<TagActions::Action>() << action, model_, rows), action.Description());
  SelectionChanged();

}

void TagTableEditor::EstimateTempo() {

  if (!ApplyInput()) return;
  const QList<int> rows = SelectedOrAllRows();
  if (rows.isEmpty() || save_pending_ > 0) return;

  // The dialog only blocks the tag table, so a song can be played in the main window to tap along.
  TagTempoDialog *dialog = new TagTempoDialog(model_, rows, this);
  dialog->setAttribute(Qt::WA_DeleteOnClose);
  // The rows of the dialog are not valid anymore when other files are opened.
  QObject::connect(model_, &TagTableModel::modelReset, dialog, &TagTempoDialog::reject);
  QObject::connect(dialog, &TagTempoDialog::accepted, this, [this, dialog]() {
    model_->ApplyChanges(dialog->Changes(), dialog->windowTitle());
    SelectionChanged();
  });
  dialog->open();

}

void TagTableEditor::RunActionGroup(const int index) {

  if (!ApplyInput()) return;
  const QList<TagActions::Group> groups = TagActions::LoadGroups();
  if (index < 0 || index >= groups.count()) return;
  const QList<int> rows = SelectedOrAllRows();
  if (rows.isEmpty()) return;
  model_->ApplyChanges(TagActions::Apply(groups.at(index).actions, model_, rows), groups.at(index).name);
  SelectionChanged();

}

QList<int> TagTableEditor::RowsInViewOrder() const {

  const QList<int> selected = SelectedRows();
  QList<int> rows;
  for (int proxy_row = 0; proxy_row < proxy_->rowCount(); ++proxy_row) {
    const int row = proxy_->mapToSource(proxy_->index(proxy_row, 0)).row();
    if (selected.isEmpty() || selected.contains(row)) rows << row;
  }
  return rows;

}

QList<int> TagTableEditor::VisibleColumns() const {

  QList<int> columns;
  const QHeaderView *header = table_->horizontalHeader();
  for (int visual = 0; visual < header->count(); ++visual) {
    const int column = header->logicalIndex(visual);
    if (!header->isSectionHidden(column)) columns << column;
  }
  return columns;

}

void TagTableEditor::ExportCsv() { Export(false); }

void TagTableEditor::ExportHtml() { Export(true); }

void TagTableEditor::Export(const bool html) {

  const QList<int> rows = RowsInViewOrder();
  if (rows.isEmpty()) return;

  Settings s;
  s.beginGroup(QLatin1String(kSettingsGroup));
  const QString directory = s.value("export_directory", QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).toString();
  s.endGroup();

  const QString filter_semicolon = tr("CSV, separated by semicolons (*.csv)");
  const QString filter_comma = tr("CSV, separated by commas (*.csv)");
  const QString filter_tab = tr("Tab separated (*.tsv *.txt)");
  const QString filter_html = tr("HTML (*.html *.htm)");
  QString selected_filter = html ? filter_html : filter_semicolon;
  const QString filters = html ? filter_html : QStringList({filter_semicolon, filter_comma, filter_tab}).join(u";;"_s);
  QString filename = QFileDialog::getSaveFileName(this, html ? tr("Export as HTML") : tr("Export as CSV"), QDir(directory).filePath(html ? u"tags.html"_s : u"tags.csv"_s), filters, &selected_filter);
  if (filename.isEmpty()) return;
  if (QFileInfo(filename).suffix().isEmpty()) filename += html ? u".html"_s : selected_filter == filter_tab ? u".tsv"_s : u".csv"_s;

  QString content;
  if (html) {
    content = TagExport::ToHtml(model_, rows, VisibleColumns(), tr("Tag table"));
  }
  else {
    const QChar separator = selected_filter == filter_comma ? u',' : selected_filter == filter_tab ? u'\t' : u';';
    // With a byte order mark, spreadsheet programs read the file as UTF-8.
    content = QChar(0xFEFF) + TagExport::ToCsv(model_, rows, VisibleColumns(), separator);
  }

  QFile file(filename);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write(content.toUtf8()) == -1) {
    PlainTextMessageBox::Warning(this, tr("Edit tags"), tr("Could not write %1: %2").arg(filename, file.errorString()));
    return;
  }
  file.close();

  s.beginGroup(QLatin1String(kSettingsGroup));
  s.setValue("export_directory", QFileInfo(filename).path());
  s.endGroup();

  label_status_->setText(tr("%n file(s) exported to %1", "", static_cast<int>(rows.count())).arg(filename));

}

void TagTableEditor::ExportTemplate() {

  const QList<int> rows = RowsInViewOrder();
  if (rows.isEmpty()) return;

  TagExportTemplateDialog dialog(model_, rows, this);
  if (dialog.exec() != QDialog::Accepted) return;
  const TagExport::Template export_template = dialog.SelectedTemplate();

  Settings s;
  s.beginGroup(QLatin1String(kSettingsGroup));
  const QString directory = s.value("export_directory", QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).toString();
  s.endGroup();

  // The extension is from the template, it can't contain a path.
  QString extension = export_template.extension;
  extension.remove(u'/').remove(u'\\').remove(u'.');
  if (extension.isEmpty()) extension = u"txt"_s;
  const QString filter = tr("%1 file (*.%2)").arg(export_template.name, extension) + u";;"_s + tr("All files (*)");
  QString filename = QFileDialog::getSaveFileName(this, tr("Export with template"), QDir(directory).filePath(u"tags."_s + extension), filter);
  if (filename.isEmpty()) return;
  if (QFileInfo(filename).suffix().isEmpty()) filename += u'.' + extension;

  const QString content = TagExport::ToTemplate(model_, rows, export_template, tr("Tag table"));
  QSaveFile file(filename);
  if (!file.open(QIODevice::WriteOnly) || file.write(content.toUtf8()) == -1 || !file.commit()) {
    PlainTextMessageBox::Warning(this, tr("Edit tags"), tr("Could not write %1: %2").arg(filename, file.errorString()));
    return;
  }

  s.beginGroup(QLatin1String(kSettingsGroup));
  s.setValue("export_directory", QFileInfo(filename).path());
  s.endGroup();

  label_status_->setText(tr("%n file(s) exported to %1", "", static_cast<int>(rows.count())).arg(filename));

}

void TagTableEditor::CreatePlaylist() {

  const QList<int> rows = RowsInViewOrder();
  if (rows.isEmpty()) return;

  // The files are read again by the playlist, unsaved changes are not in it.
  if (!MaybeSave(tr("The tag table has unsaved changes. Save them before creating the playlist?"), [this]() { CreatePlaylist(); })) return;

  QList<QUrl> urls;
  for (const int row : rows) urls << model_->entry(row).original.url();

  MimeData *mimedata = new MimeData(false, false, false, false, true);
  mimedata->setUrls(urls);
  mimedata->override_user_settings_ = true;
  // A playlist from a folder is named after the folder.
  mimedata->name_for_new_playlist_ = folder_.isEmpty() ? tr("Tag table") : QDir(folder_).dirName();
  Q_EMIT AddToPlaylist(mimedata);

  label_status_->setText(tr("New playlist with %n file(s)", "", static_cast<int>(urls.count())));

}

void TagTableEditor::SavePlaylistFile() {

  const QList<int> rows = RowsInViewOrder();
  if (rows.isEmpty()) return;

  Settings s;
  s.beginGroup(QLatin1String(kSettingsGroup));
  const QString directory = s.value("playlist_directory", QFileInfo(model_->entry(rows.first()).original.url().toLocalFile()).path()).toString();
  s.endGroup();

  QString filename = QFileDialog::getSaveFileName(this, tr("Save playlist as M3U file"), QDir(directory).filePath(u"playlist.m3u8"_s), tr("M3U playlist (*.m3u8 *.m3u)"));
  if (filename.isEmpty()) return;
  if (QFileInfo(filename).suffix().isEmpty()) filename += u".m3u8"_s;

  QList<TagPlaylist::Entry> entries;
  for (const int row : rows) {
    const TagTableModel::Entry &e = model_->entry(row);
    const qint64 length_nanosec = e.original.length_nanosec();
    entries << TagPlaylist::Entry{e.original.url().toLocalFile(), length_nanosec > 0 ? length_nanosec / kNsecPerSec : -1, model_->Value(row, u"artist"_s), model_->Value(row, u"title"_s)};
  }

  QSaveFile file(filename);
  if (!file.open(QIODevice::WriteOnly) || file.write(TagPlaylist::ToM3u8(entries, QFileInfo(filename).absolutePath()).toUtf8()) == -1 || !file.commit()) {
    PlainTextMessageBox::Warning(this, tr("Edit tags"), tr("Could not write %1: %2").arg(filename, file.errorString()));
    return;
  }

  s.beginGroup(QLatin1String(kSettingsGroup));
  s.setValue("playlist_directory", QFileInfo(filename).path());
  s.endGroup();

  label_status_->setText(tr("Playlist with %n file(s) saved to %1", "", static_cast<int>(entries.count())).arg(filename));

}

void TagTableEditor::EditLyrics() {

  const QList<int> rows = SelectedRows();
  if (rows.isEmpty() || save_pending_ > 0 || !CommitCellEditor()) return;

  if (!lyrics_editor_) {
    lyrics_editor_.reset(new LyricsEditor(tagger_client_, collection_backend_, lyrics_providers_, this));
    QObject::connect(&*lyrics_editor_, &LyricsEditor::Error, this, &TagTableEditor::Error);
    QObject::connect(&*lyrics_editor_, &LyricsEditor::accepted, this, [this]() { SubEditorAccepted(&*lyrics_editor_); });
  }
  ShowSubEditor(&*lyrics_editor_, rows);

}

void TagTableEditor::EditCoverAndDetails() {

  const QList<int> rows = SelectedRows();
  if (rows.isEmpty()) return;
  if (!MaybeSave(tr("The tag table has unsaved changes. They need to be saved before editing the cover. Save them now?"), [this]() { EditCoverAndDetails(); })) return;

  if (!tag_editor_) {
    tag_editor_.reset(new TagEditor(network_, tagger_client_, collection_backend_, albumcover_loader_, current_albumcover_loader_, cover_providers_, lyrics_providers_, streaming_services_, credentials_manager_, this));
    tag_editor_->setWindowTitle(tr("Edit track details"));
    QObject::connect(&*tag_editor_, &TagEditor::Error, this, &TagTableEditor::Error);
    QObject::connect(&*tag_editor_, &TagEditor::accepted, this, [this]() { SubEditorAccepted(&*tag_editor_); });
  }
  ShowSubEditor(&*tag_editor_, rows);

}

void TagTableEditor::SwitchToTagEditor() {

  if (model_->rowCount() == 0) return;
  // Both editors change the same fields.
  if (!MaybeSave(tr("The tag table has unsaved changes. Save them before opening the track details?"), [this]() { SwitchToTagEditor(); })) return;

  SongList songs;
  for (int row = 0; row < model_->rowCount(); ++row) songs << model_->entry(row).original;
  Q_EMIT EditTrackDetails(songs);

}

void TagTableEditor::ShowSubEditor(SongEditor *editor, const QList<int> &rows) {

  // The songs as they are in the files, changes which are not saved are only for the tag table.
  SongList songs;
  for (const int row : rows) songs << model_->entry(row).original;
  editor->SetSongs(songs);
  // Files which are renamed or changed in the table in the meantime could not be saved by the editor, or it would replace the changes.
  editor->setWindowModality(Qt::WindowModal);
  editor->show();
  editor->raise();

}

void TagTableEditor::SubEditorAccepted(const SongEditor *editor) {

  // The lyrics editor and the tag editor update the collection themselves, the files are read again to show the changes.
  // Other files can be open in the table now, so the rows are found by the files.
  const SongList edited_songs = editor->songs();
  const SongList original_songs = editor->original_songs();
  QHash<QUrl, qsizetype> indexes;
  for (qsizetype i = 0; i < edited_songs.count() && i < original_songs.count(); ++i) indexes.insert(edited_songs.at(i).url(), i);

  QList<int> rows;
  SongList base_songs;
  for (int row = 0; row < model_->rowCount(); ++row) {
    Song song = model_->entry(row).original;
    const qsizetype i = indexes.value(song.url(), -1);
    if (i == -1) continue;
    const Song &edited_song = edited_songs.at(i);
    const Song &original_song = original_songs.at(i);
    // Lyrics in the database or an LRC file and the cover shown for the song are not in the file, without them saving the row later would bring back the previous ones.
    if (edited_song.lyrics() != original_song.lyrics() || edited_song.lyrics_storage_type() != original_song.lyrics_storage_type()) {
      song.set_lyrics(edited_song.lyrics());
      song.set_lyrics_storage_type(edited_song.lyrics_storage_type());
    }
    if (edited_song.synced_lyrics() != original_song.synced_lyrics() || edited_song.synced_lyrics_storage_type() != original_song.synced_lyrics_storage_type()) {
      song.set_synced_lyrics(edited_song.synced_lyrics());
      song.set_synced_lyrics_storage_type(edited_song.synced_lyrics_storage_type());
      song.set_lrc_mtime(edited_song.lrc_mtime());
    }
    if (!edited_song.IsArtEqual(original_song)) {
      song.set_art_automatic(edited_song.art_automatic());
      song.set_art_automatic_mtime(edited_song.art_automatic_mtime());
      song.set_art_manual(edited_song.art_manual());
      song.set_art_unset(edited_song.art_unset());
    }
    rows << row;
    base_songs << song;
  }
  if (!rows.isEmpty()) RefreshRows(rows, base_songs);

}

void TagTableEditor::ReloadRows(const QList<int> &rows) {

  updating_rows_ = true;
  for (const int row : rows) {
    model_->ResetRow(row, ReloadTableSong(model_->entry(row).original));
  }
  updating_rows_ = false;
  model_->undo_stack()->clear();
  SelectionChanged();
  UpdateStatus();

}

SongList TagTableEditor::RefreshRows(const QList<int> &rows, const SongList &base_songs, const bool mark_changed) {

  SongList songs;
  SongList table_songs;
  for (qsizetype i = 0; i < rows.count(); ++i) {
    Song song;
    table_songs << ReloadTableSong(i < base_songs.count() ? base_songs.at(i) : model_->entry(rows.at(i)).original, &song);
    songs << song;
  }
  model_->RefreshRows(rows, table_songs, mark_changed);
  SongsChanged();
  return songs;

}

void TagTableEditor::Reload() {

  if (save_pending_ > 0 || !CommitCellEditor()) return;
  if (HasUnsavedChanges()) {
    if (QMessageBox::question(this, tr("Edit tags"), tr("Discard the unsaved changes and read the files again?"), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
  }
  QList<int> rows;
  for (int row = 0; row < model_->rowCount(); ++row) rows << row;
  ReloadRows(rows);
  ApplyChecks();

}

void TagTableEditor::Save() {

  // Changes typed in the field panel which were not applied yet are applied first.
  if (save_pending_ > 0 || !ApplyInput()) return;

  if (!model_->HasChanges()) return;

  save_errors_.clear();
  saving_undo_items_.clear();
  saved_without_undo_ = 0;
  saved_old_urls_.clear();
  saved_songs_.clear();
  saved_rated_files_.clear();
  saved_collection_songs_.clear();

  QStringList tag_fields = TagTableModel::EditableFields();
  tag_fields.removeAll(u"filename"_s);

  // Check the new file names first, so a rename which would fail is found before anything is written.
  QSet<QString> new_paths;
  for (int row = 0; row < model_->rowCount(); ++row) {
    const TagTableModel::Entry &e = model_->entry(row);
    if (e.new_basename.isEmpty()) continue;
    const QFileInfo fileinfo(e.original.url().toLocalFile());
    const QString new_path = fileinfo.dir().filePath(e.new_basename + u'.' + fileinfo.suffix());
    // A file is only renamed within its directory.
    if (QFileInfo(new_path).absolutePath() != fileinfo.absolutePath()) {
      PlainTextMessageBox::Warning(this, tr("Edit tags"), tr("The file %1 can't be renamed to %2, the name is not valid.").arg(fileinfo.fileName(), e.new_basename));
      return;
    }
    // A link to a file which doesn't exist is a file too, renaming to it would write to where it points to.
    const QFileInfo new_fileinfo(new_path);
    if (((new_fileinfo.exists() || new_fileinfo.isSymLink()) && new_fileinfo.canonicalFilePath() != fileinfo.canonicalFilePath()) || new_paths.contains(new_path)) {
      PlainTextMessageBox::Warning(this, tr("Edit tags"), tr("The file %1 can't be renamed to %2, the file exists already.").arg(fileinfo.fileName(), QFileInfo(new_path).fileName()));
      return;
    }
    new_paths << new_path;
  }

  struct SaveItem {
    int row;
    QStringList changed_fields;
  };
  QList<SaveItem> items;
  for (int row = 0; row < model_->rowCount(); ++row) {
    if (!model_->IsModified(row)) continue;
    QStringList changed_fields;
    for (const QString &field : std::as_const(tag_fields)) {
      if (model_->IsFieldModified(row, field)) changed_fields << field;
    }
    items << SaveItem{row, changed_fields};
  }

  table_->setEnabled(false);
  save_pending_ = static_cast<int>(items.count());
  UpdateStatus();
  UpdateUndoLastSave();

  for (const SaveItem &item : std::as_const(items)) {
    const int row = item.row;
    const TagTableModel::Entry e = model_->entry(row);
    const QString filename = e.original.url().toLocalFile();

    // Renames the file after the tags were written, and updates the row.
    const bool rating_changed = item.changed_fields.contains(u"rating"_s);
    const auto finish = [this, row, rating_changed, new_basename = e.new_basename, rating = e.current.rating()](const bool tags_success, const QString &error, TagSaveUndo::Item undo_item) {
      Song song = model_->entry(row).original;
      const QUrl old_url = song.url();
      if (!tags_success) {
        save_errors_ << tr("Could not write metadata to %1: %2").arg(old_url.toLocalFile(), error);
      }
      else {
        if (!new_basename.isEmpty()) {
          const QFileInfo fileinfo(old_url.toLocalFile());
          const QString new_path = fileinfo.dir().filePath(new_basename + u'.' + fileinfo.suffix());
          // QFile::rename() doesn't see a link to a file which doesn't exist, and copies the file through it.
          const QFileInfo new_fileinfo(new_path);
          const bool dead_link = new_fileinfo.isSymLink() && !new_fileinfo.exists();
          if (!dead_link && QFile::rename(fileinfo.filePath(), new_path)) {
            song.set_url(QUrl::fromLocalFile(new_path));
            song.set_basefilename(QFileInfo(new_path).fileName());
          }
          else {
            save_errors_ << tr("Could not rename %1 to %2").arg(fileinfo.fileName(), QFileInfo(new_path).fileName());
          }
        }
        undo_item.rating_before = song.rating();
        // The rating of the song from the collection is used before the one from the file.
        if (rating_changed) song.set_rating(rating);
        model_->ResetRow(row, ReloadTableSong(song, &song));
        undo_item.old_url = old_url;
        undo_item.new_url = song.url();
        undo_item.length_nanosec = song.length_nanosec();
        undo_item.samplerate = song.samplerate();
        TagSaveUndo::SetFileState(&undo_item);
        if (!undo_item.empty()) saving_undo_items_ << undo_item;
        if (rating_changed) saved_rated_files_ << old_url;
        saved_old_urls_ << old_url;
        saved_songs_ << song;
        if (song.is_local_collection_song()) saved_collection_songs_ << song;
      }
      --save_pending_;
      if (save_pending_ <= 0) SaveFinished();
    };

    if (item.changed_fields.isEmpty()) {
      // Only renamed.
      finish(true, QString(), TagSaveUndo::Item());
      continue;
    }

    // Only the changed fields are written, the other tags are kept as they are in the file.
    const Song current = e.current;
    const QStringList changed_fields = item.changed_fields;
    // The rating is not one of the tags for the tagger.
    TaggerClient::SaveOptions save_tags_options;
    if (rating_changed) save_tags_options |= TaggerClient::SaveOption::Rating;
    if (changed_fields.count() > (rating_changed ? 1 : 0)) save_tags_options |= TaggerClient::SaveOption::Tags;
    // Set in the tagger thread before the reply is finished.
    SharedPtr<TagSaveUndo::Item> undo_item = make_shared<TagSaveUndo::Item>();
    SharedPtr<bool> undo_available = make_shared<bool>(false);
    // The fields with several values are set as one text with the song, they are set as separate values again in the same write,
    // with the values the file had before saving for the unchanged fields.
    TaggerReplyPtr reply = tagger_client_->UpdateFileAsync(filename, [current, changed_fields, undo_item](Song &song) {
      if (changed_fields.contains(u"rating"_s)) {
        undo_item->rating_changed = true;
        undo_item->file_rating_before = song.rating();
        undo_item->rating_after = current.rating();
      }
      for (const QString &field : changed_fields) {
        TagTableModel::SetFieldValue(&song, field, TagTableModel::FieldValue(current, field));
      }
      return true;
    }, [current, changed_fields](const QMap<QString, QStringList> &properties_before, QMap<QString, QStringList> *properties) {
      const bool values_changed = TagMultiValues::UpdateProperties(current, changed_fields, properties_before, properties);
      const bool bpm_changed = TagMultiValues::UpdateBpm(current, changed_fields, properties);
      return values_changed || bpm_changed;
    }, [undo_item, undo_available, filetype = current.filetype()](const TagSaveUndo::Properties &properties_before, const TagSaveUndo::Properties &properties_after) {
      // TagLib joins several artists of ASF files to one, and doesn't keep the order of other values, so the previous tags can't be written again.
      if (filetype == Song::FileType::ASF) return;
      undo_item->before = properties_before;
      undo_item->after = properties_after;
      TagSaveUndo::KeepChanged(&undo_item->before, &undo_item->after);
      *undo_available = true;
    }, save_tags_options);
    SharedPtr<QMetaObject::Connection> connection = make_shared<QMetaObject::Connection>();
    *connection = QObject::connect(&*reply, &TaggerReply::Finished, this, [this, reply, finish, connection, undo_item, undo_available]() {
      if (reply->success() && !*undo_available) ++saved_without_undo_;
      finish(reply->success(), reply->error(), *undo_available ? *undo_item : TagSaveUndo::Item());
      QObject::disconnect(*connection);
    }, Qt::QueuedConnection);
  }

}

void TagTableEditor::SaveFinished() {

  // Reset before a warning is shown, so only the saving started when closing closes the window.
  const bool close_window = close_after_save_ && save_errors_.isEmpty();
  close_after_save_ = false;
  std::function<void()> continue_action;
  std::swap(continue_action, after_save_);
  if (!save_errors_.isEmpty()) continue_action = nullptr;
  save_pending_ = 0;
  setEnabled(true);
  table_->setEnabled(true);

  if (!saved_collection_songs_.isEmpty()) {
    collection_backend_->AddOrUpdateSongsAsync(saved_collection_songs_);
  }
  if (!saved_songs_.isEmpty()) {
    Q_EMIT SongsSaved(saved_old_urls_, saved_songs_, saved_rated_files_);
  }

  // The rows which failed keep their changes, the undo history refers to the saved rows too, so it's cleared.
  if (save_errors_.isEmpty()) {
    model_->undo_stack()->clear();
  }
  else {
    model_->undo_stack()->setClean();
    PlainTextMessageBox::Warning(this, tr("Edit tags"), save_errors_.join(u"\n"_s));
  }

  renamed_files_.clear();
  for (qsizetype i = 0; i < saved_songs_.count(); ++i) {
    if (saved_songs_.at(i).url() != saved_old_urls_.at(i)) renamed_files_.insert(saved_old_urls_.at(i), saved_songs_.at(i).url());
  }

  const int saved_files = static_cast<int>(saved_songs_.count());
  // Only the last saving can be taken back, also when it's one which can't be taken back.
  if (saved_files > 0) undo_save_items_ = saving_undo_items_;
  saving_undo_items_.clear();

  saved_old_urls_.clear();
  saved_songs_.clear();
  saved_rated_files_.clear();
  saved_collection_songs_.clear();

  SongsChanged();
  FinishFieldsWithoutFocus();
  UpdateUndoLastSave();
  if (saved_files > 0) {
    QString status = tr("%n file(s) saved.", "", saved_files);
    if (saved_without_undo_ > 0) status += u' ' + tr("The tags of %n file(s) can't be taken back, not with this file format.", "", saved_without_undo_);
    label_status_->setText(status);
  }

  if (close_window && !HasUnsavedChanges()) CloseWindow();

  // From the event loop, the action can open a dialog, and this is called while the reply of the tagger is handled.
  if (continue_action) QTimer::singleShot(0, this, continue_action);

}

QString TagTableEditor::UndoLastSaveToolTip() {
  return tr("Writes the previous tags to the files again and gives them their previous names. Tags which were changed by something else since are kept. Covers and lyrics are not taken back.");
}

void TagTableEditor::UpdateUndoLastSave() {

  const bool available = !undo_save_items_.isEmpty();
  action_undo_save_->setEnabled(available && save_pending_ == 0);
  // The changes which are being written can't be undone in the table.
  action_undo_->setEnabled(save_pending_ == 0 && model_->undo_stack()->canUndo());
  action_redo_->setEnabled(save_pending_ == 0 && model_->undo_stack()->canRedo());
  button_undo_save_->setVisible(available);

}

void TagTableEditor::UndoLastSave() {

  if (save_pending_ > 0 || undo_save_items_.isEmpty() || !CommitCellEditor()) return;

  save_errors_.clear();
  saving_undo_items_.clear();
  saved_old_urls_.clear();
  saved_songs_.clear();
  saved_rated_files_.clear();
  saved_collection_songs_.clear();
  undone_files_ = 0;

  // All files are checked first, before anything is written.
  QList<TagSaveUndo::Item> items;
  for (const TagSaveUndo::Item &item : std::as_const(undo_save_items_)) {
    const QString filename = item.new_url.toLocalFile();
    QString error;
    if (!QFileInfo(filename).isFile()) {
      error = tr("the file doesn't exist anymore");
    }
    else {
      Song song;
      if (TagSaveUndo::IsOtherFile(item, undo_save_items_) || !tagger_client_->ReadFileBlocking(filename, song).success() || song.length_nanosec() != item.length_nanosec || song.samplerate() != item.samplerate) {
        error = tr("another file has this name now");
      }
    }
    if (error.isEmpty()) {
      items << item;
    }
    else {
      save_errors_ << tr("%1 was not changed: %2").arg(filename, error);
      saving_undo_items_ << item;
    }
  }

  table_->setEnabled(false);
  // One more, so it's not finished before all files are started.
  save_pending_ = static_cast<int>(items.count()) + 1;
  UpdateStatus();
  UpdateUndoLastSave();

  for (const TagSaveUndo::Item &item : std::as_const(items)) {
    if (!item.tags_changed()) {
      UndoSaveItemFinished(item, UndoSaveResult(), true, QString());
      continue;
    }
    // Set in the tagger thread before the reply is finished.
    SharedPtr<UndoSaveResult> result = make_shared<UndoSaveResult>();
    const TaggerClient::UpdateProperties update_properties = [item, result](const TagSaveUndo::Properties &properties_before, TagSaveUndo::Properties *properties) {
      result->restored = TagSaveUndo::Restore(item, properties, &result->skipped);
      if (item.rating_changed) {
        // The rating is written by the tagger, but the file can have had it only in another tag before.
        const QString rating_tag = QLatin1String(TagSaveUndo::kRatingTag);
        const TagSaveUndo::Properties &rating_properties = result->rating_restored ? item.before : properties_before;
        properties->remove(rating_tag);
        if (rating_properties.contains(rating_tag)) properties->insert(rating_tag, rating_properties.value(rating_tag));
        return true;
      }
      return !result->restored.isEmpty();
    };
    const TaggerClient::PropertiesSaved properties_saved = [result](const TagSaveUndo::Properties&, const TagSaveUndo::Properties &properties_after) {
      result->properties = properties_after;
      result->written = true;
    };
    TaggerReplyPtr reply;
    if (item.rating_changed) {
      reply = tagger_client_->UpdateFileAsync(item.new_url.toLocalFile(), [item, result](Song &song) {
        result->rating_restored = TagTableModel::RatingText(song.rating()) == TagTableModel::RatingText(item.rating_after);
        if (result->rating_restored) song.set_rating(item.file_rating_before);
        return true;
      }, update_properties, properties_saved, TaggerClient::SaveOption::Rating);
    }
    else {
      reply = tagger_client_->UpdatePropertiesAsync(item.new_url.toLocalFile(), update_properties, properties_saved);
    }
    SharedPtr<QMetaObject::Connection> connection = make_shared<QMetaObject::Connection>();
    *connection = QObject::connect(&*reply, &TaggerReply::Finished, this, [this, item, result, reply, connection]() {
      UndoSaveItemFinished(item, *result, reply->success(), reply->error());
      QObject::disconnect(*connection);
    }, Qt::QueuedConnection);
  }

  --save_pending_;
  if (save_pending_ <= 0) UndoLastSaveFinished();

}

void TagTableEditor::UndoSaveItemFinished(const TagSaveUndo::Item &item, const UndoSaveResult &result, const bool success, const QString &error) {

  const QString filename = item.new_url.toLocalFile();
  TagSaveUndo::Item remaining = item;
  // Like when saving, the file is only renamed when its tags were written.
  if (!success) {
    save_errors_ << tr("Could not write metadata to %1: %2").arg(filename, error);
  }
  else {
    QStringList failed;
    TagSaveUndo::Properties before;
    TagSaveUndo::Properties after;
    for (const QString &key : result.skipped) {
      if (item.before.contains(key)) before.insert(key, item.before.value(key));
      if (item.after.contains(key)) after.insert(key, item.after.value(key));
    }
    for (const QString &key : result.restored) {
      // Checked in the file, not that a tag is lost without noticing it.
      if (result.written && result.properties.contains(key) == item.before.contains(key) && result.properties.value(key) == item.before.value(key)) continue;
      failed << key;
      if (item.before.contains(key)) before.insert(key, item.before.value(key));
      if (result.properties.contains(key)) after.insert(key, result.properties.value(key));
    }
    QStringList skipped = result.skipped;
    if (item.rating_changed && !result.rating_restored) {
      const QString rating_tag = QLatin1String(TagSaveUndo::kRatingTag);
      if (item.before.contains(rating_tag)) before.insert(rating_tag, item.before.value(rating_tag));
      if (item.after.contains(rating_tag)) after.insert(rating_tag, item.after.value(rating_tag));
      skipped << TagTableModel::FieldTitle(u"rating"_s);
    }
    remaining.rating_changed = item.rating_changed && !result.rating_restored;
    remaining.before = before;
    remaining.after = after;
    if (!skipped.isEmpty()) save_errors_ << tr("%1: these tags were changed by something else since and are kept: %2").arg(filename, skipped.join(u", "_s));
    if (!failed.isEmpty()) save_errors_ << tr("%1: these tags could not be taken back: %2").arg(filename, failed.join(u", "_s));

    bool renamed = false;
    if (item.renamed()) {
      const QString rename_error = TagSaveUndo::RenameBack(item);
      renamed = rename_error.isEmpty();
      if (renamed) {
        remaining.new_url = item.old_url;
      }
      else {
        save_errors_ << tr("Could not rename %1 to %2").arg(filename, item.old_url.fileName()) + u": "_s + rename_error;
      }
    }

    if (renamed || result.rating_restored || !result.restored.isEmpty()) {
      ++undone_files_;
      TagSaveUndo::SetFileState(&remaining);
      saved_old_urls_ << item.new_url;
      if (result.rating_restored) saved_rated_files_ << item.new_url;
      // Only the URL and the rating are used.
      Song song;
      song.set_url(remaining.new_url);
      song.set_rating(item.rating_before);
      saved_songs_ << song;
    }
  }
  if (!remaining.empty()) saving_undo_items_ << remaining;

  --save_pending_;
  if (save_pending_ <= 0) UndoLastSaveFinished();

}

void TagTableEditor::UndoLastSaveFinished() {

  save_pending_ = 0;
  setEnabled(true);
  table_->setEnabled(true);
  undo_save_items_ = saving_undo_items_;
  saving_undo_items_.clear();
  std::function<void()> continue_action;
  std::swap(continue_action, after_save_);

  // The rows are read again from the files, changes which are not saved are kept.
  QHash<QUrl, Song> restored_songs;
  for (qsizetype i = 0; i < saved_songs_.count(); ++i) restored_songs.insert(saved_old_urls_.at(i), saved_songs_.at(i));
  saved_old_urls_.clear();
  saved_songs_.clear();
  renamed_files_.clear();
  QList<int> rows;
  SongList base_songs;
  for (int row = 0; row < model_->rowCount(); ++row) {
    Song song = model_->entry(row).original;
    const QUrl old_url = song.url();
    if (!restored_songs.contains(old_url)) continue;
    const Song restored_song = restored_songs.value(old_url);
    if (saved_rated_files_.contains(old_url)) song.set_rating(restored_song.rating());
    const QUrl new_url = restored_song.url();
    if (new_url != old_url) {
      song.set_url(new_url);
      song.set_basefilename(QFileInfo(new_url.toLocalFile()).fileName());
      renamed_files_.insert(old_url, new_url);
    }
    rows << row;
    base_songs << song;
    saved_old_urls_ << old_url;
  }
  const SongList songs = RefreshRows(rows, base_songs, false);

  for (const Song &song : songs) {
    if (song.is_local_collection_song()) saved_collection_songs_ << song;
  }
  if (!saved_collection_songs_.isEmpty()) collection_backend_->AddOrUpdateSongsAsync(saved_collection_songs_);
  if (!songs.isEmpty()) Q_EMIT SongsSaved(saved_old_urls_, songs, saved_rated_files_);
  saved_old_urls_.clear();
  saved_rated_files_.clear();
  saved_collection_songs_.clear();

  FinishFieldsWithoutFocus();
  UpdateUndoLastSave();
  label_status_->setText(tr("The last save was taken back for %n file(s).", "", undone_files_));
  if (!save_errors_.isEmpty()) PlainTextMessageBox::Warning(this, tr("Take back last save"), save_errors_.join(u"\n"_s));

  if (continue_action) QTimer::singleShot(0, this, continue_action);

}

bool TagTableEditor::HasUnsavedChanges() const {
  return model_->HasChanges() || FieldPanelHasChanges();
}

void TagTableEditor::CloseWindow() {

  left_out_ = 0;
  model_->SetSongs(SongList());
  // Also clears values which were typed in the field panel and discarded.
  SelectionChanged();
  SaveSettings();
  QDialog::reject();

}

void TagTableEditor::reject() {

  if (save_pending_ > 0 || !CommitCellEditor()) return;

  if (HasUnsavedChanges()) {
    const QMessageBox::StandardButton button = QMessageBox::question(this, tr("Edit tags"), tr("The tag table has unsaved changes. Save them before closing?"), QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    if (button == QMessageBox::Save) {
      SaveAndClose();
      return;
    }
    if (button != QMessageBox::Discard) return;
  }
  CloseWindow();

}

void TagTableEditor::SaveAndClose() {

  // Values which would be dropped when they are applied stay in the field panel, so they can be corrected.
  const QString error = FieldPanelError();
  if (!error.isEmpty()) {
    PlainTextMessageBox::Warning(this, tr("Edit tags"), error);
    return;
  }

  ApplyFieldPanel();
  if (!model_->HasChanges()) {
    CloseWindow();
    return;
  }

  // Saving is asynchronous, SaveFinished() closes the window when everything was saved.
  close_after_save_ = true;
  Save();
  if (save_pending_ > 0) {
    // Nothing can be edited anymore while the window is about to close.
    setEnabled(false);
  }
  else {
    // The saving is already finished, or it was not started because a file can't be renamed.
    close_after_save_ = false;
  }

}

void TagTableEditor::closeEvent(QCloseEvent *e) {

  if (save_pending_ > 0) {
    e->ignore();
    return;
  }
  // The text of a cell which is still being edited is a change too.
  if (!CommitCellEditor()) {
    e->ignore();
    return;
  }
  if (HasUnsavedChanges()) {
    e->ignore();
    reject();
    return;
  }
  QDialog::closeEvent(e);

}
