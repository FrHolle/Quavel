# Encrypted files of desktop and Android

Files encrypted by the desktop (`desktop-*`) and by the Android app
(`android-*`). Each side decrypts the files of the other (desktop:
`SyncInteropTest` in `tests/src/sync_test.cpp`, Android: `InteropTest.kt`),
and its own, so files written by older versions stay readable. The device
files in the folders have the proof stanza of `docs/sync-format-v1.md`;
device files without it, from versions before it, are refused.

- `identity.txt`: the X25519 identity the `*-x25519-<size>.age` files are
  encrypted to. The plaintext is the byte pattern `(i * 7) & 0xff` of the
  given size: empty, exactly one full chunk, and three chunks.
- `*-scrypt.age`: the same pattern, 70000 bytes, encrypted with the
  passphrase `correct horse battery`, work factor 10.
- `*-folder/`: a whole encrypted sync folder, set up with the passphrase
  `interop folder passphrase` (work factor 16, as the apps do it). The
  desktop folder has a device file of device `aaaa…`, the Android folder one
  of device `bbbb…`, both with the records `InteropRecords` /
  `records` of the tests.

To write the files of one side again, run its writing test with the
environment variable `STRAWBERRYTAG_SYNC_INTEROP_WRITE` set (to any value):
`SyncInteropTest.WritesDesktopFiles` on the desktop, `writesAndroidFiles` in
`InteropTest.kt` on Android. Only do this for a reason (a new file to
cover), never to make a failing test pass: a file that can't be decrypted
anymore means older files and folders can't be either.
