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

#ifndef SYNCAGE_H
#define SYNCAGE_H

#include <QByteArray>
#include <QString>

// The age file encryption format, version 1 (https://c2sp.org/age), with the X25519 and the scrypt recipient types, on top of OpenSSL.
// Files written here can be decrypted with the age and rage command line tools, and the other way round.
namespace SyncAge {

constexpr int kFileKeySize = 16;
constexpr int kX25519KeySize = 32;
// Work factor of new scrypt stanzas (64 MiB, so phones can decrypt the key file of the sync folder too) and the highest one accepted when decrypting (1 GiB).
constexpr int kScryptLogN = 16;
constexpr int kMaxScryptLogN = 20;

// A new random X25519 identity (secret key).
QByteArray NewIdentity();
// The public key (recipient) of an identity, empty on error.
QByteArray RecipientOf(const QByteArray &identity);

// "AGE-SECRET-KEY-1…" and "age1…" (Bech32), the encodings of the age tool.
QString EncodeIdentity(const QByteArray &identity);
QByteArray DecodeIdentity(const QString &text);
QString EncodeRecipient(const QByteArray &recipient);
QByteArray DecodeRecipient(const QString &text);

// Encrypts to one X25519 recipient. Returns an empty array on error.
QByteArray EncryptToRecipient(const QByteArray &plaintext, const QByteArray &recipient);
// Encrypts to the own public key, with a proof that the writer has the identity, so not only the public key. Returns an empty array on error.
// The proof is a stanza of its own type, which the age tools and older versions skip.
QByteArray EncryptWithProof(const QByteArray &plaintext, const QByteArray &identity);
// Encrypts with a passphrase (scrypt recipient). Returns an empty array on error.
QByteArray EncryptWithPassphrase(const QByteArray &plaintext, const QString &passphrase, const int log_n = kScryptLogN);

// Decrypts with an X25519 identity. Returns false and sets error when the file is not for the identity, damaged or changed.
bool DecryptWithIdentity(const QByteArray &ciphertext, const QByteArray &identity, QByteArray *plaintext, QString *error = nullptr);
// The same, but refuses a file without a valid proof of EncryptWithProof.
bool DecryptWithProof(const QByteArray &ciphertext, const QByteArray &identity, QByteArray *plaintext, QString *error = nullptr);
// Decrypts a file encrypted with a passphrase.
bool DecryptWithPassphrase(const QByteArray &ciphertext, const QString &passphrase, QByteArray *plaintext, QString *error = nullptr);

// Whether data starts like an age file.
bool IsAgeFile(const QByteArray &data);

}  // namespace SyncAge

#endif  // SYNCAGE_H
