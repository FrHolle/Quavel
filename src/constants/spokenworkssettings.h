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

#ifndef SPOKENWORKSSETTINGS_H
#define SPOKENWORKSSETTINGS_H

namespace SpokenWorksSettings {

// The group also has the device id, it isn't exported or synced.
constexpr char kSettingsGroup[] = "Hoerpositionen";

constexpr char kEnabled[] = "enabled";
constexpr char kAsk[] = "ask_before_resume";
constexpr char kGenres[] = "genres";
constexpr char kMarks[] = "marks";
constexpr char kExpiryDaysAudiobook[] = "expiry_days_audiobook";
constexpr char kExpiryDaysDrama[] = "expiry_days_drama";
constexpr char kExpiryDaysPodcast[] = "expiry_days_podcast";
constexpr char kMusicNormalSpeed[] = "music_normal_speed";
constexpr char kDeviceId[] = "device_id";

}  // namespace SpokenWorksSettings

#endif  // SPOKENWORKSSETTINGS_H
