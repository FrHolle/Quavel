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

#ifndef ABLOOP_H
#define ABLOOP_H

#include <QtGlobal>

// The section of the current track which is repeated for practising, from the start (A) to the end (B).
// Only decides when to jump back, the player asks it with the position while playing.
class ABLoop {
 public:
  ABLoop();

  // A shorter loop is most likely a mistake, like pressing the key twice.
  static constexpr qint64 kMinLengthNanosec = 500'000'000LL;
  // The end keeps this distance to the end of the track, so the jump back comes before the track ends.
  static constexpr qint64 kEndMarginNanosec = 250'000'000LL;

  bool has_start() const { return start_nanosec_ >= 0; }
  bool is_complete() const { return start_nanosec_ >= 0 && end_nanosec_ >= 0; }
  // Both are -1 when they are not set.
  qint64 start_nanosec() const { return start_nanosec_; }
  qint64 end_nanosec() const { return end_nanosec_; }
  // Whether the track is played in the loop, not after seeking behind its end.
  bool is_active() const { return is_complete() && !left_; }

  // Removes the end when the new start is not before it.
  void SetStart(const qint64 position_nanosec);
  // Without a start the loop starts at the beginning of the track, an end before the start swaps them.
  // Returns false without changing anything when the loop would be too short.
  bool SetEnd(const qint64 position_nanosec, const qint64 length_nanosec);
  void Clear();

  // The user went to another position, behind the end of the loop playback continues without jumping back.
  void Seeked(const qint64 position_nanosec);

  // Returns true when playback reached the end and has to continue at the start.
  bool ShouldJump(const qint64 position_nanosec);

 private:
  // Seeking is asynchronous, the engine can still report the position before seeking for a while.
  // The number of positions after which a seek is taken as done or lost.
  static constexpr int kMaxSeekingPositions = 20;

  qint64 start_nanosec_;
  qint64 end_nanosec_;
  bool left_;
  int seeking_positions_;  // The positions left to wait for a seek, 0 when not seeking.
};

#endif  // ABLOOP_H
