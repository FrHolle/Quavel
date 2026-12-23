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

#ifndef TEMPOTAPPER_H
#define TEMPOTAPPER_H

#include <optional>

#include <QtGlobal>
#include <QList>

// Measures the tempo from taps along with the music.
class TempoTapper {
 public:
  // Fewer taps are too inaccurate.
  static constexpr int kMinTaps = 4;
  // After a longer pause the taps start from the beginning.
  static constexpr qint64 kMaxPauseMsec = 2500;

  void AddTap(const qint64 msec);
  void Reset() { taps_.clear(); }
  int count() const { return static_cast<int>(taps_.count()); }

  // The beats per minute, or std::nullopt before kMinTaps taps.
  std::optional<double> Bpm() const;

 private:
  QList<qint64> taps_;
};

#endif  // TEMPOTAPPER_H
