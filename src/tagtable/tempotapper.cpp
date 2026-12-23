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

#include "tempotapper.h"

#include <optional>

void TempoTapper::AddTap(const qint64 msec) {

  if (!taps_.isEmpty()) {
    const qint64 pause = msec - taps_.constLast();
    if (pause <= 0) return;
    if (pause > kMaxPauseMsec) taps_.clear();
  }
  taps_ << msec;

}

std::optional<double> TempoTapper::Bpm() const {

  if (taps_.count() < kMinTaps) return std::nullopt;

  // The time from the first to the last tap, so an inaccurate tap in between doesn't matter.
  return static_cast<double>(taps_.count() - 1) * 60000.0 / static_cast<double>(taps_.constLast() - taps_.constFirst());

}
