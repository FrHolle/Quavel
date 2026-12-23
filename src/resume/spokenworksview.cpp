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

#include "spokenworksview.h"

#include <algorithm>

#include <QCursor>
#include <QDateTime>
#include <QFutureWatcher>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QPixmap>
#include <QScrollBar>
#include <QShowEvent>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QToolTip>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>
#include <QtConcurrentRun>

#include "constants/timeconstants.h"
#include "core/iconloader.h"
#include "collection/collectionbackend.h"
#include "covermanager/albumcoverloader.h"
#include "covermanager/albumcoverloaderoptions.h"
#include "utilities/strutils.h"
#include "utilities/timeutils.h"
#include "resumemanager.h"
#include "resumestore.h"

using namespace Qt::Literals::StringLiterals;

namespace {

// Request ID for CollectionBackend::GetAllSongsAsync(), other users of the signal ignore it.
constexpr int kRequestId = 0x48575256;
constexpr int kReloadDelayMsec = 1500;
constexpr int kUpdateDelayMsec = 200;
constexpr int kCoverSize = 48;
// Records untouched for this long before they expire are shown as "not listened to for a long time".
constexpr qint64 kExpiryWarningMsec = 14LL * 24 * 60 * 60 * 1000;

constexpr int Role_Work = Qt::UserRole + 1;
constexpr int Role_Progress = Qt::UserRole + 2;
constexpr int Role_MissingWork = Qt::UserRole + 3;

QString FormatTime(const qint64 ms) {
  return Utilities::PrettyTimeNanosec(ms * kNsecPerMsec);
}

// Grayed out, for works that can't be played here.
QIcon GrayIcon(const QIcon &icon, const qreal device_pixel_ratio) {
  const QPixmap pixmap = icon.pixmap(QSize(kCoverSize, kCoverSize), device_pixel_ratio);
  QImage image = pixmap.toImage().convertToFormat(QImage::Format_ARGB32);
  for (int y = 0; y < image.height(); ++y) {
    QRgb *line = reinterpret_cast<QRgb*>(image.scanLine(y));
    for (int x = 0; x < image.width(); ++x) {
      const int gray = qGray(line[x]);
      line[x] = qRgba(gray, gray, gray, qAlpha(line[x]) / 2);
    }
  }
  return QIcon(QPixmap::fromImage(image));
}

// Draws the progress of the work as a thin bar below the text.
class SpokenWorkDelegate : public QStyledItemDelegate {
 public:
  explicit SpokenWorkDelegate(QObject *parent) : QStyledItemDelegate(parent) {}

  void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &idx) const override {
    QStyledItemDelegate::paint(painter, option, idx);
    const QVariant progress = idx.data(Role_Progress);
    if (!progress.isValid()) return;
    QRect bar = option.rect.adjusted(kCoverSize + 10, 0, -6, -2);
    bar.setTop(bar.bottom() - 2);
    if (bar.width() <= 0) return;
    const bool selected = option.state & QStyle::State_Selected;
    QColor color = option.palette.color(selected ? QPalette::HighlightedText : QPalette::Highlight);
    QColor background = color;
    background.setAlpha(60);
    painter->fillRect(bar, background);
    bar.setWidth(qRound(bar.width() * progress.toDouble()));
    painter->fillRect(bar, color);
  }

  QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &idx) const override {
    QSize size = QStyledItemDelegate::sizeHint(option, idx);
    if (idx.data(Role_Work).isValid() || idx.data(Role_MissingWork).isValid()) size.setHeight(std::max(size.height(), kCoverSize) + 8);
    return size;
  }
};

}  // namespace

SpokenWorksView::SpokenWorksView(const SharedPtr<CollectionBackend> collection_backend, const SharedPtr<AlbumCoverLoader> albumcover_loader, const SharedPtr<ResumeManager> resume_manager, QWidget *parent)
    : QWidget(parent),
      collection_backend_(collection_backend),
      albumcover_loader_(albumcover_loader),
      resume_manager_(resume_manager),
      search_(new QLineEdit(this)),
      tree_(new QTreeWidget(this)),
      empty_label_(new QLabel(this)),
      reload_timer_(new QTimer(this)),
      update_timer_(new QTimer(this)),
      icon_nocover_(IconLoader::Load(u"cdcase"_s)),
      needs_reload_(true),
      loaded_(false) {

  setObjectName(QLatin1String(metaObject()->className()));

  search_->setPlaceholderText(tr("Search audiobooks, radio plays and podcasts"));
  search_->setClearButtonEnabled(true);

  tree_->setHeaderHidden(true);
  tree_->setRootIsDecorated(false);
  tree_->setIndentation(0);
  tree_->setIconSize(QSize(kCoverSize, kCoverSize));
  tree_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
  tree_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  tree_->setTextElideMode(Qt::ElideRight);
  tree_->setContextMenuPolicy(Qt::CustomContextMenu);
  tree_->setItemDelegate(new SpokenWorkDelegate(tree_));

  empty_label_->setText(tr("No audiobooks, radio plays or podcasts found. They are recognized by their genre, or mark an album with \"Treat album as\" in the menu of the collection."));
  empty_label_->setWordWrap(true);
  empty_label_->setMargin(12);
  empty_label_->hide();

  QVBoxLayout *layout = new QVBoxLayout(this);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->addWidget(search_);
  layout->addWidget(empty_label_);
  layout->addWidget(tree_, 1);

  reload_timer_->setSingleShot(true);
  reload_timer_->setInterval(kReloadDelayMsec);
  QObject::connect(reload_timer_, &QTimer::timeout, this, &SpokenWorksView::Reload);
  update_timer_->setSingleShot(true);
  update_timer_->setInterval(kUpdateDelayMsec);
  QObject::connect(update_timer_, &QTimer::timeout, this, &SpokenWorksView::UpdateItems);

  QObject::connect(search_, &QLineEdit::textChanged, update_timer_, qOverload<>(&QTimer::start));
  QObject::connect(tree_, &QTreeWidget::itemActivated, this, &SpokenWorksView::Activated);
  QObject::connect(tree_, &QTreeWidget::customContextMenuRequested, this, &SpokenWorksView::ShowMenu);
  QObject::connect(&*resume_manager_->store(), &ResumeStore::Changed, update_timer_, qOverload<>(&QTimer::start));
  QObject::connect(&*resume_manager_, &ResumeManager::WorksChanged, this, &SpokenWorksView::ScheduleReload);
  QObject::connect(&*collection_backend_, &CollectionBackend::GotSongs, this, &SpokenWorksView::GotSongs);
  QObject::connect(&*collection_backend_, &CollectionBackend::SongsAdded, this, &SpokenWorksView::ScheduleReload);
  QObject::connect(&*collection_backend_, &CollectionBackend::SongsChanged, this, &SpokenWorksView::ScheduleReload);
  QObject::connect(&*collection_backend_, &CollectionBackend::SongsDeleted, this, &SpokenWorksView::ScheduleReload);
  QObject::connect(&*albumcover_loader_, &AlbumCoverLoader::AlbumCoverLoaded, this, &SpokenWorksView::AlbumCoverLoaded);

}

void SpokenWorksView::showEvent(QShowEvent *e) {

  QWidget::showEvent(e);
  if (needs_reload_) Reload();
  else UpdateItems();

}

void SpokenWorksView::ScheduleReload() {

  needs_reload_ = true;
  if (isVisible()) reload_timer_->start();

}

void SpokenWorksView::Reload() {

  if (!isVisible()) return;
  needs_reload_ = false;
  collection_backend_->GetAllSongsAsync(kRequestId);

}

void SpokenWorksView::GotSongs(const SongList &songs, const int id) {

  if (id != kRequestId) return;

  // A copy without access to the collection, all songs are already here.
  WorkResolver resolver;
  resolver.SetGenres(resume_manager_->resolver().genres());
  resolver.SetMarks(resume_manager_->resolver().marks());

  struct Result {
    QList<SpokenWork> works;
    QList<SpokenWork> unavailable_works;
    QSet<QString> keys;
  };
  QFutureWatcher<Result> *watcher = new QFutureWatcher<Result>(this);
  QObject::connect(watcher, &QFutureWatcher<Result>::finished, this, [this, watcher]() {
    const Result result = watcher->result();
    works_ = result.works;
    unavailable_works_ = result.unavailable_works;
    keys_ = result.keys;
    watcher->deleteLater();
    loaded_ = true;
    UpdateItems();
  });
  watcher->setFuture(QtConcurrent::run([songs, resolver]() {
    SongList unavailable;
    for (Song song : songs) {
      if (!song.unavailable()) continue;
      song.set_unavailable(false);
      unavailable << song;
    }
    return Result{ SpokenWork::FromSongs(songs, resolver), SpokenWork::FromSongs(unavailable, resolver), MissingWork::KeysOf(songs) };
  }));

}

QString SpokenWorksView::Details(const SpokenWork &work) {

  QStringList details;
  if (!work.artist.isEmpty() && work.artist.compare(work.title, Qt::CaseInsensitive) != 0) details << work.artist;
  if (work.songs.count() > 1) {
    details << (work.current >= 0 ? tr("Chapter %1 of %2").arg(work.current + 1).arg(work.songs.count()) : tr("%n chapter(s)", nullptr, static_cast<int>(work.songs.count())));
  }
  if (work.current >= 0) {
    details << tr("%1 left").arg(FormatTime(std::max(0LL, work.length_ms - work.position_ms)));
  }
  else if (work.length_ms > 0) {
    details << FormatTime(work.length_ms);
  }
  if (work.finished) details << tr("listened");
  if (work.in_progress && work.record.pinned) details << tr("kept");
  return details.join(u" · "_s);

}

QString SpokenWorksView::MissingDetails(const MissingWork &work) {

  QStringList details;
  if (!work.artist.isEmpty()) details << work.artist;
  const QString position = FormatTime(work.record.pos_ms);
  details << (work.chapter > 0 ? tr("Chapter %1 at %2").arg(work.chapter).arg(position) : tr("at %1").arg(position));
  details << tr("not on this device");
  return details.join(u" · "_s);

}

QTreeWidgetItem *SpokenWorksView::AddSection(const QString &title) {

  QTreeWidgetItem *section = new QTreeWidgetItem(tree_, QStringList() << title);
  section->setFlags(Qt::ItemIsEnabled);
  QFont font = tree_->font();
  font.setBold(true);
  section->setFont(0, font);
  return section;

}

void SpokenWorksView::AddWork(QTreeWidgetItem *section, const int index) {

  const SpokenWork &work = works_[index];
  QString details = Details(work);
  const int expiry_days = ResumeRecord::ExpiryDays(work.record.kind);
  if (work.in_progress && !work.record.pinned && expiry_days > 0) {
    const qint64 left_ms = expiry_days * 24LL * 60 * 60 * 1000 - (QDateTime::currentMSecsSinceEpoch() - ResumeRecord::ClockMilliseconds(work.record.t));
    if (left_ms < kExpiryWarningMsec) details += u" · "_s + tr("not listened to for a long time");
  }

  QTreeWidgetItem *item = new QTreeWidgetItem(section, QStringList() << work.title + u'\n' + details);
  item->setData(0, Role_Work, index);
  item->setToolTip(0, Utilities::PlainTextForRichWidget(item->text(0)));
  if (work.current >= 0) item->setData(0, Role_Progress, work.progress());

  item->setIcon(0, CoverIcon(work.info.work, work.songs.first()));

}

void SpokenWorksView::AddMissingWork(QTreeWidgetItem *section, const int index) {

  const MissingWork &work = missing_works_[index];
  QTreeWidgetItem *item = new QTreeWidgetItem(section, QStringList() << work.title + u'\n' + MissingDetails(work));
  item->setData(0, Role_MissingWork, index);
  item->setToolTip(0, Utilities::PlainTextForRichWidget(item->text(0)));
  item->setForeground(0, palette().brush(QPalette::Disabled, QPalette::Text));
  // With a key of its own, so the cover is loaded again when the files are back.
  item->setIcon(0, GrayIcon(work.song.is_valid() ? CoverIcon(u"missing:"_s + work.record.work, work.song) : icon_nocover_, devicePixelRatioF()));

}

QIcon SpokenWorksView::CoverIcon(const QString &key, const Song &song) {

  if (covers_.contains(key)) return covers_.value(key);
  if (!cover_tasks_.values().contains(key)) {
    const AlbumCoverLoaderOptions options(AlbumCoverLoaderOptions::Option::ScaledImage | AlbumCoverLoaderOptions::Option::PadScaledImage, QSize(kCoverSize, kCoverSize), devicePixelRatioF(), AlbumCoverLoaderOptions::LoadTypes());
    cover_tasks_.insert(albumcover_loader_->LoadImageAsync(options, song), key);
  }
  return icon_nocover_;

}

void SpokenWorksView::AlbumCoverLoaded(const quint64 id, const AlbumCoverLoaderResult &result) {

  if (!cover_tasks_.contains(id)) return;
  const QString key = cover_tasks_.take(id);
  const bool has_cover = result.success && !result.image_scaled.isNull() && result.type != AlbumCoverLoaderResult::Type::Unset;
  covers_.insert(key, has_cover ? QIcon(QPixmap::fromImage(result.image_scaled)) : icon_nocover_);
  update_timer_->start();

}

void SpokenWorksView::UpdateItems() {

  if (!isVisible() || !loaded_) return;

  const QList<ResumeRecord> records = resume_manager_->store()->Records();
  const qint64 now_ms = QDateTime::currentMSecsSinceEpoch();
  for (SpokenWork &work : works_) {
    work.SetRecord(records, now_ms);
  }

  const int scroll_position = tree_->verticalScrollBar() ? tree_->verticalScrollBar()->value() : 0;
  const QString selected_work = KeyOfItem(tree_->currentItem());
  tree_->clear();
  missing_works_ = MissingWork::FromRecords(records, works_, keys_, unavailable_works_, now_ms);

  const QString filter = search_->text().trimmed();
  const auto matches = [&filter](const auto &work) {
    return filter.isEmpty() || work.title.contains(filter, Qt::CaseInsensitive) || work.artist.contains(filter, Qt::CaseInsensitive);
  };

  QList<int> in_progress;
  for (int i = 0; i < works_.count(); ++i) {
    if (works_[i].current >= 0 && matches(works_[i])) in_progress << i;
  }
  std::sort(in_progress.begin(), in_progress.end(), [this](const int a, const int b) { return ResumeRecord::CompareClock(works_[a].record.t, works_[b].record.t) > 0; });
  QList<int> missing;
  for (int i = 0; i < missing_works_.count(); ++i) {
    if (matches(missing_works_[i])) missing << i;
  }
  if (!in_progress.isEmpty() || !missing.isEmpty()) {
    // Both lists are sorted, the last listened to first.
    QTreeWidgetItem *section = AddSection(tr("Continue listening"));
    while (!in_progress.isEmpty() || !missing.isEmpty()) {
      if (missing.isEmpty() || (!in_progress.isEmpty() && ResumeRecord::CompareClock(works_[in_progress.first()].record.t, missing_works_[missing.first()].record.t) >= 0)) {
        AddWork(section, in_progress.takeFirst());
      }
      else {
        AddMissingWork(section, missing.takeFirst());
      }
    }
  }

  const QList<std::pair<QLatin1String, QString>> kinds = { { QLatin1String(ResumeRecord::kKindAudiobook), tr("Audiobooks") }, { QLatin1String(ResumeRecord::kKindDrama), tr("Radio plays") }, { QLatin1String(ResumeRecord::kKindPodcast), tr("Podcasts") } };
  for (const auto &[kind, title] : kinds) {
    QTreeWidgetItem *section = nullptr;
    for (int i = 0; i < works_.count(); ++i) {
      if (works_[i].info.kind != kind || !matches(works_[i])) continue;
      if (!section) section = AddSection(title);
      AddWork(section, i);
    }
  }

  tree_->expandAll();
  if (!selected_work.isEmpty()) {
    for (int i = 0; i < tree_->topLevelItemCount() && !tree_->currentItem(); ++i) {
      for (int j = 0; j < tree_->topLevelItem(i)->childCount(); ++j) {
        QTreeWidgetItem *item = tree_->topLevelItem(i)->child(j);
        if (KeyOfItem(item) == selected_work) {
          tree_->setCurrentItem(item);
          break;
        }
      }
    }
  }
  tree_->verticalScrollBar()->setValue(scroll_position);
  empty_label_->setVisible(works_.isEmpty() && missing_works_.isEmpty());

}

const SpokenWork *SpokenWorksView::WorkOfItem(const QTreeWidgetItem *item) const {

  if (!item || !item->data(0, Role_Work).isValid()) return nullptr;
  const int index = item->data(0, Role_Work).toInt();
  return index >= 0 && index < works_.count() ? &works_[index] : nullptr;

}

const MissingWork *SpokenWorksView::MissingWorkOfItem(const QTreeWidgetItem *item) const {

  if (!item || !item->data(0, Role_MissingWork).isValid()) return nullptr;
  const int index = item->data(0, Role_MissingWork).toInt();
  return index >= 0 && index < missing_works_.count() ? &missing_works_[index] : nullptr;

}

QString SpokenWorksView::KeyOfItem(const QTreeWidgetItem *item) const {

  if (const SpokenWork *work = WorkOfItem(item)) return work->info.work;
  if (const MissingWork *work = MissingWorkOfItem(item)) return work->record.work;
  return QString();

}

void SpokenWorksView::Continue(const SpokenWork &work) {

  if (work.current >= 0) {
    resume_manager_->PlayWork(work.title, work.songs, work.current, ResumeManager::ResumeMsec(work.record));
  }
  else {
    resume_manager_->PlayWork(work.title, work.songs, 0, 0);
  }

}

void SpokenWorksView::Activated(QTreeWidgetItem *item) {

  // A copy, playing changes the list.
  if (const SpokenWork *work = WorkOfItem(item)) Continue(SpokenWork(*work));
  else if (MissingWorkOfItem(item)) QToolTip::showText(QCursor::pos(), tr("The files are not on this device."), tree_);

}

void SpokenWorksView::SetState(const SpokenWork &work, const QString &state) {

  ResumeRecord record = work.record;
  if (!record.is_valid()) {
    record.work = work.info.work;
    record.work_alt = work.info.work_alt;
    record.kind = work.info.kind;
    record.track = work.info.track;
    record.track_alt = work.info.track_alt;
  }
  SetRecordState(record, state);

}

void SpokenWorksView::SetRecordState(ResumeRecord record, const QString &state) {

  record.state = state;
  resume_manager_->store()->SetLocal(record, true);

}

void SpokenWorksView::ShowMenu(const QPoint &pos) {

  const SpokenWork *item_work = WorkOfItem(tree_->itemAt(pos));
  const MissingWork *item_missing_work = MissingWorkOfItem(tree_->itemAt(pos));
  QMenu menu(this);
  if (item_work) {
    const SpokenWork work = *item_work;
    const SharedPtr<ResumeStore> store = resume_manager_->store();
    menu.addAction(IconLoader::Load(u"media-playback-start"_s), work.current >= 0 ? tr("Continue") : tr("Play"), this, [this, work]() { Continue(work); });
    if (work.current >= 0) {
      menu.addAction(tr("From the start"), this, [this, work]() { resume_manager_->PlayWork(work.title, work.songs, 0, 0); });
      const ResumeRecord previous = store->Previous(work.record.work);
      const int previous_index = previous.is_valid() ? work.IndexOf(previous) : -1;
      if (previous_index >= 0) {
        menu.addAction(tr("Back to chapter %1 at %2").arg(previous_index + 1).arg(FormatTime(previous.pos_ms)), this, [this, work, previous, previous_index]() {
          // The position which is left becomes the previous one, so it's possible to go back again.
          resume_manager_->PlayWork(work.title, work.songs, previous_index, previous.pos_ms);
        });
      }
      menu.addSeparator();
      QAction *keep = menu.addAction(tr("Keep, never expires"), this, [this, work](const bool checked) {
        ResumeRecord record = work.record;
        record.pinned = checked;
        resume_manager_->store()->SetLocal(record, true);
      });
      keep->setCheckable(true);
      keep->setChecked(work.record.pinned);
    }
    else {
      menu.addSeparator();
    }
    if (!work.finished) menu.addAction(tr("Mark as listened"), this, [this, work]() { SetState(work, QLatin1String(ResumeRecord::kStateFinished)); });
    if (work.record.is_valid() && (work.in_progress || work.finished)) {
      menu.addAction(tr("Delete the position"), this, [this, work]() { SetState(work, QLatin1String(ResumeRecord::kStateRemoved)); });
    }
    menu.addSeparator();
    menu.addAction(tr("Treat as music"), this, [this, work]() { resume_manager_->MarkAlbums(work.songs, QLatin1String(WorkMarks::kMusic)); });
    menu.addSeparator();
  }
  else if (item_missing_work) {
    const ResumeRecord record = item_missing_work->record;
    menu.addAction(tr("Mark as listened"), this, [this, record]() { SetRecordState(record, QLatin1String(ResumeRecord::kStateFinished)); });
    menu.addAction(tr("Delete the position"), this, [this, record]() { SetRecordState(record, QLatin1String(ResumeRecord::kStateRemoved)); });
    menu.addSeparator();
  }
  menu.addAction(IconLoader::Load(u"configure"_s), tr("Configure spoken word..."), this, &SpokenWorksView::OpenSettings);
  menu.exec(tree_->viewport()->mapToGlobal(pos));

}
