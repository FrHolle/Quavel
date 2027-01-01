# Tag changes in the sync folder, version 1

Every device offers the tag changes that were made on it. The others find the
songs in their own collection, show what would change, and take over what the
user confirms. This works in all directions, there is no main device. Music
files and cover images are never transferred.

The layout of the folder, the head of a file, the song reference, the clock and
the encryption are described in `sync-format-v1.md`. Desktop and Android must
follow this document exactly: `src/sync/tagchangerules.*` and
`src/sync/tagchangelist.*`, on Android `TagChangeRules.kt` and
`TagChangeList.kt`. Both are tested with `tests/data/sync/tag-rules.json`.

## Files

```
devices/<device id>/tags.json[.age]        changes offered by this device
devices/<device id>/tags-ack.json[.age]    what this device did with the changes of the others
```

### tags

`format` is `strawberrytag-sync-tags`.

```json
{
  "records": [{
    "id": ["<32 lowercase hex digits>"],
    "song": {"k": ["meta:new", "meta:old"], "f": ["album/new.mp3", "album/old.mp3"],
             "title": "New", "artist": "Band", "ms": 182000},
    "fields": {
      "title": {"new": ["New"], "old": [["Old"]], "v": {"<device id>": "<t>"}},
      "genre": {"new": ["Pop", "Rock"], "old": [["Rock"]],
                "v": {"<device id>": "<t>", "<other device id>": "<t>"}}
    },
    "cover": {"change": "set", "t": "<t>"}
  }]
}
```

- One record for each song, with one version for each changed field.
- `id`: random, made by the first device that changes the song. Others take it
  over when they know which song it is. When devices made one independently,
  all of them count, at most 8.
- `new`: all values of the field. An empty list means the field is removed.
- `old`: the values it replaced, the original one first, then the later ones,
  at most 8. When there are more, the ones after the original are dropped
  first. Missing when the old value couldn't be read.
- `v`: the **stamp**, the last change of each device that is included in the
  version. Each `t` must have the device ID it's listed under, and the device
  of the file must be one of them.
- `cover`: only a hint that the cover was `set` or `removed`.

### tags-ack

`format` is `strawberrytag-sync-tags-ack`. A device writes this file as soon as
tags are synced on it, also without records.

```json
{
  "records": [{
    "device": "<device id of the change>", "id": "<id of the record>",
    "fields": {"title": {"v": {"<device id>": "<t>"}, "result": "applied"}}
  }]
}
```

`result` is `applied` (the value is here), `superseded` (replaced by a later
version) or `declined` (not wanted on this device). It counts only for the
version with this stamp. Any other result is no acknowledgement.

### Fields

`title`, `artist`, `album`, `albumartist`, `position`, `year`, `genre`,
`composer`, `performer`, `grouping`, `comment`, `lyrics`, `synced_lyrics`,
`filename`.

Values are compared and written in this form:

- Unicode NFC, line ends as `\n`, without spaces, tabs and line ends around the
  text. Empty values are left out. Upper and lower case and the order of the
  values count.
- `position`: always two values, the track and the disc, an empty text for a
  missing one. They are one field, because a mix of the numbers of two devices
  would be a wrong position. Only the number before a `/`, without leading
  zeros, 0 is no number.
- `year`: one value with the year only. A full date with the same year is the
  same value.
- `lyrics`, `synced_lyrics`: at most one value.
- `filename`: one value, the name without folder and extension.

A text that isn't a year or a number there is compared as it is, but it's not
written to the folder.

### Limits

| | Limit |
|---|---|
| Records in `tags` | 5000, otherwise the file is refused |
| Values of a field | 64 |
| `lyrics`, `synced_lyrics` | 1 MiB as UTF-8 |
| Other fields | 16 KiB as UTF-8, all values together |
| Devices in a stamp | 64 |

- A record with a damaged `id`, `song` or field name is left out.
- A damaged field is left out, the other fields of the record count. Damaged
  are also control characters other than line end and tab, unpaired surrogates,
  and a `filename` that is `.` or `..` or has a `/`, `\`, line end or tab.
- A field this version doesn't know is shown as not supported and not
  acknowledged.

## Stamps

A stamp **contains** another one when it has the same or a later `t` for every
device of the other one. Only timestamps of the same device are compared, so a
wrong clock changes nothing.

Comparing values isn't enough: when a device took over B for A and the user sets
A again, the old change from A to B would fit once more.

Every device remembers for each changed field the value it knows, the stamp,
and the versions that were declined. It keeps them after the change was removed
from the folder.

## Rules for a field

1. A version is done when the own stamp contains its stamp, or the stamp of a
   declined version does. The same stamp with another value is not done.
2. A version is dropped when the stamp of another open version contains its
   stamp and isn't equal.
3. For the remaining versions, the first line that fits counts:

| Situation | Result |
|---|---|
| No version remains | nothing to do |
| All versions have the value that is in the file | **merge**: join the stamps, without asking |
| The file has another value than the one this device knows | **conflict** |
| The versions have different values | **conflict** |
| The field has a stamp here, and one version contains it | **successor** |
| The field has no stamp here, and the value in the file is in `old` of a version | **successor** |
| Anything else | **conflict** |

Nothing is written without being shown first. A successor is selected in
advance when the song was found for sure, a conflict never is.

A stamp that has a later `t` for the reading device than that device ever made
is false. That `t` is replaced by the last own one. The version can't be a
successor and doesn't drop another version in step 2.

### What changes the stamp

| Event | Stamp | Offered by this device |
|---|---|---|
| The user changes the field | own stamp, with a new own `t` | yes |
| Conflict decided for all devices, with any value | own stamp and the stamps of all shown versions, with a new own `t` | yes |
| Merge or successor taken over | own stamp and the stamps of the versions | only if it offered the same value before |
| Declined | unchanged, the stamp of the version is remembered as declined | unchanged |
| Saving a version of another device is undone | as before saving | as before saving |
| Saving an own change is undone | own stamp, with a new own `t` | yes |

- A conflict decided for all devices is a successor on the others, so it's
  decided only once. When two devices decide at the same time, equal values are
  merged, and different ones are a conflict again.
- A later own change after declining is a conflict on the other device. Its
  value isn't lost there without asking.
- An own change may have been taken over elsewhere before it's undone, so going
  back is a change as well.
- A change made by another program is never offered. It's unknown whether it was
  intended or an older copy of the file.

### Recording

- What counts is what is in the file after writing, not what was entered. When
  only the tags or only the name could be written, only that is offered.
- A value that can't be written to the folder is not offered, and neither is the
  one before it.
- Files with one field for both kinds of lyrics: a text with times is
  `synced_lyrics`, any other is `lyrics`. When one replaces the other, the other
  one doesn't count as removed.
- `performer` is offered for Vorbis comments only, in other formats the apps
  use different fields.
- The desktop offers a new file name only when the tag table renamed the file,
  not when files were organized by a pattern. Lyrics that are stored in the
  database or in a file of their own are not offered.
- A device with a new device ID offers only the changes that it never wrote to
  the folder. The old folder still offers the others.
- When not everything fits into a file, the oldest changes go first.

## Cleaning up

- A version is removed from `tags` when all other devices that have a
  `tags-ack` file acknowledged it, or when it's no longer the own one.
- When at least one device acknowledged it, it's removed after 90 days.
- Without any acknowledgement it stays.
- The hint about the cover has no acknowledgement, it's removed after 30 days.
- When saving a version of another device is undone, this device keeps the
  version until it's decided, also after it was removed from the folder.
- An acknowledgement is removed when its record is gone from a file that could
  be read.
