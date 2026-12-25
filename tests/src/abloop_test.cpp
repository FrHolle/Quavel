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

#include "gtest_include.h"

#include "core/abloop.h"

namespace {

constexpr qint64 kSec = 1'000'000'000LL;
constexpr qint64 kLength = 60 * kSec;

ABLoop Loop(const qint64 start, const qint64 end) {

  ABLoop loop;
  loop.SetStart(start);
  EXPECT_TRUE(loop.SetEnd(end, kLength));
  return loop;

}

TEST(ABLoopTest, JumpsOnlyWithStartAndEnd) {

  ABLoop loop;
  EXPECT_FALSE(loop.ShouldJump(10 * kSec));
  loop.SetStart(10 * kSec);
  EXPECT_TRUE(loop.has_start());
  EXPECT_FALSE(loop.is_active());
  EXPECT_FALSE(loop.ShouldJump(50 * kSec));
  EXPECT_TRUE(loop.SetEnd(20 * kSec, kLength));
  EXPECT_FALSE(loop.ShouldJump(20 * kSec - 1));
  EXPECT_TRUE(loop.ShouldJump(20 * kSec));

  loop.Clear();
  EXPECT_FALSE(loop.has_start());
  EXPECT_FALSE(loop.ShouldJump(20 * kSec));

}

TEST(ABLoopTest, EndWithoutStartRepeatsFromTheBeginning) {

  ABLoop loop;
  EXPECT_TRUE(loop.SetEnd(20 * kSec, kLength));
  EXPECT_EQ(0, loop.start_nanosec());
  EXPECT_EQ(20 * kSec, loop.end_nanosec());

}

TEST(ABLoopTest, EndBeforeStartSwapsThem) {

  const ABLoop loop = Loop(20 * kSec, 10 * kSec);
  EXPECT_EQ(10 * kSec, loop.start_nanosec());
  EXPECT_EQ(20 * kSec, loop.end_nanosec());

}

TEST(ABLoopTest, TooShortLoopChangesNothing) {

  ABLoop loop = Loop(10 * kSec, 20 * kSec);
  EXPECT_FALSE(loop.SetEnd(10 * kSec + ABLoop::kMinLengthNanosec - 1, kLength));
  EXPECT_EQ(20 * kSec, loop.end_nanosec());

  // The start at the end of the track leaves no room for a loop.
  loop.SetStart(kLength - ABLoop::kMinLengthNanosec);
  EXPECT_FALSE(loop.SetEnd(kLength, kLength));
  EXPECT_FALSE(loop.is_complete());

}

TEST(ABLoopTest, StartBehindEndRemovesTheEnd) {

  ABLoop loop = Loop(10 * kSec, 20 * kSec);
  loop.SetStart(15 * kSec);
  EXPECT_TRUE(loop.is_complete());
  loop.SetStart(30 * kSec);
  EXPECT_EQ(30 * kSec, loop.start_nanosec());
  EXPECT_FALSE(loop.is_complete());

}

TEST(ABLoopTest, EndKeepsDistanceToTheEndOfTheTrack) {

  EXPECT_EQ(kLength - ABLoop::kEndMarginNanosec, Loop(10 * kSec, kLength).end_nanosec());

}

// Seeking is asynchronous, the positions from before the jump are not another repetition.
TEST(ABLoopTest, JumpsOnceForEachRepetition) {

  ABLoop loop = Loop(10 * kSec, 20 * kSec);
  EXPECT_TRUE(loop.ShouldJump(20 * kSec));
  EXPECT_FALSE(loop.ShouldJump(20 * kSec + 1));
  EXPECT_FALSE(loop.ShouldJump(20 * kSec + 2));
  EXPECT_FALSE(loop.ShouldJump(10 * kSec));
  EXPECT_TRUE(loop.ShouldJump(20 * kSec));

}

TEST(ABLoopTest, JumpsAgainWhenTheSeekWasLost) {

  ABLoop loop = Loop(10 * kSec, 20 * kSec);
  EXPECT_TRUE(loop.ShouldJump(20 * kSec));
  int positions = 0;
  while (positions < 100 && !loop.ShouldJump(21 * kSec)) ++positions;
  EXPECT_GT(positions, 5);
  EXPECT_LT(positions, 100);

}

TEST(ABLoopTest, SeekingBehindTheEndLeavesTheLoop) {

  ABLoop loop = Loop(10 * kSec, 20 * kSec);
  loop.Seeked(30 * kSec);
  EXPECT_TRUE(loop.is_complete());
  EXPECT_FALSE(loop.is_active());
  // Still the position before seeking, then behind the end.
  EXPECT_FALSE(loop.ShouldJump(15 * kSec));
  EXPECT_FALSE(loop.ShouldJump(30 * kSec));

  // Going back before the end continues the loop, the first position is still the one before seeking.
  loop.Seeked(5 * kSec);
  EXPECT_TRUE(loop.is_active());
  EXPECT_FALSE(loop.ShouldJump(31 * kSec));
  EXPECT_FALSE(loop.ShouldJump(5 * kSec));
  EXPECT_TRUE(loop.ShouldJump(20 * kSec));

}

}  // namespace
