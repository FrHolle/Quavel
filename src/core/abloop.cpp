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

#include "abloop.h"

#include <algorithm>
#include <utility>

ABLoop::ABLoop()
    : start_nanosec_(-1),
      end_nanosec_(-1),
      left_(false),
      seeking_positions_(0) {}

void ABLoop::SetStart(const qint64 position_nanosec) {

  start_nanosec_ = std::max<qint64>(0, position_nanosec);
  if (end_nanosec_ >= 0 && end_nanosec_ - start_nanosec_ < kMinLengthNanosec) {
    end_nanosec_ = -1;
  }
  left_ = false;
  seeking_positions_ = 0;

}

bool ABLoop::SetEnd(const qint64 position_nanosec, const qint64 length_nanosec) {

  qint64 start = std::max<qint64>(0, start_nanosec_);
  qint64 end = position_nanosec;
  if (end < start) std::swap(start, end);
  end = std::min(end, length_nanosec - kEndMarginNanosec);
  if (end - start < kMinLengthNanosec) return false;

  start_nanosec_ = start;
  end_nanosec_ = end;
  left_ = false;
  seeking_positions_ = 0;

  return true;

}

void ABLoop::Clear() { *this = ABLoop(); }

void ABLoop::Seeked(const qint64 position_nanosec) {

  if (!is_complete()) return;

  left_ = position_nanosec >= end_nanosec_;
  seeking_positions_ = left_ ? 0 : kMaxSeekingPositions;

}

bool ABLoop::ShouldJump(const qint64 position_nanosec) {

  if (!is_active()) return false;

  if (position_nanosec < end_nanosec_) {
    seeking_positions_ = 0;
    return false;
  }

  if (seeking_positions_ > 0) {
    --seeking_positions_;
    return false;
  }

  seeking_positions_ = kMaxSeekingPositions;

  return true;

}
