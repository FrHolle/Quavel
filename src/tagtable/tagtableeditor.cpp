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

#include "sync/tagchangevalues.h"
#include "tagtableeditor.h"

#include <memory>
#include <optional>
#include <algorithm>

#include <QCoreApplication>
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
#include <QCompleter>
#include <QStringListModel>
#include <QStyledItemDelegate>
#include <QStyleOptionViewItem>
#include <QStyle>
#include <QFontMetrics>
#include <QAbstractItemView>
#include <QThread>
#include <QFuture>
#include <QFutureWatcher>
#include <QtConcurrentRun>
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
#include <QTabWidget>
#include <QTabBar>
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
#include <QRegularExpression>

#include "core/settings.h"
#include "widgets/marqueetoolbutton.h"
#include "utilities/imageutils.h"
#include "utilities/mimeutils.h"
#include "utilities/strutils.h"
#include "constants/filefilterconstants.h"
#include "constants/timeconstants.h"
#include "covermanager/albumcoverloaderoptions.h"
#include "covermanager/albumcoverchoicecontroller.h"
#include "covermanager/albumcoverimageresult.h"
#include "covermanager/animatedcoverdialog.h"
#include "covermanager/confirmedcoverfiles.h"
#include "covermanager/currentalbumcoverloader.h"
#include "utilities/coverutils.h"
#include "core/logging.h"
#include "core/iconloader.h"
#include "tagger/taggerclient.h"
#include "tagger/taggerresult.h"
#include "collection/collectionbackend.h"
#include "tagtablemodel.h"
#include "tagmultivalues.h"
#include "tagtablefiltermodel.h"
#include "plaintextmessagebox.h"
#include "tagconverterdialog.h"
#include "tagformatparser.h"
#include "tagcover.h"
#include "tagcoverfiles.h"
#include "tagcovertab.h"
#include "tagfilejob.h"
#include "taglyricspanel.h"
#include "tagmoretab.h"
#include "tagsourcedialog.h"
#include "tagactions.h"
#include "tagactionsdialog.h"
#include "tagexport.h"
#include "tagexporttemplatedialog.h"
#include "tagplaylist.h"
#include "tagtempodialog.h"
#include "core/mimedata.h"
#include "core/networkaccessmanager.h"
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
constexpr int kMaxPlayingTextWidth = 260;
constexpr int kMaxPlayingTextLength = 300;
// The genres are from the tags of any file, a longer text or one with several lines is not a genre to choose.
constexpr int kMaxGenreLength = 100;
constexpr int kMaxGenres = 5000;
constexpr int kGenreEditorCharacters = 28;

QString KeepText() { return QObject::tr("<keep>"); }
QString BlankText() { return QObject::tr("<blank>"); }
QString SameFilenameText() { return TagTableEditor::tr("The same file name can't be set for several files, use the converter Tag - Filename instead."); }

// Returns whether the file can be a cover file: only regular files are read, a named pipe blocks when it's opened, and a device like /dev/zero never ends.
// QFileInfo follows symbolic links, so a link to an image file can be used.
bool IsCoverFileCandidate(const QString &filename) {

  const QFileInfo fileinfo(filename);
  return fileinfo.isFile() && fileinfo.size() > 0 && fileinfo.size() <= TagTableEditor::kMaxCoverFileSize;

}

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

// Returns whether the genre is shown in the list of all genres. The texts with a meaning in the fields can't be chosen as genre.
bool IsGenreToChoose(const QString &genre) {

  if (genre.isEmpty() || genre.length() > kMaxGenreLength || genre == KeepText() || genre == BlankText()) return false;
  return std::all_of(genre.begin(), genre.end(), [](const QChar c) { return c.isPrint(); });

}

// Suggests the genres which have the typed text, without changing it, so a new genre can be entered too.
QCompleter *CreateGenreCompleter(QStringListModel *genres_model, QLineEdit *lineedit) {

  QCompleter *completer = new QCompleter(genres_model, lineedit);
  completer->setCompletionMode(QCompleter::PopupCompletion);
  completer->setFilterMode(Qt::MatchContains);
  completer->setCaseSensitivity(Qt::CaseInsensitive);
  completer->setMaxVisibleItems(12);
  lineedit->setCompleter(completer);
  return completer;

}

// The cells with the genre have a button which shows all genres.
class GenreItemDelegate : public QStyledItemDelegate {
 public:
  explicit GenreItemDelegate(QStringListModel *genres_model, QObject *parent) : QStyledItemDelegate(parent), genres_model_(genres_model) {}

  QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &option, const QModelIndex &idx) const override {
    QWidget *editor = QStyledItemDelegate::createEditor(parent, option, idx);
    if (QLineEdit *lineedit = qobject_cast<QLineEdit*>(editor)) {
      QCompleter *completer = CreateGenreCompleter(genres_model_, lineedit);
      QAction *action = lineedit->addAction(IconLoader::Load(u"go-down"_s), QLineEdit::TrailingPosition);
      action->setToolTip(TagTableEditor::tr("Show all genres"));
      QObject::connect(action, &QAction::triggered, completer, [completer]() {
        completer->setCompletionPrefix(QString());
        completer->complete();
      });
      // The editor grows with its text from its minimum width, which doesn't include the button.
      lineedit->setMinimumWidth(lineedit->minimumWidth() + ButtonWidth(lineedit));
      // While the suggestions are shown they get the keys, the delegate doesn't see Enter then. Also choosing one finishes the cell.
      GenreItemDelegate *delegate = const_cast<GenreItemDelegate*>(this);
      const auto finish = [delegate, lineedit]() {
        // A closed editor is hidden until it's deleted.
        if (lineedit->isHidden()) return;
        Q_EMIT delegate->commitData(lineedit);
        Q_EMIT delegate->closeEditor(lineedit, QAbstractItemDelegate::NoHint);
      };
      QObject::connect(lineedit, &QLineEdit::returnPressed, delegate, [lineedit, completer, finish]() {
        if (completer->popup()->isVisible()) QTimer::singleShot(0, lineedit, finish);
      });
      QObject::connect(completer, qOverload<const QString&>(&QCompleter::activated), lineedit, finish, Qt::QueuedConnection);
    }
    return editor;
  }

  void updateEditorGeometry(QWidget *editor, const QStyleOptionViewItem &option, const QModelIndex &idx) const override {
    QStyledItemDelegate::updateEditorGeometry(editor, option, idx);
    // The column can be too narrow for the text and the button, the suggestions are as wide as the editor.
    const QFontMetrics metrics = editor->fontMetrics();
    const int text_width = metrics.horizontalAdvance(idx.data(Qt::EditRole).toString().left(kMaxGenreLength)) + metrics.averageCharWidth() * 3;
    const QRect viewport_rect = editor->parentWidget()->rect();
    const int width = qMin(qMax(metrics.averageCharWidth() * kGenreEditorCharacters, text_width) + ButtonWidth(editor), viewport_rect.width());
    // Only the visible part of the cell, the column can be scrolled out partly.
    QRect rect = editor->geometry().intersected(viewport_rect);
    if (rect.isEmpty() || rect.width() >= width) return;
    if (editor->isRightToLeft()) rect.setLeft(rect.right() - width + 1);
    else rect.setWidth(width);
    if (rect.right() > viewport_rect.right()) rect.moveRight(viewport_rect.right());
    if (rect.left() < viewport_rect.left()) rect.moveLeft(viewport_rect.left());
    editor->setGeometry(rect);
  }

 private:
  static int ButtonWidth(const QWidget *editor) { return editor->style()->pixelMetric(QStyle::PM_SmallIconSize, nullptr, editor) + 8; }

  QStringListModel *genres_model_;
};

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
      genres_model_(new QStringListModel(this)),
      initial_selection_(false),
      left_out_(0),
      restoring_selection_(false),
      tabs_(new QTabWidget(this)),
      cover_tab_(nullptr),
      lyrics_panel_(nullptr),
      more_tab_(nullptr),
      album_cover_choice_controller_(nullptr),
      label_cover_(new QLabel(this)),
      label_cover_info_(new QLabel(this)),
      label_status_(new QLabel(this)),
      button_playing_(new MarqueeToolButton(this)),
      updating_field_panel_(false),
      updating_checks_(false),
      focus_before_save_(nullptr),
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

  // The shortcut from when the extended tags had their own window.
  QAction *action_extended = new QAction(tr("Extended tags"), this);
  action_extended->setObjectName(u"action_extended_tags"_s);
  action_extended->setShortcut(Qt::ALT | Qt::Key_T);
  QObject::connect(action_extended, &QAction::triggered, this, [this]() { ShowTab(Tab::More); });
  addAction(action_extended);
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
  QAction *action_identify = menu_sources->addAction(IconLoader::Load(u"musicbrainz"_s), tr("Complete tags automatically (fingerprint)..."), this, &TagTableEditor::IdentifySongs);
  action_identify->setObjectName(u"action_identify"_s);
  action_identify->setShortcut(Qt::CTRL | Qt::Key_T);
  action_identify->setIconText(tr("Complete tags"));
  addAction(action_identify);
  action_identify->setToolTip(tr("Sends a fingerprint and the length of each file to AcoustID, and gets the tags from MusicBrainz. The files themselves are not sent."));
  action_identify->setEnabled(network_ != nullptr);
#endif
  QToolButton *button_sources = new QToolButton(this);
  button_sources->setText(tr("Search online"));
  button_sources->setIcon(IconLoader::Load(u"search"_s));
  button_sources->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
  button_sources->setPopupMode(QToolButton::InstantPopup);
  button_sources->setMenu(menu_sources);
#ifdef HAVE_TAGFETCHER
  // Also has its own button, it's needed often.
  toolbar_->addAction(action_identify);
#endif
  QAction *action_button_sources = toolbar_->addWidget(button_sources);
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

  QList<QAction*> compact_actions = QList<QAction*>() << action_save_ << action_undo_ << action_redo_ << action_button_sources;
#ifdef HAVE_TAGFETCHER
  compact_actions << action_identify;
#endif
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
  // Created by Qt without a name.
  if (QToolButton *button_extension = toolbar_->findChild<QToolButton*>(u"qt_toolbar_ext_button"_s)) button_extension->setAccessibleName(tr("More buttons"));

  // Field panel
  QWidget *panel = new QWidget(this);
  // The cover is below the fields, or next to them in the compact view.
  panel_layout_ = new QBoxLayout(QBoxLayout::TopToBottom, panel);
  panel_layout_->setContentsMargins(0, 0, 0, 0);
  QVBoxLayout *panel_layout = new QVBoxLayout;
  QVBoxLayout *cover_layout = new QVBoxLayout;
  QFormLayout *form = new QFormLayout;
  form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
  // The fields which are used less often are in the last tab.
  QWidget *panel_more_fields = new QWidget(this);
  QFormLayout *form_more = new QFormLayout(panel_more_fields);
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
    if (field == "genre"_L1) {
      QCompleter *completer = CreateGenreCompleter(genres_model_, combo->lineEdit());
      // The combo box would replace the text with an item which only has another case, the field is finished here instead.
      QObject::disconnect(combo->lineEdit(), &QLineEdit::returnPressed, combo, nullptr);
      QObject::disconnect(combo->lineEdit(), &QLineEdit::editingFinished, combo, nullptr);
      QObject::connect(completer, qOverload<const QString&>(&QCompleter::activated), this, [this, field]() { FinishField(field, false); }, Qt::QueuedConnection);
      // Enter while the suggestions are shown doesn't get to the event filter.
      QObject::connect(combo->lineEdit(), &QLineEdit::returnPressed, this, [this, field]() { FinishField(field, false); }, Qt::QueuedConnection);
    }
    else if (field != "compilation"_L1) {
      // It would add the rest of the previous value to a shorter one, so "Album A" could not be changed to "Album".
      combo->setCompleter(nullptr);
    }
    // The combo box has the focus, and gives the events to its line edit.
    combo->setProperty(kFieldProperty, field);
    combo->installEventFilter(this);
  }
  panel_layout->addLayout(form);
  label_cover_->setFixedSize(kCoverSize, kCoverSize);
  // The labels show file names and tags, they are never interpreted as rich text.
  label_cover_->setTextFormat(Qt::PlainText);
  label_cover_info_->setTextFormat(Qt::PlainText);
  label_status_->setTextFormat(Qt::PlainText);
  label_cover_->setAlignment(Qt::AlignCenter);
  label_cover_->setWordWrap(true);
  label_cover_->setFrameShape(QFrame::StyledPanel);
  label_cover_->setObjectName(u"label_cover"_s);
  label_cover_->setAcceptDrops(true);
  label_cover_->setContextMenuPolicy(Qt::CustomContextMenu);
  label_cover_->setToolTip(tr("Right click to change the cover, double click to open the tab with the cover, or drop an image here."));
  label_cover_->installEventFilter(this);
  QObject::connect(label_cover_, &QLabel::customContextMenuRequested, this, [this](const QPoint &pos) { ShowCoverMenu(label_cover_->mapToGlobal(pos)); });
  label_cover_info_->setWordWrap(true);
  label_cover_info_->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
  panel_layout->addStretch();
  cover_layout->addWidget(label_cover_, 0, Qt::AlignHCenter);
  cover_layout->addWidget(label_cover_info_);
  cover_layout->addStretch();
  panel_layout_->addLayout(panel_layout);
  panel_layout_->addSpacing(8);
  panel_layout_->addLayout(cover_layout, 1);

  CreateCoverActions();
  cover_tab_ = new TagCoverTab(cover_actions_, this);
  cover_tab_->cover()->setAcceptDrops(true);
  cover_tab_->cover()->setContextMenuPolicy(Qt::CustomContextMenu);
  cover_tab_->cover()->setToolTip(tr("Right click to change the cover, or drop an image here."));
  cover_tab_->cover()->installEventFilter(this);
  QObject::connect(cover_tab_->cover(), &QLabel::customContextMenuRequested, this, [this](const QPoint &pos) { ShowCoverMenu(cover_tab_->cover()->mapToGlobal(pos)); });
  lyrics_panel_ = new TagLyricsPanel(model_, lyrics_providers_, this);
  // The text is applied before saving.
  QObject::connect(lyrics_panel_, &TagLyricsPanel::Typed, this, [this]() { if (save_pending_ == 0) action_save_->setEnabled(true); });
  more_tab_ = new TagMoreTab(model_, panel_more_fields, this);

  // One tab for each part of the files, all of them are saved together.
  tabs_->setObjectName(u"tabs"_s);
  tabs_->setAccessibleName(tr("Edit tags"));
  tabs_->setMinimumWidth(330);
  const auto add_tab = [this](QWidget *widget) {
    QScrollArea *scroll_area = new QScrollArea(this);
    scroll_area->setWidget(widget);
    scroll_area->setWidgetResizable(true);
    scroll_area->setFrameShape(QFrame::NoFrame);
    tabs_->addTab(scroll_area, QString());
  };
  // In the order of the tabs.
  add_tab(panel);
  add_tab(cover_tab_);
  add_tab(lyrics_panel_);
  add_tab(more_tab_);
  UpdateTabTitles(QList<int>());
  // Scrolling the tabs must not change a value, see eventFilter().
  const QList<QComboBox*> tab_combos = tabs_->findChildren<QComboBox*>();
  for (QComboBox *combo : tab_combos) {
    combo->setFocusPolicy(Qt::StrongFocus);
    combo->installEventFilter(this);
  }
  QObject::connect(tabs_, &QTabWidget::currentChanged, this, [this]() {
    CommitTabs();
    UpdateTabs();
  });

  // Table
  proxy_->setSortRole(Qt::EditRole);
  proxy_->setSortCaseSensitivity(Qt::CaseInsensitive);
  table_->setModel(proxy_);
  table_->setItemDelegateForColumn(TagTableModel::Column_Genre, new GenreItemDelegate(genres_model_, this));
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
  splitter->addWidget(tabs_);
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
  button_playing_->setObjectName(u"button_playing"_s);
  button_playing_->setIcon(IconLoader::Load(u"media-playback-start"_s));
  button_playing_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
  button_playing_->setAutoRaise(true);
  button_playing_->hide();
  QObject::connect(button_playing_, &QToolButton::clicked, this, &TagTableEditor::ShowPlayingFile);
  bottom->addWidget(button_playing_);
  button_undo_save_->setObjectName(u"button_undo_save"_s);
  button_undo_save_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
  button_undo_save_->setDefaultAction(action_undo_save_);
  bottom->addWidget(button_undo_save_);
  QPushButton *button_close = new QPushButton(tr("Close"), this);
  QObject::connect(button_close, &QPushButton::clicked, this, &TagTableEditor::reject);
  bottom->addWidget(button_close);
  layout->addLayout(bottom);

  QObject::connect(table_->selectionModel(), &QItemSelectionModel::selectionChanged, this, &TagTableEditor::TableSelectionChanged);
  // When many rows are changed one after the other, the status is updated once at the end.
  QObject::connect(model_, &TagTableModel::dataChanged, this, [this]() { if (save_pending_ == 0 && !updating_rows_) UpdateStatus(); });
  QObject::connect(model_, &TagTableModel::modelReset, this, &TagTableEditor::UpdateStatus);
  // The tabs are not updated while they are hidden, so they still have the previous rows.
  QObject::connect(model_, &TagTableModel::modelReset, this, [this]() {
    lyrics_panel_->CancelSearch();
    lyrics_panel_->SetRows(QList<int>());
    more_tab_->SetRows(QList<int>());
  });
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
  cover_tab_->SetTargets(s.value("cover_embed", true).toBool(), s.value("cover_file", false).toBool());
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
  s.setValue("cover_embed", cover_tab_->embed());
  s.setValue("cover_file", cover_tab_->cover_file());
  if (QSplitter *splitter = findChild<QSplitter*>(u"splitter"_s)) {
    s.setValue("splitter_state", compact_ ? table_splitter_state_ : splitter->saveState());
  }
  s.endGroup();

}

bool TagTableEditor::IsSupported(const Song &song) {
  return song.IsEditable() && song.url().isLocalFile() && !song.has_cue() && !song.is_stream();
}

bool TagTableEditor::SetSongs(const SongList &songs, const std::function<void()> &opened) {

  if (!MaybeSave(tr("\"Edit tags\" has unsaved changes. Save them before opening other files?"), [this, songs, opened]() { SetSongs(SongsWithNewUrls(songs), opened); })) return false;

  SongList supported;
  QList<QMap<QString, QStringList>> properties;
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
    QMap<QString, QStringList> song_properties;
    supported << ReloadTableSong(song, nullptr, &song_properties);
    properties << song_properties;
  }

  folder_.clear();
  left_out_ = left_out;
  ShowSongs(supported, properties);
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

void TagTableEditor::ShowSongs(const SongList &table_songs, const QList<QMap<QString, QStringList>> &properties) {

  field_panel_dirty_.clear();
  field_panel_rows_.clear();
  // The checks were selected for the previous files.
  ShowAllFiles();
  model_->SetSongs(table_songs, properties);
  Q_EMIT EditsDiscarded();
  table_->resizeColumnsToContents();
  for (int column = 0; column < TagTableModel::ColumnCount; ++column) {
    if (table_->columnWidth(column) > 320) table_->setColumnWidth(column, 320);
  }
  // The last saving can only be taken back as long as its files are open.
  QSet<QUrl> urls;
  for (const Song &song : table_songs) urls << song.url();
  if (!std::all_of(undo_save_items_.begin(), undo_save_items_.end(), [&urls](const TagSaveUndo::Item &item) { return urls.contains(item.new_url); })) {
    undo_save_items_.clear();
    undo_save_files_.clear();
  }
  UpdateUndoLastSave();
  ShowViewRow(0);
  initial_selection_ = true;
  LoadCollectionGenres();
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

  if (!MaybeSave(tr("\"Edit tags\" has unsaved changes. Save them before opening other files?"), [this, directory, subdirectories]() { OpenFolder(directory, subdirectories); })) return false;

  QStringList filenames = AudioFilesInFolder(directory, subdirectories, kMaxFolderFiles + 1);
  if (filenames.isEmpty()) {
    label_status_->setText(tr("No audio files in %1").arg(QDir::toNativeSeparators(directory)));
    return false;
  }
  if (filenames.count() > kMaxFolderFiles) {
    filenames.erase(filenames.begin() + kMaxFolderFiles, filenames.end());
    PlainTextMessageBox::Warning(this, tr("Edit tags"), tr("The folder has more than %1 audio files, only the first %1 are opened.").arg(kMaxFolderFiles));
  }
  return ShowFiles(filenames, directory);

}

bool TagTableEditor::OpenFiles(const QStringList &paths, const std::function<void()> &opened) {

  if (!MaybeSave(tr("\"Edit tags\" has unsaved changes. Save them before opening other files?"), [this, paths, opened]() { OpenFiles(paths, opened); })) return false;

  QStringList filenames;
  for (const QString &path : paths) {
    if (QFileInfo(path).isDir()) filenames << AudioFilesInFolder(path, true, kMaxFolderFiles - filenames.count());
    else if (!filenames.contains(path)) filenames << path;
  }
  // The window is also shown when none of them can be edited, it tells why.
  if (opened) opened();
  return ShowFiles(filenames, QString());

}

bool TagTableEditor::ShowFiles(const QStringList &filenames, const QString &directory) {

  QProgressDialog progress(tr("Reading files..."), tr("Cancel"), 0, static_cast<int>(filenames.count()), this);
  progress.setWindowModality(Qt::WindowModal);
  progress.setMinimumDuration(500);

  SongList table_songs;
  QList<QMap<QString, QStringList>> properties;
  for (qsizetype i = 0; i < filenames.count(); ++i) {
    progress.setValue(static_cast<int>(i));
    if (progress.wasCanceled()) return false;
    const QString &filename = filenames.at(i);
    Song song(Song::Source::LocalFile);
    song.set_url(QUrl::fromLocalFile(filename));
    song.set_basefilename(QFileInfo(filename).fileName());
    Song read_song;
    QMap<QString, QStringList> song_properties;
    const Song table_song = ReloadTableSong(song, &read_song, &song_properties);
    // Files which can't be read or written, like a broken file or a format without tags, are left out.
    if (!IsSupported(read_song)) continue;
    table_songs << table_song;
    properties << song_properties;
  }
  progress.setValue(static_cast<int>(filenames.count()));

  if (table_songs.isEmpty()) {
    label_status_->setText(directory.isEmpty() ? tr("The files have no tags which can be edited.") : tr("No audio files with tags in %1").arg(QDir::toNativeSeparators(directory)));
    return false;
  }

  folder_ = directory;
  left_out_ = 0;
  ShowSongs(table_songs, properties);
  Q_EMIT FolderOpened();

  return true;

}

Song TagTableEditor::ReloadSong(const Song &table_song, QMap<QString, QStringList> *properties) const {
  return ReadSong(tagger_client_, table_song, properties);
}

Song TagTableEditor::ReadSong(const SharedPtr<TaggerClient> tagger_client, const Song &table_song, QMap<QString, QStringList> *properties, bool *success) {

  // The song can be from the tag table, with the values of a field joined with the separator.
  Song song(table_song);
  TagMultiValues::Unjoin(&song);
  Song copy(song);
  // The tagger only sets the embedded cover when the file has one, so a removed embedded cover would still be shown.
  copy.set_art_embedded(false);
  const TaggerResult result = tagger_client->ReadFileBlocking(copy.url().toLocalFile(), copy, properties);
  if (success) *success = result.success() && copy.is_valid();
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

Song TagTableEditor::ReloadTableSong(const Song &table_song, Song *song, QMap<QString, QStringList> *song_properties) const {

  QMap<QString, QStringList> properties;
  const Song reloaded = ReloadSong(table_song, &properties);
  if (song) *song = reloaded;
  if (song_properties) *song_properties = properties;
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

  initial_selection_ = false;

  // For the files which were selected before.
  if (save_pending_ == 0) CommitTabs();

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
    ShowField(field);
    field_combos_.value(field)->lineEdit()->selectAll();
    MarkFieldError(field, FieldError(field));
    break;
  }
  PlainTextMessageBox::Warning(this, tr("Edit tags"), error);

}

void TagTableEditor::SelectionChanged() {

  if (updating_checks_) return;

  field_panel_dirty_.clear();
  lyrics_panel_->Discard();
  SongsChanged();

}

void TagTableEditor::SongsChanged() {

  if (updating_checks_) return;

  const QList<int> rows = SelectedRows();
  UpdateFieldPanel(rows);
  UpdateCoverPreview(rows);
  UpdateTabs();
  UpdateTabTitles(rows);
  // The status shows the number of selected files.
  UpdateStatus();

}

void TagTableEditor::SetPlayingSong(const Song &song) {

  playing_url_ = song.is_valid() ? song.url() : QUrl();
  button_playing_->setVisible(song.is_valid());
  if (!song.is_valid()) return;

  // The tags can have any text, the button has one line.
  const QString title = song.PrettyTitleWithArtist().left(kMaxPlayingTextLength).simplified();
  button_playing_->SetMarqueeText(title, kMaxPlayingTextWidth);
  button_playing_->setAccessibleName(tr("Now playing: %1").arg(title));
  button_playing_->setToolTip(Utilities::PlainTextForRichWidget(tr("Now playing: %1").arg(title) + u'\n' + tr("Click to select the file in the table.")));

}

void TagTableEditor::ShowPlayingFile() {

  if (save_pending_ > 0) return;

  // The player still has the previous name of a file which was renamed.
  const QUrl url = renamed_files_.value(playing_url_, playing_url_);
  for (int row = 0; row < model_->rowCount(); ++row) {
    if (model_->entry(row).original.url() != url) continue;
    if (!proxy_->IsRowShown(row)) ShowAllFiles();
    ShowViewRow(proxy_->mapFromSource(model_->index(row, 0)).row());
    table_->scrollTo(table_->currentIndex());
    return;
  }
  label_status_->setText(tr("The current track is not open here."));

}

void TagTableEditor::LoadCollectionGenres() {

  if (!collection_backend_) return;

  QFutureWatcher<QStringList> *watcher = new QFutureWatcher<QStringList>(this);
  QObject::connect(watcher, &QFutureWatcher<QStringList>::finished, this, [this, watcher]() {
    watcher->deleteLater();
    const QStringList genres = watcher->result();
    if (genres == collection_genres_) return;
    collection_genres_ = genres;
    UpdateFieldPanel(field_panel_rows_);
  });
  watcher->setFuture(QtConcurrent::run([collection_backend = collection_backend_]() {
    const QStringList genres = collection_backend->GetAllGenres();
    // The connection to the database is only for this thread.
    if (QThread::currentThread() != collection_backend->thread() && QThread::currentThread() != qApp->thread()) collection_backend->Close();
    return genres;
  }));

}

void TagTableEditor::UpdateGenres() {

  QSet<QString> unique_genres(collection_genres_.begin(), collection_genres_.end());
  for (int row = 0; row < model_->rowCount(); ++row) {
    const QStringList values = TagMultiValues::Split(model_->Value(row, u"genre"_s));
    for (const QString &value : values) unique_genres << value;
  }

  QStringList genres = unique_genres.values();
  genres.removeIf([](const QString &genre) { return !IsGenreToChoose(genre); });
  std::sort(genres.begin(), genres.end(), [](const QString &a, const QString &b) {
    const int result = a.compare(b, Qt::CaseInsensitive);
    return result == 0 ? a < b : result < 0;
  });
  if (genres.count() > kMaxGenres) genres.resize(kMaxGenres);
  if (genres != genres_model_->stringList()) genres_model_->setStringList(genres);

}

void TagTableEditor::UpdateFieldPanel(const QList<int> &rows) {

  UpdateGenres();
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
    if (field == "genre"_L1) {
      // The values of the selected files are first, then all other genres.
      QStringList other_genres = genres_model_->stringList();
      other_genres.removeIf([&unique_values](const QString &genre) { return unique_values.contains(genre); });
      if (!other_genres.isEmpty()) {
        combo->insertSeparator(combo->count());
        combo->addItems(other_genres);
      }
    }
    const QString text = same ? field == "compilation"_L1 ? TagTableModel::DisplayText(field, values.first()) : values.first() : KeepText();
    // The list opens with the current value.
    combo->setCurrentIndex(text.isEmpty() ? combo->findText(BlankText(), Qt::MatchExactly) : combo->findText(text, Qt::MatchExactly));
    combo->setEditText(text);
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

void TagTableEditor::CommitTabs() {

  lyrics_panel_->Commit();
  more_tab_->Commit();

}

bool TagTableEditor::CommitCellEditor() {

  CommitTabs();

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
  QAbstractItemDelegate *delegate = table_->itemDelegateForIndex(table_->currentIndex());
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

void TagTableEditor::ShowField(const QString &field) {

  ShowTab(TagTableModel::AdditionalFields().contains(field) ? Tab::More : Tab::Tags);
  field_combos_.value(field)->setFocus();

}

void TagTableEditor::ShowFieldWithError() {

  const QStringList fields = field_panel_dirty_;
  for (const QString &field : fields) {
    if (FieldError(field).isEmpty()) continue;
    MarkFieldError(field, FieldError(field));
    ShowField(field);
    return;
  }

}

void TagTableEditor::ShowTab(const Tab tab) {
  tabs_->setCurrentIndex(static_cast<int>(tab));
}

void TagTableEditor::ShowSyncedLyrics(const bool synced) {

  ShowTab(Tab::Lyrics);
  lyrics_panel_->ShowSynced(synced);

}

void TagTableEditor::UpdateTabs() {

  // The other tabs are updated when they are shown.
  const QList<int> rows = SelectedRows();
  switch (static_cast<Tab>(tabs_->currentIndex())) {
    case Tab::Tags:
    case Tab::Cover:
      break;
    case Tab::Lyrics:
      lyrics_panel_->SetRows(rows);
      break;
    case Tab::More:
      more_tab_->SetRows(rows);
      break;
  }

}

void TagTableEditor::UpdateTabTitles(const QList<int> &rows) {

  static const QStringList tag_fields = []() {
    QStringList fields = TagTableModel::EditableFields();
    const QStringList additional_fields = TagTableModel::AdditionalFields();
    for (const QString &field : additional_fields) fields.removeAll(field);
    return fields;
  }();

  bool modified[4] = {};
  for (const int row : rows) {
    if (!model_->IsModified(row)) continue;
    const QStringList fields = model_->ModifiedFields(row);
    for (const QString &field : fields) {
      const Tab tab = tag_fields.contains(field) ? Tab::Tags : field == "cover_change"_L1 ? Tab::Cover : TagTableModel::IsLyricsField(field) ? Tab::Lyrics : Tab::More;
      modified[static_cast<int>(tab)] = true;
    }
  }
  const QStringList titles = QStringList() << tr("Tags") << tr("Cover") << tr("Lyrics") << tr("More");
  // The changes in a tab which is not shown are saved too, so they are marked.
  for (int i = 0; i < titles.count(); ++i) {
    tabs_->setTabText(i, modified[i] ? titles.at(i) + u" *"_s : titles.at(i));
    tabs_->setTabToolTip(i, modified[i] ? tr("Has changes which are not saved yet") : QString());
    tabs_->tabBar()->setAccessibleTabName(i, modified[i] ? tr("%1, changed").arg(titles.at(i)) : titles.at(i));
  }

}

TagTableEditor::ShownCover TagTableEditor::CurrentCover(const int row) const {

  const TagTableModel::Entry &e = model_->entry(row);
  const TagCover change = model_->Cover(row);
  ShownCover cover;
  switch (change.action) {
    case TagCover::Action::Set:
      cover.data = change.data;
      cover.source = change.embed && change.cover_file ? tr("New cover, embedded and as cover file when saving") : change.embed ? tr("New cover, embedded when saving") : tr("New cover, saved as cover file when saving");
      break;
    case TagCover::Action::Delete:
      cover.source = tr("The cover and its files are deleted when saving.");
      return cover;
    case TagCover::Action::RemoveEmbedded:
      cover.source = tr("The embedded cover is removed when saving.");
      break;
    case TagCover::Action::Unset:
      cover.source = tr("The cover is unset in the collection when saving.");
      break;
    case TagCover::Action::Reset:
      cover.source = tr("The cover chosen in the collection is reset when saving.");
      break;
    case TagCover::Action::None:
      if (e.original.art_unset()) cover.source = tr("The cover is unset in the collection.");
      break;
  }

  if (cover.data.isEmpty() && change.action != TagCover::Action::RemoveEmbedded && e.original.art_embedded()) {
    tagger_client_->LoadCoverDataBlocking(e.original.url().toLocalFile(), cover.data);
    if (cover.source.isEmpty()) cover.source = tr("Embedded cover");
  }
  if (cover.data.isEmpty()) {
    // The cover file which is shown for the song in the collection.
    const QUrl urls[] = { change.action == TagCover::Action::Reset ? QUrl() : e.original.art_manual(), e.original.art_automatic() };
    for (const QUrl &url : urls) {
      const QString filename = url.toLocalFile();
      if (!url.isLocalFile() || !IsCoverFileCandidate(filename)) continue;
      QFile file(filename);
      if (!file.open(QIODevice::ReadOnly)) continue;
      cover.data = file.read(kMaxCoverFileSize + 1);
      if (cover.data.size() > kMaxCoverFileSize) cover.data.clear();
      if (cover.data.isEmpty()) continue;
      const QString file_source = tr("Cover file: %1").arg(QDir::toNativeSeparators(filename));
      cover.source = cover.source.isEmpty() ? file_source : cover.source + u'\n' + file_source;
      break;
    }
  }
  return cover;

}

void TagTableEditor::UpdateCoverPreview(const QList<int> &rows) {

  UpdateCoverActions(rows);
  if (rows.isEmpty()) {
    label_cover_->clear();
    label_cover_->setAccessibleDescription(QString());
    label_cover_info_->clear();
    cover_tab_->SetCover(QImage(), tr("Select files in the table."), QString());
    return;
  }

  int embedded = 0;
  for (const int row : rows) {
    if (model_->entry(row).current.art_embedded()) ++embedded;
  }

  const ShownCover cover = CurrentCover(rows.first());
  QImage image;
  if (!cover.data.isEmpty()) image.loadFromData(cover.data);
  if (image.isNull()) {
    label_cover_->setPixmap(QPixmap());
    label_cover_->setText(tr("No embedded cover"));
  }
  else {
    label_cover_->setPixmap(QPixmap::fromImage(image.scaled(kCoverSize, kCoverSize, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
  }

  QString info;
  if (!image.isNull()) info = u"%1 x %2"_s.arg(image.width()).arg(image.height());
  QString files_info;
  if (rows.count() > 1) files_info = tr("%1 of %2 selected files have an embedded cover").arg(embedded).arg(rows.count());
  QStringList lines;
  if (!info.isEmpty()) lines << info;
  if (!image.isNull() && model_->IsFieldModified(rows.first(), u"cover_change"_s)) lines << cover.source;
  if (!files_info.isEmpty()) lines << files_info;
  label_cover_info_->setText(lines.join(u'\n'));
  // The cover can't be seen by a screen reader.
  label_cover_->setAccessibleDescription((QStringList() << (image.isNull() ? tr("No embedded cover") : cover.source) << lines).join(u' '));

  if (!image.isNull()) {
    const QString format = ImageUtils::CoverImageFormatFromMimeType(Utilities::MimeTypeFromData(cover.data));
    if (!format.isEmpty()) info += u", "_s + ImageUtils::CoverImageFormatName(format);
    info += u", "_s + Utilities::PrettySize(static_cast<quint64>(cover.data.size()));
  }
  cover_tab_->SetCover(image, tr("No cover"), QStringList({info, cover.source, files_info}).filter(QRegularExpression(u"."_s)).join(u'\n'));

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
    ShowFieldWithError();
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

QList<int> TagTableEditor::RowsForOnlineSearch() const {

  if (!initial_selection_ || compact_) return SelectedOrAllRows();

  // Nothing was selected by the user, so it's for all files which were opened.
  QList<int> rows;
  for (int row = 0; row < model_->rowCount(); ++row) {
    if (proxy_->IsRowShown(row)) rows << row;
  }
  return rows;

}

void TagTableEditor::TagSources() {

  const QList<int> rows = RowsForOnlineSearch();
  if (rows.isEmpty() || !network_ || save_pending_ > 0) return;
  // The search uses the values of the table, and its result is added to the changes.
  if (!ApplyInput()) return;

  TagSourceDialog dialog(&*network_, credentials_manager_ ? &*credentials_manager_ : nullptr, model_, rows, this);
  if (dialog.exec() != QDialog::Accepted) return;

  const QList<TagTableModel::Change> changes = dialog.Changes();

  // The tags and the cover go to the table and are written when saving.
  QString cover_error;
  const QList<TagTableModel::Change> cover_changes = dialog.apply_cover() ? CoverChanges(rows, dialog.cover_data(), dialog.cover_mimetype(), dialog.embed_cover(), dialog.save_cover_file(), &cover_error) : QList<TagTableModel::Change>();
  if (!cover_error.isEmpty()) PlainTextMessageBox::Warning(this, tr("Tag sources"), cover_error);

  model_->ApplyChanges(changes + cover_changes, tr("Tag sources"));
  SelectionChanged();
  if (!changes.isEmpty() || !cover_changes.isEmpty()) {
    label_status_->setText(tr("The tags were applied to the tag table, press Save to write them to the files."));
  }

}

void TagTableEditor::IdentifySongs() {

#ifdef HAVE_TAGFETCHER

  const QList<int> rows = RowsForOnlineSearch();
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

int TagTableEditor::ApplyTagChanges(const QList<TagChangeEdit> &edits) {

  QHash<QUrl, int> rows;
  for (int row = 0; row < model_->rowCount(); ++row) rows.insert(model_->entry(row).original.url(), row);

  int left_out = 0;
  QList<TagTableModel::Change> changes;
  for (const TagChangeEdit &edit : edits) {
    const int row = rows.value(edit.url, -1);
    if (row == -1 || TagChangeValues::FromTableSong(model_->entry(row).original).value(edit.field) != edit.here) {
      ++left_out;
      continue;
    }
    const QMap<QString, QString> fields = TagChangeValues::ToTableFields(edit.field, edit.value);
    for (auto it = fields.constBegin(); it != fields.constEnd(); ++it) {
      if (it.value() == model_->Value(row, it.key())) continue;
      changes << TagTableModel::Change{row, it.key(), it.value()};
      if (it.value().isEmpty() || (edit.field != "lyrics"_L1 && edit.field != "synced_lyrics"_L1)) continue;
      const bool synced = edit.field == "synced_lyrics"_L1;
      changes << TagTableModel::Change{row, synced ? u"synced_lyrics_storage"_s : u"lyrics_storage"_s, QString::number(static_cast<int>(TagLyricsPanel::StorageOrDefault(model_->entry(row).current, synced)))};
    }
  }
  if (!changes.isEmpty()) {
    model_->ApplyChanges(changes, tr("Tag changes of other devices"));
    SelectionChanged();
    label_status_->setText(tr("The tags were applied to the tag table, press Save to write them to the files."));
  }
  return left_out;

}

QList<TagTableModel::Change> TagTableEditor::CoverChanges(const QList<int> &rows, const QByteArray &image_data, const QString &mimetype, const bool embed, const bool cover_file, QString *error) {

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
  if (cover_data.isEmpty()) {
    *error = tr("Could not convert the cover to %1").arg(ImageUtils::CoverImageFormatName(cover_format));
    return QList<TagTableModel::Change>();
  }

  TagCover cover;
  cover.action = TagCover::Action::Set;
  cover.data = cover_data;
  cover.mimetype = ImageUtils::CoverImageFormatMimeType(cover_format);
  cover.embed = embed;
  cover.cover_file = cover_file;
  // The cover is saved as file for the files which can't have an embedded cover.
  TagCover cover_as_file = cover;
  cover_as_file.embed = false;
  cover_as_file.cover_file = true;
  QString key;
  QString key_as_file;
  QList<TagTableModel::Change> changes;
  for (const int row : rows) {
    if (embed && !model_->entry(row).original.save_embedded_cover_supported()) {
      if (key_as_file.isEmpty()) key_as_file = model_->AddCover(cover_as_file);
      changes << TagTableModel::Change{row, u"cover_change"_s, key_as_file};
    }
    else {
      if (key.isEmpty()) key = model_->AddCover(cover);
      changes << TagTableModel::Change{row, u"cover_change"_s, key};
    }
  }
  return changes;

}

void TagTableEditor::StageCover(const QByteArray &image_data, const QString &mimetype) {

  const QList<int> rows = SelectedRows();
  if (rows.isEmpty() || image_data.isEmpty() || save_pending_ > 0 || !CommitCellEditor()) return;

  QString error;
  const QList<TagTableModel::Change> changes = CoverChanges(rows, image_data, mimetype, cover_tab_->embed(), cover_tab_->cover_file(), &error);
  if (!error.isEmpty()) {
    PlainTextMessageBox::Warning(this, tr("Cover"), error);
    return;
  }
  model_->ApplyChanges(changes, tr("Change cover"));
  const bool as_file = cover_tab_->embed() && std::any_of(rows.begin(), rows.end(), [this](const int row) { return !model_->entry(row).original.save_embedded_cover_supported(); });
  label_status_->setText(as_file ? tr("Some files can't have an embedded cover, their cover is saved as file in the album folder. Press Save to write the changes.") : tr("The cover was added to the changes, press Save to write it."));

}

void TagTableEditor::StageCoverAction(const QList<int> &rows, const TagCover &cover, const QString &description) {

  if (rows.isEmpty()) return;
  const QString key = model_->AddCover(cover);
  QList<TagTableModel::Change> changes;
  for (const int row : rows) changes << TagTableModel::Change{row, u"cover_change"_s, key};
  model_->ApplyChanges(changes, description);

}

bool TagTableEditor::eventFilter(QObject *o, QEvent *e) {

  // cover_tab_ is created after the first event filter is installed.
  if (o == label_cover_ || (cover_tab_ && o == cover_tab_->cover())) {
    switch (e->type()) {
      case QEvent::MouseButtonDblClick:
        if (static_cast<QMouseEvent*>(e)->button() == Qt::LeftButton) {
          if (o == label_cover_) ShowTab(Tab::Cover);
          else ShowCover();
          return true;
        }
        break;
      case QEvent::DragEnter:{
        QDragEnterEvent *drag_enter_event = static_cast<QDragEnterEvent*>(e);
        // The image is only read and decoded when it's dropped.
        if (!SelectedRows().isEmpty() && save_pending_ == 0 && MimeDataHasCover(drag_enter_event->mimeData())) {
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
          StageCover(image_data, mimetype);
          return true;
        }
        break;
      }
      default:
        break;
    }
  }

  // The tab is scrolled instead, the combo box would choose another value, like the one which clears the field.
  if (e->type() == QEvent::Wheel && qobject_cast<QComboBox*>(o)) {
    e->ignore();
    return true;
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
        // The combo box would apply the next value right away, also the one which clears the field, so the list is shown to choose from.
        switch (static_cast<QKeyEvent*>(e)->key()) {
          case Qt::Key_Up:
          case Qt::Key_Down:
          case Qt::Key_PageUp:
          case Qt::Key_PageDown:
            field_combos_.value(field)->showPopup();
            return true;
          default:
            break;
        }
        break;
      default:
        break;
    }
  }

  return QDialog::eventFilter(o, e);

}

void TagTableEditor::CreateCoverActions() {

  const auto create = [this](const QString &icon, const QString &text, const QString &name, void (TagTableEditor::*slot)()) {
    QAction *action = new QAction(icon.isEmpty() ? QIcon() : IconLoader::Load(icon), text, this);
    action->setObjectName(name);
    QObject::connect(action, &QAction::triggered, this, slot);
    return action;
  };
  action_load_cover_ = create(u"document-open"_s, tr("Load cover from file..."), u"action_load_cover"_s, &TagTableEditor::LoadCoverFromFile);
  action_load_cover_url_ = create(u"download"_s, tr("Load cover from URL..."), u"action_load_cover_url"_s, &TagTableEditor::LoadCoverFromURL);
  action_search_cover_ = create(u"search"_s, tr("Search cover online..."), u"action_search_cover"_s, &TagTableEditor::SearchCover);
  action_paste_cover_ = create(QString(), tr("Paste cover"), u"action_paste_cover"_s, &TagTableEditor::PasteCover);
  action_copy_cover_ = create(u"edit-copy"_s, tr("Copy cover"), u"action_copy_cover"_s, &TagTableEditor::CopyCover);
  action_save_cover_ = create(u"document-save"_s, tr("Save cover to file..."), u"action_save_cover"_s, &TagTableEditor::SaveCoverToFile);
  action_show_cover_ = create(u"zoom-in"_s, tr("Show in full size"), u"action_show_cover"_s, &TagTableEditor::ShowCover);
  action_remove_cover_ = create(u"list-remove"_s, tr("Remove embedded cover"), u"action_remove_cover"_s, &TagTableEditor::RemoveCover);
  action_unset_cover_ = create(u"list-remove"_s, tr("Unset cover"), u"action_unset_cover"_s, &TagTableEditor::UnsetCover);
  action_reset_cover_ = create(u"edit-undo"_s, tr("Reset cover"), u"action_reset_cover"_s, &TagTableEditor::ResetCover);
  action_delete_cover_ = create(u"edit-delete"_s, tr("Delete cover files..."), u"action_delete_cover"_s, &TagTableEditor::DeleteCover);
  action_remove_cover_->setToolTip(tr("Removes the cover from the files, cover files in the album folders are kept."));
  action_unset_cover_->setToolTip(tr("Shows no cover for the songs in the collection, the files are not changed."));
  action_reset_cover_->setToolTip(tr("Forgets the cover which was chosen or unset in the collection, the cover of the files is shown again."));
  action_delete_cover_->setToolTip(tr("Removes the embedded cover and deletes the cover files of the songs."));
  cover_actions_ = QList<QAction*>() << action_load_cover_ << action_load_cover_url_ << action_search_cover_ << action_paste_cover_ << nullptr
                                     << action_copy_cover_ << action_save_cover_ << action_show_cover_ << nullptr
                                     << action_remove_cover_ << action_delete_cover_ << action_unset_cover_ << action_reset_cover_;
  QObject::connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, [this]() {
    if (isVisible()) UpdateCoverActions(SelectedRows());
  });

}

void TagTableEditor::UpdateCoverActions(const QList<int> &rows) {

  bool embedded = false;
  bool can_unset = false;
  bool can_reset = false;
  bool has_files = false;
  bool has_cover = false;
  for (const int row : rows) {
    const TagTableModel::Entry &e = model_->entry(row);
    const TagCover::Action action = model_->Cover(row).action;
    if (e.current.art_embedded()) embedded = true;
    if (e.original.is_local_collection_song()) {
      if (!e.original.art_unset() && action != TagCover::Action::Unset) can_unset = true;
      if ((e.original.art_unset() || !e.original.art_manual().isEmpty()) && action != TagCover::Action::Reset) can_reset = true;
    }
    if (action != TagCover::Action::Delete && (e.original.art_manual().isLocalFile() || e.original.art_automatic().isLocalFile())) has_files = true;
  }
  if (!rows.isEmpty()) {
    const TagTableModel::Entry &e = model_->entry(rows.first());
    const TagCover::Action action = model_->Cover(rows.first()).action;
    has_cover = action != TagCover::Action::Delete && (action == TagCover::Action::Set || e.current.art_embedded() || e.original.art_manual().isLocalFile() || e.original.art_automatic().isLocalFile());
  }
  const bool can_change = !rows.isEmpty() && save_pending_ == 0;
  action_load_cover_->setEnabled(can_change);
  action_load_cover_url_->setEnabled(can_change && network_);
  action_search_cover_->setEnabled(can_change && network_);
  action_paste_cover_->setEnabled(can_change && MimeDataHasCover(QGuiApplication::clipboard()->mimeData()));
  action_copy_cover_->setEnabled(has_cover);
  action_save_cover_->setEnabled(has_cover);
  action_show_cover_->setEnabled(has_cover);
  action_remove_cover_->setEnabled(can_change && embedded);
  action_unset_cover_->setEnabled(can_change && can_unset);
  action_reset_cover_->setEnabled(can_change && can_reset);
  action_delete_cover_->setEnabled(can_change && has_files);

}

void TagTableEditor::ShowCoverMenu(const QPoint &global_pos) {

  UpdateCoverActions(SelectedRows());
  QMenu menu(this);
  menu.setToolTipsVisible(true);
  for (QAction *action : std::as_const(cover_actions_)) {
    if (action) menu.addAction(action);
    else menu.addSeparator();
  }
  menu.exec(global_pos);

}

AlbumCoverChoiceController *TagTableEditor::CoverChoiceController() {

  if (!album_cover_choice_controller_) {
    album_cover_choice_controller_ = new AlbumCoverChoiceController(this);
    // It has no widgets itself, only dialogs.
    album_cover_choice_controller_->hide();
    if (network_ && cover_providers_ && albumcover_loader_) {
      album_cover_choice_controller_->Init(network_, tagger_client_, collection_backend_, albumcover_loader_, current_albumcover_loader_, cover_providers_, streaming_services_);
    }
    QObject::connect(album_cover_choice_controller_, &AlbumCoverChoiceController::Error, this, &TagTableEditor::Error);
  }
  return album_cover_choice_controller_;

}

void TagTableEditor::StageCoverResult(const QList<int> &rows, const AlbumCoverImageResult &result) {

  // Other files can be selected since the dialog was opened.
  if (!result.is_valid() || rows != SelectedRows()) return;
  if (!result.image_data.isEmpty()) {
    StageCover(result.image_data, result.mime_type.isEmpty() ? Utilities::MimeTypeFromData(result.image_data) : result.mime_type);
    return;
  }
  // An image without its data is encoded without loss, it's converted to the format from the settings.
  QByteArray image_data;
  QBuffer buffer(&image_data);
  if (buffer.open(QIODevice::WriteOnly) && result.image.save(&buffer, "PNG")) StageCover(image_data, u"image/png"_s);

}

void TagTableEditor::LoadCoverFromURL() {

  const QList<int> rows = SelectedRows();
  if (rows.isEmpty() || !network_ || save_pending_ > 0) return;
  if (!CoverChoiceController()) return;
  StageCoverResult(rows, album_cover_choice_controller_->LoadImageFromURL());

}

void TagTableEditor::SearchCover() {

  const QList<int> rows = SelectedRows();
  if (rows.isEmpty() || !network_ || save_pending_ > 0 || !ApplyInput()) return;
  if (!cover_providers_ || !albumcover_loader_) return;
  // The search uses the values of the table, also when they are not saved yet.
  Song song = model_->entry(rows.first()).current;
  if (song.effective_albumartist().isEmpty() || song.album().isEmpty()) {
    PlainTextMessageBox::Information(this, tr("Cover"), tr("The search needs the artist and the album of the first selected file."));
    return;
  }
  StageCoverResult(rows, CoverChoiceController()->SearchForImage(song));

}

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

void TagTableEditor::LoadCoverFromFile() {

  const QList<int> rows = SelectedRows();
  if (rows.isEmpty()) return;

  const QString directory = QFileInfo(model_->entry(rows.first()).current.url().toLocalFile()).path();
  const QString filename = QFileDialog::getOpenFileName(this, tr("Load cover from file"), directory, QCoreApplication::translate("FileFilter", kLoadImageFileFilter) + u";;"_s + QCoreApplication::translate("FileFilter", kAllFilesFilterSpec));
  if (filename.isEmpty()) return;

  // Like a dropped file, only a regular file up to the size limit is read, a named pipe or a device like /dev/zero would block or never end.
  if (!IsCoverFileCandidate(filename)) {
    PlainTextMessageBox::Warning(this, tr("Cover"), tr("%1 is not an image file which can be used, it must be a regular file of at most %2 MB.").arg(filename, QString::number(kMaxCoverFileSize / (1024 * 1024))));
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

  StageCover(image_data, Utilities::MimeTypeFromData(image_data));

}

void TagTableEditor::PasteCover() {

  QString mimetype;
  const QByteArray image_data = CoverDataFromMimeData(QGuiApplication::clipboard()->mimeData(), &mimetype);
  if (image_data.isEmpty()) return;
  StageCover(image_data, mimetype);

}

void TagTableEditor::CopyCover() {

  const QList<int> rows = SelectedRows();
  if (rows.isEmpty()) return;

  const QImage image = QImage::fromData(CurrentCover(rows.first()).data);
  if (!image.isNull()) QGuiApplication::clipboard()->setImage(image);

}

void TagTableEditor::ShowCover() {

  const QList<int> rows = SelectedRows();
  if (rows.isEmpty()) return;

  const QImage image = QImage::fromData(CurrentCover(rows.first()).data);
  if (!image.isNull()) CoverChoiceController()->ShowCover(model_->entry(rows.first()).current, image);

}

void TagTableEditor::SaveCoverToFile() {

  const QList<int> rows = SelectedRows();
  if (rows.isEmpty()) return;

  const QByteArray image_data = CurrentCover(rows.first()).data;
  if (image_data.isEmpty()) return;

  // The cover is saved as it is, in its own format.
  const QString format = ImageUtils::CoverImageFormatFromMimeType(Utilities::MimeTypeFromData(image_data));
  const QString extension = format.isEmpty() ? u"jpg"_s : format;
  const QString initial_filename = QFileInfo(model_->entry(rows.first()).original.url().toLocalFile()).dir().filePath(u"cover."_s + extension);
  const QString filename = QFileDialog::getSaveFileName(this, tr("Save cover to file"), initial_filename, QCoreApplication::translate("FileFilter", kSaveImageFileFilter) + u";;"_s + QCoreApplication::translate("FileFilter", kAllFilesFilterSpec));
  if (filename.isEmpty()) return;

  QSaveFile file(filename);
  if (!file.open(QIODevice::WriteOnly) || file.write(image_data) != image_data.size() || !file.commit()) {
    PlainTextMessageBox::Warning(this, tr("Cover"), tr("Could not save the cover to %1").arg(filename));
  }

}

void TagTableEditor::RemoveCover() {

  if (save_pending_ > 0 || !CommitCellEditor()) return;

  TagCover cover;
  cover.action = TagCover::Action::RemoveEmbedded;
  const QString key = model_->AddCover(cover);
  QList<TagTableModel::Change> changes;
  const QList<int> rows = SelectedRows();
  for (const int row : rows) {
    if (!model_->entry(row).current.art_embedded()) continue;
    // A new cover for a file without one is only forgotten.
    changes << TagTableModel::Change{row, u"cover_change"_s, model_->entry(row).original.art_embedded() ? key : QString()};
  }
  model_->ApplyChanges(changes, tr("Remove embedded cover"));

}

void TagTableEditor::UnsetCover() {

  if (save_pending_ > 0 || !CommitCellEditor()) return;

  QList<int> rows;
  const QList<int> selected_rows = SelectedRows();
  for (const int row : selected_rows) {
    const Song &song = model_->entry(row).original;
    if (song.is_local_collection_song() && !song.art_unset()) rows << row;
  }
  TagCover cover;
  cover.action = TagCover::Action::Unset;
  StageCoverAction(rows, cover, tr("Unset cover"));

}

void TagTableEditor::ResetCover() {

  if (save_pending_ > 0 || !CommitCellEditor()) return;

  QList<int> rows;
  const QList<int> selected_rows = SelectedRows();
  for (const int row : selected_rows) {
    const Song &song = model_->entry(row).original;
    if (song.is_local_collection_song() && (song.art_unset() || !song.art_manual().isEmpty())) rows << row;
  }
  TagCover cover;
  cover.action = TagCover::Action::Reset;
  StageCoverAction(rows, cover, tr("Reset cover"));

}

void TagTableEditor::DeleteCover() {

  if (save_pending_ > 0 || !CommitCellEditor()) return;

  QList<int> rows;
  SongList songs;
  const QList<int> selected_rows = SelectedRows();
  for (const int row : selected_rows) {
    const Song &song = model_->entry(row).original;
    if (!song.art_embedded() && !song.art_manual().isLocalFile() && !song.art_automatic().isLocalFile()) continue;
    rows << row;
    songs << song;
  }
  if (rows.isEmpty()) return;

  // The files are deleted when saving, but only the ones confirmed here, and when they are still the same.
  const std::optional<ConfirmedCoverFiles> confirmed_files = CoverChoiceController()->ConfirmDeleteCover(songs);
  // Other files can be open or selected now.
  if (!confirmed_files.has_value() || SelectedRows() != selected_rows || model_->entry(rows.first()).original.url() != songs.first().url()) return;
  TagCover cover;
  cover.action = TagCover::Action::Delete;
  cover.confirmed_files = *confirmed_files;
  StageCoverAction(rows, cover, tr("Delete cover files"));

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
  if (!MaybeSave(tr("\"Edit tags\" has unsaved changes. Save them before creating the playlist?"), [this]() { CreatePlaylist(); })) return;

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


void TagTableEditor::ReloadRows(const QList<int> &rows) {

  updating_rows_ = true;
  for (const int row : rows) {
    QMap<QString, QStringList> properties;
    const Song song = ReloadTableSong(model_->entry(row).original, nullptr, &properties);
    model_->ResetRow(row, song, properties);
  }
  updating_rows_ = false;
  model_->undo_stack()->clear();
  SelectionChanged();
  UpdateStatus();

}

SongList TagTableEditor::RefreshRows(const QList<int> &rows, const SongList &base_songs, const bool mark_changed) {

  SongList songs;
  SongList table_songs;
  QList<QMap<QString, QStringList>> properties;
  for (qsizetype i = 0; i < rows.count(); ++i) {
    Song song;
    QMap<QString, QStringList> song_properties;
    table_songs << ReloadTableSong(i < base_songs.count() ? base_songs.at(i) : model_->entry(rows.at(i)).original, &song, &song_properties);
    properties << song_properties;
    songs << song;
  }
  model_->RefreshRows(rows, table_songs, mark_changed, properties);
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
  saving_undo_files_.clear();
  saved_without_undo_ = 0;
  saved_unsupported_.clear();
  saved_hidden_by_files_.clear();
  saved_old_urls_.clear();
  saved_songs_.clear();
  saved_rated_files_.clear();
  saved_cover_files_.clear();
  saved_statistics_files_.clear();
  saved_collection_songs_.clear();

  // Everything which would fail or needs an answer is checked first, before anything is written.
  if (!CheckNewFilenames() || !CheckSyncedLyrics()) return;

  QStringList tag_fields = TagTableModel::EditableFields();
  tag_fields.removeAll(u"filename"_s);

  struct SaveItem {
    int row;
    TagSaveJob::Changes changes;
  };
  QList<SaveItem> items;
  for (int row = 0; row < model_->rowCount(); ++row) {
    if (!model_->IsModified(row)) continue;
    const TagTableModel::Entry &e = model_->entry(row);
    TagSaveJob::Changes changes;
    changes.original = e.original;
    changes.current = e.current;
    for (const QString &field : std::as_const(tag_fields)) {
      if (model_->IsFieldModified(row, field)) changes.fields << field;
    }
    changes.extended = model_->ExtendedChanges(row);
    changes.id3v2_version = model_->Value(row, u"id3v2_version"_s).toInt();
    changes.reset_statistics = model_->IsFieldModified(row, u"statistics_reset"_s);
    changes.cover = model_->Cover(row);
    changes.lyrics = model_->IsFieldModified(row, u"lyrics_text"_s) || model_->IsFieldModified(row, u"lyrics_storage"_s);
    changes.synced_lyrics = model_->IsFieldModified(row, u"synced_lyrics_text"_s) || model_->IsFieldModified(row, u"synced_lyrics_storage"_s);
    changes.new_basename = e.new_basename;
    items << SaveItem{row, changes};
  }

  // An animated cover can lose its animation when it's embedded, these files get the cover file in the album folder instead when the user chose that.
  QHash<const char*, bool> animation_lost;
  std::optional<AnimatedCoverDialog::Answer> animated_answer;
  SharedPtr<TagCoverFiles> cover_files = make_shared<TagCoverFiles>();
  for (SaveItem &item : items) {
    TagCover &cover = item.changes.cover;
    if (cover.action != TagCover::Action::Set) continue;
    if (cover.embed && AnimatedCoverDialog::SongLosesAnimation(item.changes.original)) {
      const char *key = cover.data.constData();
      if (!animation_lost.contains(key)) animation_lost.insert(key, ImageUtils::AnimationLostInMP4(cover.data));
      if (animation_lost.value(key)) {
        if (!animated_answer) animated_answer = AnimatedCoverDialog::Ask(this);
        if (*animated_answer == AnimatedCoverDialog::Answer::Cancel) return;
        if (*animated_answer == AnimatedCoverDialog::Answer::File) {
          cover.embed = false;
          cover.cover_file = true;
          // Instead of an embedded cover which is already in the file.
          item.changes.cover_file_first = true;
        }
      }
    }
    if (!cover.cover_file) continue;
    item.changes.cover_filename = QFileInfo(item.changes.original.url().toLocalFile()).dir().filePath(u"cover."_s + ImageUtils::CoverImageFormatFromMimeType(cover.mimetype));
    if (!cover_files->Plan(item.changes.cover_filename, cover.data)) {
      PlainTextMessageBox::Warning(this, tr("Cover"), tr("Different covers would be saved to the same file %1. Embed the covers in the files instead, or use one cover for all files of the folder.").arg(item.changes.cover_filename));
      return;
    }
  }
  const QStringList existing_filenames = cover_files->ExistingFiles();
  if (!existing_filenames.isEmpty()) {
    QStringList names;
    for (const QString &filename : existing_filenames) {
      // The file a link points to is the one which is replaced.
      const QFileInfo fileinfo(filename);
      names << (fileinfo.isSymLink() ? tr("%1 (a link to %2)").arg(filename, fileinfo.symLinkTarget()) : filename);
    }
    const QString question = tr("These cover files exist already. Replace them with the new cover?") + u"\n\n"_s + names.join(u"\n"_s);
    if (PlainTextMessageBox::Question(this, tr("Cover"), question, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) cover_files->Keep(existing_filenames);
  }

  // The rows are set again when their files are saved.
  lyrics_panel_->CancelSearch();
  cover_files_ = cover_files;
  save_pending_ = static_cast<int>(items.count());
  SetEditingEnabled(false);
  UpdateStatus();
  UpdateUndoLastSave();

  for (const SaveItem &item : std::as_const(items)) {
    TagSaveJob *job = new TagSaveJob(tagger_client_, item.changes, cover_files_, this);
    QObject::connect(job, &TagSaveJob::Finished, this, [this, job, row = item.row]() {
      job->deleteLater();
      SaveJobFinished(row, job);
    });
    job->Start();
  }

}

bool TagTableEditor::CheckNewFilenames() {

  QSet<QString> new_paths;
  for (int row = 0; row < model_->rowCount(); ++row) {
    const TagTableModel::Entry &e = model_->entry(row);
    if (e.new_basename.isEmpty()) continue;
    const QFileInfo fileinfo(e.original.url().toLocalFile());
    const QString new_path = fileinfo.dir().filePath(e.new_basename + u'.' + fileinfo.suffix());
    // A file is only renamed within its directory.
    if (QFileInfo(new_path).absolutePath() != fileinfo.absolutePath()) {
      PlainTextMessageBox::Warning(this, tr("Edit tags"), tr("The file %1 can't be renamed to %2, the name is not valid.").arg(fileinfo.fileName(), e.new_basename));
      return false;
    }
    // A link to a file which doesn't exist is a file too, renaming to it would write to where it points to.
    const QFileInfo new_fileinfo(new_path);
    if (((new_fileinfo.exists() || new_fileinfo.isSymLink()) && new_fileinfo.canonicalFilePath() != fileinfo.canonicalFilePath()) || new_paths.contains(new_path)) {
      PlainTextMessageBox::Warning(this, tr("Edit tags"), tr("The file %1 can't be renamed to %2, the file exists already.").arg(fileinfo.fileName(), QFileInfo(new_path).fileName()));
      return false;
    }
    new_paths << new_path;
  }
  return true;

}

bool TagTableEditor::CheckSyncedLyrics() {

  for (int row = 0; row < model_->rowCount(); ++row) {
    if (!model_->IsFieldModified(row, u"synced_lyrics_text"_s) || TagLyricsPanel::IsValidSyncedLyrics(model_->entry(row).current.synced_lyrics())) continue;
    PlainTextMessageBox::Warning(this, tr("Edit tags"), tr("The synced lyrics of %1 are not valid, each line needs its time like [01:23.45].").arg(QFileInfo(model_->entry(row).original.url().toLocalFile()).fileName()));
    // The lyrics are shown, so they can be corrected.
    if (!proxy_->IsRowShown(row)) ShowAllFiles();
    SelectRows(QList<int>() << row);
    ShowSyncedLyrics(true);
    return false;
  }
  return true;

}

void TagTableEditor::SetEditingEnabled(const bool enabled) {

  QWidget *widgets[] = { table_, cover_tab_, lyrics_panel_, more_tab_ };
  if (!enabled) {
    // A disabled widget loses the focus, it gets it again after saving.
    focus_before_save_ = focusWidget();
    if (std::none_of(std::begin(widgets), std::end(widgets), [this](const QWidget *widget) { return focus_before_save_ && (focus_before_save_ == widget || widget->isAncestorOf(focus_before_save_)); })) focus_before_save_ = nullptr;
  }
  for (QWidget *widget : widgets) widget->setEnabled(enabled);
  if (enabled && focus_before_save_) {
    if (focus_before_save_->isVisible()) focus_before_save_->setFocus();
    focus_before_save_ = nullptr;
  }

}

void TagTableEditor::SaveJobFinished(const int row, const TagSaveJob *job) {

  save_errors_ << job->errors();
  const QUrl old_url = model_->entry(row).original.url();
  if (job->saved() || job->failed_fields().isEmpty()) {
    const bool cover_embedded = job->undo_item().cover_changed && model_->Cover(row).action == TagCover::Action::Set;
    const bool cover_changed = job->undo_item().cover_changed || job->undo_item().art_changed || (model_->Cover(row).action != TagCover::Action::None && !job->failed_fields().contains(u"cover_change"_s));
    const bool rated = model_->IsFieldModified(row, u"rating"_s) && !job->failed_fields().contains(u"rating"_s);
    const bool statistics_reset = model_->IsFieldModified(row, u"statistics_reset"_s) && !job->failed_fields().contains(u"statistics_reset"_s);
    Song song = job->song();
    QMap<QString, QStringList> properties;
    const Song table_song = ReloadTableSong(song, &song, &properties);
    // Only what could not be saved is still a change.
    model_->ResetRow(row, table_song, properties, job->failed_fields());
    if (job->hide_embedded_cover()) song.set_art_embedded(false);
    if (job->saved()) {
      TagSaveUndo::Item undo_item = job->undo_item();
      undo_item.length_nanosec = song.length_nanosec();
      undo_item.samplerate = song.samplerate();
      TagSaveUndo::SetFileState(&undo_item);
      if (!undo_item.empty()) saving_undo_items_ << undo_item;
      if (job->tags_without_undo()) ++saved_without_undo_;
      for (const QString &key : job->unsupported_keys()) saved_unsupported_ << key;
      if (rated) saved_rated_files_ << old_url;
      if (statistics_reset) saved_statistics_files_ << old_url;
      if (job->undo_item().art_changed) saved_cover_files_ << old_url;
      if (cover_changed) CoverSaved(old_url, song);
      saved_old_urls_ << old_url;
      saved_songs_ << song;
      if (song.is_local_collection_song()) {
        saved_collection_songs_ << song;
        // A cover file in the album folder can't be replaced, so it's shown in its place when it comes first in the cover settings.
        if (cover_embedded && AlbumCoverLoaderOptions::CoverShownInstead(AlbumCoverLoaderOptions::LoadTypes(), song, AlbumCoverLoaderOptions::Type::Embedded) == AlbumCoverLoaderOptions::Type::Automatic) {
          const QString filename = song.art_automatic().toLocalFile();
          if (!saved_hidden_by_files_.contains(filename)) saved_hidden_by_files_ << filename;
        }
      }
    }
  }
  --save_pending_;
  if (save_pending_ <= 0) SaveFinished();

}

void TagTableEditor::CoverSaved(const QUrl &old_url, const Song &song) {

  // The cover of the current song is shown again.
  if (current_albumcover_loader_ && current_albumcover_loader_->last_song().url() == old_url) current_albumcover_loader_->LoadAlbumCover(song);

}

void TagTableEditor::UpdateDeletedCoverFiles(const QSet<QString> &filenames) {

  if (filenames.isEmpty()) return;

  // The other open files can use the same cover file.
  QList<int> rows;
  SongList base_songs;
  for (int row = 0; row < model_->rowCount(); ++row) {
    const Song &original = model_->entry(row).original;
    if (saved_songs_.end() != std::find_if(saved_songs_.begin(), saved_songs_.end(), [&original](const Song &song) { return song.url() == original.url(); })) continue;
    Song song(original);
    if (filenames.contains(song.art_manual().toLocalFile())) song.clear_art_manual();
    if (filenames.contains(song.art_automatic().toLocalFile())) song.clear_art_automatic();
    const TagSaveUndo::Art art_before(original);
    const TagSaveUndo::Art art_after(song);
    if (art_before == art_after) continue;
    TagSaveUndo::Item undo_item;
    undo_item.old_url = original.url();
    undo_item.new_url = original.url();
    undo_item.length_nanosec = original.length_nanosec();
    undo_item.samplerate = original.samplerate();
    undo_item.art_changed = true;
    undo_item.art_before = art_before;
    undo_item.art_after = art_after;
    TagSaveUndo::SetFileState(&undo_item);
    saving_undo_items_ << undo_item;
    rows << row;
    base_songs << song;
  }
  if (rows.isEmpty()) return;
  const SongList songs = RefreshRows(rows, base_songs, false);
  for (const Song &song : songs) {
    saved_old_urls_ << song.url();
    saved_songs_ << song;
    saved_cover_files_ << song.url();
    if (song.is_local_collection_song()) saved_collection_songs_ << song;
    CoverSaved(song.url(), song);
  }

}

void TagTableEditor::SaveFinished() {

  const int saved_files = static_cast<int>(saved_songs_.count());
  UpdateDeletedCoverFiles(cover_files_->deleted_files());
  saving_undo_files_ = cover_files_->undo_files();
  const int covers_without_undo = cover_files_->without_undo();
  cover_files_.reset();

  // Reset before a warning is shown, so only the saving started when closing closes the window.
  const bool close_window = close_after_save_ && save_errors_.isEmpty();
  close_after_save_ = false;
  std::function<void()> continue_action;
  std::swap(continue_action, after_save_);
  if (!save_errors_.isEmpty()) continue_action = nullptr;
  save_pending_ = 0;
  setEnabled(true);
  SetEditingEnabled(true);

  if (!saved_collection_songs_.isEmpty() && collection_backend_) {
    collection_backend_->AddOrUpdateSongsAsync(saved_collection_songs_);
  }
  if (!saved_songs_.isEmpty()) {
    Q_EMIT SongsSaved(saved_old_urls_, saved_songs_, saved_rated_files_, saved_cover_files_, saved_statistics_files_);
    Q_EMIT TagsSaved(saved_old_urls_, saved_songs_, false);
  }

  // Everything was saved, these are only shown.
  QStringList messages = save_errors_;
  if (!saved_unsupported_.isEmpty()) {
    QStringList keys = saved_unsupported_.values();
    keys.sort();
    messages << tr("These fields are not supported by the tag format of some files and were not saved: %1").arg(keys.join(u", "_s));
  }
  if (!saved_hidden_by_files_.isEmpty()) {
    messages << tr("The cover was embedded, but these cover files in the album folder are shown before embedded covers, the order of the covers is set in the cover settings:") + u"\n"_s + saved_hidden_by_files_.join(u"\n"_s);
  }

  // The rows which failed keep their changes, the undo history refers to the saved rows too, so it's cleared.
  if (save_errors_.isEmpty()) {
    model_->undo_stack()->clear();
  }
  else {
    model_->undo_stack()->setClean();
  }
  if (!messages.isEmpty()) PlainTextMessageBox::Warning(this, tr("Edit tags"), messages.join(u"\n"_s));

  renamed_files_.clear();
  for (qsizetype i = 0; i < saved_songs_.count(); ++i) {
    if (saved_songs_.at(i).url() != saved_old_urls_.at(i)) renamed_files_.insert(saved_old_urls_.at(i), saved_songs_.at(i).url());
  }

  // Only the last saving can be taken back, also when it's one which can't be taken back.
  if (saved_files > 0) {
    undo_save_items_ = saving_undo_items_;
    undo_save_files_ = saving_undo_files_;
  }
  saving_undo_items_.clear();
  saving_undo_files_.clear();

  saved_old_urls_.clear();
  saved_songs_.clear();
  saved_rated_files_.clear();
  saved_cover_files_.clear();
  saved_statistics_files_.clear();
  saved_collection_songs_.clear();

  SongsChanged();
  FinishFieldsWithoutFocus();
  UpdateUndoLastSave();
  if (saved_files > 0) {
    QString status = tr("%n file(s) saved.", "", saved_files);
    if (saved_without_undo_ > 0) status += u' ' + tr("The tags of %n file(s) can't be taken back, not with this file format.", "", saved_without_undo_);
    if (covers_without_undo > 0) status += u' ' + tr("%n cover(s) can't be taken back, there are too many or they are too large.", "", covers_without_undo);
    label_status_->setText(status);
  }

  if (close_window && !HasUnsavedChanges()) CloseWindow();

  // From the event loop, the action can open a dialog, and this is called while the reply of the tagger is handled.
  if (continue_action) QTimer::singleShot(0, this, continue_action);

}

QString TagTableEditor::UndoLastSaveToolTip() {
  return tr("Writes the previous tags to the files again and gives them their previous names. Covers, cover files and lyrics are taken back too. What was changed by something else since is kept.");
}

void TagTableEditor::UpdateUndoLastSave() {

  const bool available = !undo_save_items_.isEmpty() || !undo_save_files_.isEmpty();
  action_undo_save_->setEnabled(available && save_pending_ == 0);
  // The changes which are being written can't be undone in the table.
  action_undo_->setEnabled(save_pending_ == 0 && model_->undo_stack()->canUndo());
  action_redo_->setEnabled(save_pending_ == 0 && model_->undo_stack()->canRedo());
  button_undo_save_->setVisible(available);

}

void TagTableEditor::UndoLastSave() {

  if (save_pending_ > 0 || (undo_save_items_.isEmpty() && undo_save_files_.isEmpty()) || !CommitCellEditor()) return;

  save_errors_.clear();
  saving_undo_items_.clear();
  saving_undo_files_.clear();
  saved_old_urls_.clear();
  saved_songs_.clear();
  saved_rated_files_.clear();
  saved_cover_files_.clear();
  saved_statistics_files_.clear();
  saved_collection_songs_.clear();
  undone_files_ = 0;

  // The songs as they are in the table.
  QHash<QUrl, Song> songs;
  for (int row = 0; row < model_->rowCount(); ++row) songs.insert(model_->entry(row).original.url(), model_->entry(row).original);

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

  // The cover files are used by several songs, so they are restored first.
  QSet<QString> failed_cover_files;
  for (const TagSaveUndo::FileChange &change : std::as_const(undo_save_files_)) {
    const QString error = TagSaveUndo::RestoreFile(change);
    if (error.isEmpty()) continue;
    save_errors_ << tr("Could not take back the cover file %1: %2").arg(change.filename, error);
    failed_cover_files << change.filename;
    saving_undo_files_ << change;
  }

  // One more, so it's not finished before all files are started.
  save_pending_ = static_cast<int>(items.count()) + 1;
  lyrics_panel_->CancelSearch();
  SetEditingEnabled(false);
  UpdateStatus();
  UpdateUndoLastSave();

  for (const TagSaveUndo::Item &item : std::as_const(items)) {
    const bool cover_files_restored = !failed_cover_files.contains(item.art_before.manual.toLocalFile()) && !failed_cover_files.contains(item.art_before.automatic.toLocalFile());
    TagUndoJob *job = new TagUndoJob(tagger_client_, item, songs.value(item.new_url), cover_files_restored, this);
    QObject::connect(job, &TagUndoJob::Finished, this, [this, job]() {
      job->deleteLater();
      UndoJobFinished(job);
    });
    job->Start();
  }

  --save_pending_;
  if (save_pending_ <= 0) UndoLastSaveFinished();

}

void TagTableEditor::UndoJobFinished(const TagUndoJob *job) {

  save_errors_ << job->errors();
  if (!job->remaining().empty()) saving_undo_items_ << job->remaining();
  if (job->restored()) {
    ++undone_files_;
    const QUrl url = job->item().new_url;
    for (int row = 0; row < model_->rowCount(); ++row) {
      Song song = model_->entry(row).original;
      if (song.url() != url) continue;
      // Only what is not read from the file, the row is read again when all files are finished.
      job->UpdateSong(&song);
      saved_old_urls_ << url;
      saved_songs_ << song;
      break;
    }
    if (job->rating_restored()) saved_rated_files_ << url;
    if (job->statistics_restored()) saved_statistics_files_ << url;
    if (job->art_restored()) saved_cover_files_ << url;
    if (job->item().cover_changed || job->item().art_changed) undone_cover_files_ << url;
  }

  --save_pending_;
  if (save_pending_ <= 0) UndoLastSaveFinished();

}

void TagTableEditor::UndoLastSaveFinished() {

  save_pending_ = 0;
  setEnabled(true);
  SetEditingEnabled(true);
  undo_save_items_ = saving_undo_items_;
  undo_save_files_ = saving_undo_files_;
  saving_undo_items_.clear();
  saving_undo_files_.clear();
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
    const QUrl old_url = model_->entry(row).original.url();
    if (!restored_songs.contains(old_url)) continue;
    const Song song = restored_songs.value(old_url);
    if (song.url() != old_url) renamed_files_.insert(old_url, song.url());
    rows << row;
    base_songs << song;
    saved_old_urls_ << old_url;
  }
  SongList songs = RefreshRows(rows, base_songs, false);

  for (qsizetype i = 0; i < songs.count(); ++i) {
    Song &song = songs[i];
    // An unset cover hides the embedded cover in the collection.
    if (song.art_unset()) song.set_art_embedded(false);
    if (undone_cover_files_.contains(saved_old_urls_.at(i))) CoverSaved(saved_old_urls_.at(i), song);
    if (song.is_local_collection_song()) saved_collection_songs_ << song;
  }
  undone_cover_files_.clear();
  if (!saved_collection_songs_.isEmpty() && collection_backend_) collection_backend_->AddOrUpdateSongsAsync(saved_collection_songs_);
  if (!songs.isEmpty()) {
    Q_EMIT SongsSaved(saved_old_urls_, songs, saved_rated_files_, saved_cover_files_, saved_statistics_files_);
    Q_EMIT TagsSaved(saved_old_urls_, songs, true);
  }
  saved_old_urls_.clear();
  saved_rated_files_.clear();
  saved_cover_files_.clear();
  saved_statistics_files_.clear();
  saved_collection_songs_.clear();

  SongsChanged();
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
  Q_EMIT EditsDiscarded();
  // Also clears values which were typed in the field panel and discarded.
  SelectionChanged();
  SaveSettings();
  QDialog::reject();

}

void TagTableEditor::reject() {

  if (save_pending_ > 0 || !CommitCellEditor()) return;

  if (HasUnsavedChanges()) {
    const QMessageBox::StandardButton button = QMessageBox::question(this, tr("Edit tags"), tr("\"Edit tags\" has unsaved changes. Save them before closing?"), QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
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
    ShowFieldWithError();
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
