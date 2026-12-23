/*
 * Strawberry Music Player
 * Copyright 2026, Strawberrytag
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

#ifndef MINIPLAYER_H
#define MINIPLAYER_H

#include "config.h"

#include <QWidget>
#include <QString>
#include <QImage>
#include <QPoint>
#include <QPixmap>

#include "includes/shared_ptr.h"
#include "core/song.h"
#include "utilities/lrcutils.h"

class QAction;
class QActionGroup;
class QLabel;
class QMenu;
class QSizeGrip;
class QToolButton;
class QWidget;
class QBoxLayout;
class QVBoxLayout;
class QEnterEvent;
class QEvent;
class QContextMenuEvent;
class QMouseEvent;
class QPaintEvent;
class QResizeEvent;
class QWheelEvent;
class QHideEvent;
class QCloseEvent;
class QTimer;

class EngineBase;
class AnalyzerContainer;
class MiniPlayerLyrics;

// A small frameless window with the analyzer and, as chosen in its context menu, the cover, title, artist, album and playback buttons.
// It is shown while the main window is minimized or hidden in the system tray.
class MiniPlayer : public QWidget {
  Q_OBJECT

 public:
  explicit MiniPlayer(QWidget *parent = nullptr);
  ~MiniPlayer() override;

  void SetEngine(SharedPtr<EngineBase> engine);
  void SetPlaybackActions(QAction *previous, QAction *play_pause, QAction *next);

  // Shows the mini player, also when the window manager minimized it.
  void Popup();

  AnalyzerContainer *analyzer() const { return analyzer_; }
  bool show_when_minimized() const { return show_when_minimized_; }

 Q_SIGNALS:
  void ShowMainWindowRequested();
  void WheelEvent(const int delta);

 public Q_SLOTS:
  void SongChanged(const Song &song);
  void AlbumCoverLoaded(const Song &song, const QImage &image);
  void AlbumCoverFrame(const QImage &image);
  void Stopped();
  void SetLyrics(const QString &lyrics, const Utilities::LRCLines &synced_lyrics_lines, const qint64 offset_msec);

 protected:
  void contextMenuEvent(QContextMenuEvent *e) override;
  void mousePressEvent(QMouseEvent *e) override;
  void mouseMoveEvent(QMouseEvent *e) override;
  void mouseReleaseEvent(QMouseEvent *e) override;
  void mouseDoubleClickEvent(QMouseEvent *e) override;
  void wheelEvent(QWheelEvent *e) override;
  void enterEvent(QEnterEvent *e) override;
  void leaveEvent(QEvent *e) override;
  void paintEvent(QPaintEvent *e) override;
  void resizeEvent(QResizeEvent *e) override;
  void hideEvent(QHideEvent *e) override;
  void closeEvent(QCloseEvent *e) override;

 private:
  void Load();
  void Save();
  QAction *AddToggle(const QString &text, bool *value);
  void ApplyVisibility();
  void SetStayOnTop(const bool stay_on_top);
  void SetAnalyzerBelow(const bool below);
  // Lays the elements out side by side, or below each other when the mini player is higher than wide.
  void UpdateLayout();
  // Side by side with the analyzer, the text only gets the width it needs, so the analyzer follows right after it.
  void UpdateTextWidth();
  void SetBackgroundOpacity(const int opacity);
  QActionGroup *AddChoices(QMenu *menu, const QList<std::pair<QString, int>> &choices, const int current);
  void UpdateLabels();
  void UpdateCover();
  void SetShowLyrics(const bool show_lyrics);
  void UpdateLyricsPosition();
  // The round cover spins like a CD while playing.
  void SpinCover();
  void DrawRoundCover();

 private:
  QVBoxLayout *main_layout_;
  QBoxLayout *top_layout_;
  QVBoxLayout *text_layout_;
  // The cover or the lyrics with the text and the buttons below them, as wide as the cover.
  QVBoxLayout *cover_layout_;
  int block_width_;
  QWidget *text_widget_;
  QLabel *cover_label_;
  MiniPlayerLyrics *lyrics_widget_;
  QAction *show_lyrics_action_;
  QTimer *lyrics_timer_;
  QTimer *click_timer_;
  SharedPtr<EngineBase> engine_;
  QLabel *title_label_;
  QLabel *artist_label_;
  QLabel *album_label_;
  QWidget *buttons_widget_;
  QToolButton *previous_button_;
  QToolButton *play_pause_button_;
  QToolButton *next_button_;
  AnalyzerContainer *analyzer_;
  QSizeGrip *size_grip_;
  QMenu *menu_;

  bool show_cover_;
  bool show_title_;
  bool show_artist_;
  bool show_album_;
  bool show_buttons_;
  bool show_analyzer_;
  bool stay_on_top_;
  bool show_when_minimized_;
  int opacity_;
  bool analyzer_below_;
  int background_opacity_;
  bool hovered_;
  bool show_lyrics_;
  bool portrait_;
  bool round_cover_;
  double spin_angle_;
  QPixmap cover_round_;
  QTimer *spin_timer_;

  QString title_;
  QString artist_;
  QString album_;
  QImage cover_;

  QPoint press_pos_;
  bool pressed_;
};

#endif  // MINIPLAYER_H
