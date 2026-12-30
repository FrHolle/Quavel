# Strawberrytag sync format, version 1

Syncs the resume positions of audiobooks, radio plays and podcasts
(`src/resume/`, Android `strawberrytag.android.resume`) between devices.
Nothing else is synced. Desktop and Android must follow this document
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

Checking the desktop implementation against an independent one: the test
data `tests/data/sync/age-vectors.txt` was made with Python's
`cryptography` package and is decrypted by `sync_test`. Both apps also
decrypt the test files of the age project (`tests/data/sync/cctv-age/`)
and the files the other app encrypted (`tests/data/sync/interop/`). With
`STRAWBERRYTAG_SYNC_AGE_DUMP=<dir>`, `sync_test` writes encrypted files and
the identity into `<dir>` for decrypting them with another implementation.
