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

#ifndef TEMPOANALYSIS_H
#define TEMPOANALYSIS_H

#include <atomic>
#include <optional>

#include <QString>

#include "tempoestimator.h"

class TempoAnalysis {
 public:
  ~TempoAnalysis() = delete;  // Do not construct variables of this class.

  enum class Status {
    Success,
    // The file was decoded, but it has no beat, or it's too short.
    NoTempo,
    // The file could not be decoded.
    Error,
    Cancelled
  };

  struct Result {
    Status status = Status::Error;
    TempoEstimate estimate;
  };

  // Decodes the local file and estimates its tempo, of long files only the first minutes are used.
  // This method is blocking, so you want to call it in another thread. It returns soon after cancelled is set.
  static Result Compute(const QString &filename, const std::atomic<bool> &cancelled);
};

#endif  // TEMPOANALYSIS_H
