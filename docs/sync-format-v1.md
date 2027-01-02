# Strawberrytag sync format, version 1

Syncs the resume positions of audiobooks, radio plays and podcasts
(`src/resume/`, Android `strawberrytag.android.resume`) between devices.
Further contents have files of their own, see "Further device files".
Desktop and Android must follow this document
exactly. The desktop implementation is `src/sync/` with the tests
`tests/src/sync_test.cpp`; the Android implementation is
`android/app/src/main/java/strawberrytag/android/sync/` with the tests
`android/app/src/test/java/strawberrytag/android/sync/SyncTest.kt`.

## Transport

A folder that another program keeps the same on all devices, a NAS share (SMB, NFS, SFTP,
WebDAV mounted by the system), on Android a Storage Access Framework tree.
Strawberrytag only reads and writes files in it and contacts no server.

## Layout

```
<folder>/Strawberrytag-Sync/
  manifest.json
  keys/group.key.age                       only when encrypted
  devices/<device id>/resume.json          not encrypted
  devices/<device id>/resume.json.age      encrypted
  devices/<device id>/<name>.json[.age]    further device files
```

- `<device id>`: 32 lowercase hex digits, random, made once per device and
  never synced (desktop: setting `Hoerpositionen/device_id`; Android:
  SharedPreferences `hoerpositionen`, key `device_id`). Folders with other
  names (for example conflict copies of a sync client) are ignored.
- **Every device writes only its own folder.** Files are replaced
  atomically (write a temporary file, rename). A file is only written when
  its records changed, so sync clients don't upload it again.
- Files larger than 8 MiB are refused.

## manifest.json

```json
{
  "format": "strawberrytag-sync",
  "version": 1,
  "min_reader_version": 1,
  "created": "2026-12-12T12:00:00Z",
  "encryption": "none",
  "recipient": "age1…"
}
```

- `encryption`: `"none"` or `"age"`. With `"age"`, `recipient` is the public
  X25519 key of the folder (age recipient encoding).
- A reader whose version is smaller than `min_reader_version` refuses the
  folder. Unknown fields are ignored.
- The device that sets up the folder writes the manifest. A device joining
  an existing folder never changes it.

## Device file

```json
{
  "format": "strawberrytag-sync-resume",
  "version": 1,
  "device": "<device id>",
  "app": "strawberrytag-desktop/1.2.31-tag4.6.0",
  "records": [ <ResumeRecord JSON>, … ]
}
```

- `records`: the records of the local store **whose clock `t` has this
  device's id**, sorted by `work`. Records taken over from other devices are
  not written again.
- `ResumeRecord` JSON is the format of `hoerpositionen.json`
  (releases/KONZEPT-hoerpositionen.md, section 5): `work`, `kind`, `track`,
  `pos_ms`, `track_dur_ms`, `speed`, `state`, `pinned`, `t`. Unknown fields
  are kept and written again unchanged.
- `work_alt`, `track_alt` (optional): the keys made from the tags only
  (`album:…`, `meta:…`), written when `work` or `track` is made from a
  MusicBrainz ID. A device that doesn't read the MusicBrainz IDs finds the
  record with them. Two records are for the same work when their `work` is
  equal, or the `work` of one is the `work_alt` of the other; the newer `t`
  counts, and a device that goes on listening stores the position under the
  `work` it found. The merge below still goes by `work` alone, so versions
  without these fields work as before.
- A reader skips records whose `t` is invalid or from another device than
  `device`, and refuses a file whose `device` isn't the name of its folder.

## Further device files

Every other content has one or more files of its own next to `resume.json`,
encrypted in the same way. Versions that don't know a file ignore it, so the
`manifest.json` stays at version 1. `<name>` has only lowercase letters,
digits and single hyphens in between, at most 64 characters.

```json
{
  "format": "strawberrytag-sync-<content>",
  "version": 1,
  "min_reader_version": 1,
  "device": "<device id>",
  "app": "…",
  "seq": 42,
  …
}
```

- `min_reader_version` counts for this file only. A reader that is too old
  leaves out the file, reports it, and syncs everything else.
- A reader refuses a file whose `device` isn't the name of its folder.
- `seq` goes up by one with every change of the content. The device saves the
  new value before it writes the file.
- A file is only written when something other than `app` and `seq` changed.
- When the file of the own device in the folder has other content and a `seq`
  that isn't lower than the one to be written, the profile was copied to
  another computer or restored from a backup. The device then writes nothing,
  takes a new device id and syncs again. The old folder counts as another
  device.
- A file with a `min_reader_version` that is too high is not overwritten by
  the own device either.
- **Missing never means deleted**, neither a file nor an entry in it. Only an
  explicit entry deletes something.

### Song reference

```json
{"k": ["mb:…", "meta:current", "meta:earlier"], "f": ["album/01 song.mp3"],
 "title": "Song", "artist": "Artist", "ms": 182000}
```

- `k`: the keys of the song as in `track` and `track_alt`, the current ones
  first, then the earlier ones, at most 8. At least one is a `meta:` key, and
  the newest `meta:` key is always there.
- `f`: the last two parts of the path, each NFKC, lower case and with
  collapsed white space, joined with `/`. The current one first, then the
  earlier ones, at most 8. Only for telling songs apart, never for opening a
  file.
- `title`, `artist`: for showing a song that is missing on a device.
- `ms`: the length in milliseconds, 0 when unknown.
- A reference without a `meta:` key, or with a text longer than 4096
  characters, is invalid.

Every device remembers the keys and file names of its songs, so it also knows
the earlier ones after tags or file names changed. It finds the song of a
reference among its songs like this, with their earlier keys and file names:

1. All songs with the same `mb:` or `mbr:` key.
2. If there are none, all songs with the same `meta:` key without its last
   part (the rounded length). When both lengths are known they may differ by
   at most 3 seconds.
3. The songs of **all** keys in `k` count, without precedence for the current
   one: when the tags of two songs were swapped on one device, the current
   key fits the wrong song on the others.
4. One song is the match. With more than one, the match is the only one that
   has an entry of `f` in common. The same is needed for a single song when a
   length is unknown, or when the key has neither artist nor album.
5. Otherwise the reference is ambiguous, and nothing is applied.

### Ratings and play counts

`titles-0` to `titles-f`, format `strawberrytag-sync-titles`. The first hex
digit of the `id` of a record is the one of its file, so a played song only
changes a small file.

```json
{"kind": "desktop", "records": [
  {"id": "<32 hex digits>", "song": <song reference>,
   "rating": {"v": 0.8, "t": "<clock>"},
   "plays": {"epoch": "", "base": 12, "n": 5, "skip_base": 1, "skips": 0, "last": 1798812000}}
]}
```

- `kind`: `desktop` or `phone`.
- `id`: random, the same for a song as long as the device knows it. Different
  on every device, songs are found with `song`.
- A device only writes songs it has rated or counted itself. `rating` and
  `plays` are each missing when there is nothing to say. What a device has
  written stays in its files when it turns the content off.
- `rating`: `v` is 0 to 1, or `null` when the rating was removed. The highest
  `t` of all devices wins. Ratings from before the sync was turned on have the
  time `0000000000001-0000-<device id>`. When only such ratings are there, the
  highest `v` wins. No rating is no value and replaces nothing.
- `plays`: only the devices with the highest `epoch` count, an empty one is the
  lowest. **Plays = highest `base` + sum of all `n`**, skips in the same way
  with `skip_base` and `skips`. `last` (seconds since the epoch, 0 for never)
  is the highest one.
- `n` and `skips` are what the device itself has counted since the sync was
  turned on, they only go up. `base` is the number from before. A desktop that
  joins subtracts the `n` of the other desktops that are in the folder already,
  because they can be in its number too. A phone has no `base`.
- Resetting the play count, or setting it, starts a new `epoch` (a clock value)
  with a new `base` and `n` 0. A device that reads a higher `epoch` takes it
  over with `base` and `n` 0.
- A `t` or `epoch` more than 24 hours ahead is left out until its time has come.
- Counts go up to 1 000 000 000. A damaged `rating` or `plays` is left out, the
  rest of the record counts.

Both apps check these rules with the same cases,
`tests/data/sync/title-stats.json`.

### Playlists

`playlists-0` to `playlists-f`, format `strawberrytag-sync-playlists`.

```json
{"lists": [
  {"id": "<uuid>", "name": "Road", "t": "<clock>"},
  {"id": "<uuid>", "name": "Old", "deleted": true, "t": "<clock>"}],
 "items": [
  {"list": "<uuid>", "id": "<uuid>", "pos": "V4kQ9", "song": <song reference>, "t": "<clock>"},
  {"list": "<uuid>", "id": "<uuid>", "deleted": true, "t": "<clock>"}]}
```

- Ids are UUIDs in lower case with hyphens and without braces. The first hex
  digit of the id is the one of the file, for an item the one of its own `id`.
- The head of a list and each item count on their own: the highest `t` of all
  devices wins and replaces the whole entry. Changes of two devices at
  different songs of a playlist are both kept.
- A device only writes entries it has changed last, with its own device id in
  `t`. When another device changes one later, it leaves the files of the first.
  A reader leaves out entries with the device id of another device, and goes on
  using the last entry it has read when one isn't in a file anymore.
- When a song gets other tags or another file name, its device writes the song
  reference of its items again with the new and the earlier keys and files. `t`
  stays. A reader takes over the song reference of an entry with the same `t`.
- A `t` more than 24 hours ahead is left out until its time has come. Damaged
  entries are left out, the rest of the file counts.
- **Order:** by `pos`, then by `id`. `pos` is a fraction with the digits
  `0-9A-Za-z` in this order, compared as ASCII text, without zeros at the end,
  at most 200 digits. There is always room between two different ones, so only
  a moved item gets a new `pos`. New items at the end start at a random
  distance, so songs that two devices add at the same time are not mixed.
- **Deleted lists:** a list is there when its head isn't deleted, or when one
  of its items (also a deleted one) was changed after that. Then it has all
  items that were not deleted one by one.
- `joined` in a head: made from a playlist that was there before the sync was
  turned on. When another list has the same name and the same songs in the same
  order, the one with `joined` goes, of two with `joined` the one with the
  higher `id`. Its head is then deleted and has the id of the other in `into`.
- **Favorites:** the list `favorites` has no head and can't be deleted. A song
  that is in it more than once is shown once, and removed with all its items.
- A song that is missing on a device stays in the list. Only what the user
  removes gets `deleted`.
- Songs that are not files, like radio stations, are not synced.
- **Cleaning up:** a device removes its own deleted entries after 365 days, when
  no other device has the entry in its files anymore. Entries that are not in
  the file of their device anymore are forgotten after 365 days, deleted ones
  after 395. A device that didn't sync for more than 365 days forgets them right
  away, after it has read all files.
- Lists deleted on all devices can be brought back for 30 days: a head with a
  new `t` and without `deleted`.

Both apps check these rules with the same cases,
`tests/data/sync/playlists.json`.

### Tag changes

`tags` and `tags-ack`, described in `sync-tags-format-v1.md`.

## Clock

`t` = `<milliseconds since the epoch, 13 digits>-<counter, at least 4
digits>-<device id>`, a hybrid logical clock. Compare field by field:
milliseconds numerically, then the counter numerically, then the device id
as text. Never compare the whole string.

- New local records: `ms = max(wall clock, last ms)`; the counter is 0 when
  the wall clock moved past the last value, otherwise last counter + 1.
- When reading a record of another device, the clock moves past its `t`,
  unless `t` is more than 24 hours ahead of the wall clock (a device with a
  wrong clock must not drag the others into the future). Such a record is
  not applied, it is read again with the next sync. When the store already
  has such a record, any other valid record for the `work` replaces it.

## Merge

Per `work`, last writer wins by `t`, the whole record is replaced. Equal `t`
changes nothing. Records that the local store would drop anyway (expiry plus
30 days grace, see KONZEPT-hoerpositionen.md, section 7) are not applied.

## Sync run

1. Read the manifest.
2. Read the device files of all other devices, apply their records.
3. Write the own device file if its records changed.

Desktop runs it at start, 10 s after a commit of the resume store (pause,
stop, leaving a work), 3 s after the folder changed, every 5 minutes, and
writes the own file when quitting. Android runs it at start, 10 s after a
commit, when the app goes to the background and every 5 minutes while the
process lives. Android replaces the own file by truncating and writing it
(mode "wt"), because not every storage provider can rename over a file.

## Encryption (optional)

The age format, version 1 (https://c2sp.org/age), so the files can also be
decrypted with the `age` or `rage` tools.

- Setting up an encrypted folder makes a random X25519 identity. The
  identity file text (`# Strawberrytag sync key` line, then the
  `AGE-SECRET-KEY-1…` line) is encrypted with the passphrase (scrypt
  recipient, work factor 16, that is 64 MiB, so phones can do it too) into
  `keys/group.key.age`. Its public key goes into the manifest.
- Device files are encrypted to the folder's X25519 recipient.
- The header of a device file has a second stanza `-> strawberrytag-proof`
  after the X25519 stanza. Its body is HMAC-SHA-256 of the file key, with the
  key HKDF-SHA-256(input: the 32 bytes of the folder's X25519 identity, no
  salt, info: `strawberrytag-sync/v1/proof`). It shows that the writer has
  the identity. A reader refuses a device file without a valid proof, and a
  device writes its own file again when the proof is missing. Other age
  implementations and older versions skip the stanza.
- A joining device decrypts `keys/group.key.age` with the passphrase and
  checks that the identity matches `recipient`.
- The identity is kept in the system keyring (desktop: the credentials
  manager, service `strawberrytagsync`; Android: encrypted with a key of
  the Android Keystore in the SharedPreferences `resume_sync`). Without a
  secure keyring it is only kept in memory.
- Readers accept scrypt work factors up to 20 (1 GiB); on Android a
  factor above 16 can fail for lack of memory.
- The passphrase and the identity are never written anywhere else and never
  synced. There is no recovery without the passphrase.
- A device that has the identity refuses a folder whose manifest says
  `"none"` now, and never encrypts its device file to a `recipient` that
  isn't the public key of its identity.

What the encryption does, and what not:

- Without the passphrase, the positions can't be read, and a device file
  that was changed is refused. A file that can't be decrypted is reported
  and changes nothing on the reading device.
- A device file that wasn't written with the key of the folder is refused.
  Devices with older versions have to be updated before their positions are
  taken over again.
- It doesn't show which of the devices with the key wrote a file, so only
  give the passphrase to devices and people you trust.
- A folder without encryption has none of this: whoever can change its files
  can change the positions.
- The names of the device folders, the number of devices, the file sizes and
  the times of the changes are visible.

Both apps check the song references and the head of the device files with the
same cases, `tests/data/sync/song-refs.json`.

Checking the desktop implementation against an independent one: the test
data `tests/data/sync/age-vectors.txt` was made with Python's
`cryptography` package and is decrypted by `sync_test`. Both apps also
decrypt the test files of the age project (`tests/data/sync/cctv-age/`)
and the files the other app encrypted (`tests/data/sync/interop/`). With
`STRAWBERRYTAG_SYNC_AGE_DUMP=<dir>`, `sync_test` writes encrypted files and
the identity into `<dir>` for decrypting them with another implementation.
