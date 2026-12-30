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

#include <algorithm>
#include <cstring>
#include <vector>

#include <QByteArray>
#include <QList>
#include <QString>
#include <QCoreApplication>

#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/kdf.h>
#include <openssl/rand.h>

#include "syncage.h"

using namespace Qt::Literals::StringLiterals;

namespace SyncAge {

namespace {

constexpr char kVersionLine[] = "age-encryption.org/v1";
constexpr char kX25519Label[] = "age-encryption.org/v1/X25519";
constexpr char kScryptLabel[] = "age-encryption.org/v1/scrypt";
constexpr char kProofType[] = "strawberrytag-proof";
constexpr char kProofLabel[] = "strawberrytag-sync/v1/proof";
constexpr char kIdentityHrp[] = "age-secret-key-";
constexpr char kRecipientHrp[] = "age";
constexpr int kColumns = 64;
constexpr int kNonceSize = 16;
constexpr int kTagSize = 16;
constexpr int kChunkSize = 64 * 1024;
constexpr int kScryptSaltSize = 16;

QString Tr(const char *text) {
  return QCoreApplication::translate("SyncAge", text);
}

const uchar *U(const QByteArray &data) {
  return reinterpret_cast<const uchar*>(data.constData());
}

uchar *U(QByteArray &data) {
  return reinterpret_cast<uchar*>(data.data());
}

QByteArray RandomBytes(const int size) {
  QByteArray bytes(size, '\0');
  if (RAND_bytes(U(bytes), size) != 1) return QByteArray();
  return bytes;
}

// Base64 without padding, as age writes it. Decoding accepts only the canonical encoding.
QByteArray EncodeB64(const QByteArray &data) {
  return data.toBase64(QByteArray::Base64Encoding | QByteArray::OmitTrailingEquals);
}

bool DecodeB64(const QByteArray &text, QByteArray *data) {
  if (text.contains('=') || text.contains('\r') || text.contains(' ')) return false;
  const QByteArray::FromBase64Result result = QByteArray::fromBase64Encoding(text, QByteArray::Base64Encoding | QByteArray::AbortOnBase64DecodingErrors);
  if (!result) return false;
  if (EncodeB64(*result) != text) return false;
  *data = *result;
  return true;
}

// Bech32 (BIP 173), without the length limit, as age uses it.

constexpr char kBech32Charset[] = "qpzry9x8gf2tvdw0s3jn54khce6mua7l";

quint32 Bech32Polymod(const std::vector<quint8> &values) {
  static const quint32 generator[] = { 0x3b6a57b2, 0x26508e6d, 0x1ea119fa, 0x3d4233dd, 0x2a1462b3 };
  quint32 checksum = 1;
  for (const quint8 value : values) {
    const quint32 top = checksum >> 25;
    checksum = ((checksum & 0x1ffffff) << 5) ^ value;
    for (int i = 0; i < 5; ++i) {
      if ((top >> i) & 1) checksum ^= generator[i];
    }
  }
  return checksum;
}

std::vector<quint8> Bech32HrpExpand(const QByteArray &hrp) {
  std::vector<quint8> values;
  for (const char c : hrp) values.push_back(static_cast<quint8>(c) >> 5);
  values.push_back(0);
  for (const char c : hrp) values.push_back(static_cast<quint8>(c) & 31);
  return values;
}

bool ConvertBits(const std::vector<quint8> &in, const int from, const int to, const bool pad, std::vector<quint8> *out) {
  quint32 acc = 0;
  int bits = 0;
  const quint32 maxv = (1U << to) - 1;
  for (const quint8 value : in) {
    if ((value >> from) != 0) return false;
    acc = (acc << from) | value;
    bits += from;
    while (bits >= to) {
      bits -= to;
      out->push_back(static_cast<quint8>((acc >> bits) & maxv));
    }
  }
  if (pad) {
    if (bits > 0) out->push_back(static_cast<quint8>((acc << (to - bits)) & maxv));
  }
  else if (bits >= from || ((acc << (to - bits)) & maxv) != 0) {
    return false;
  }
  return true;
}

QString Bech32Encode(const QByteArray &hrp, const QByteArray &data) {

  std::vector<quint8> bytes(data.cbegin(), data.cend());
  std::vector<quint8> values;
  if (!ConvertBits(bytes, 8, 5, true, &values)) return QString();
  std::vector<quint8> check = Bech32HrpExpand(hrp);
  check.insert(check.end(), values.cbegin(), values.cend());
  check.insert(check.end(), 6, 0);
  const quint32 polymod = Bech32Polymod(check) ^ 1;
  for (int i = 0; i < 6; ++i) values.push_back(static_cast<quint8>((polymod >> (5 * (5 - i))) & 31));

  QByteArray result = hrp + '1';
  for (const quint8 value : values) result.append(kBech32Charset[value]);
  return QString::fromLatin1(result);

}

bool Bech32Decode(const QString &text, QByteArray *hrp, QByteArray *data) {

  const QByteArray latin = text.toLatin1();
  if (QString::fromLatin1(latin) != text) return false;
  const QByteArray lower = latin.toLower();
  if (latin != lower && latin != latin.toUpper()) return false;
  const qsizetype separator = lower.lastIndexOf('1');
  if (separator < 1 || separator + 7 > lower.size()) return false;
  *hrp = lower.left(separator);
  for (const char c : std::as_const(*hrp)) {
    if (c < 33 || c > 126) return false;
  }
  std::vector<quint8> values;
  for (qsizetype i = separator + 1; i < lower.size(); ++i) {
    if (lower[i] == '\0') return false;
    const char *position = std::strchr(kBech32Charset, lower[i]);
    if (!position) return false;
    values.push_back(static_cast<quint8>(position - kBech32Charset));
  }
  std::vector<quint8> check = Bech32HrpExpand(*hrp);
  check.insert(check.end(), values.cbegin(), values.cend());
  if (Bech32Polymod(check) != 1) return false;
  values.resize(values.size() - 6);
  std::vector<quint8> bytes;
  if (!ConvertBits(values, 5, 8, false, &bytes)) return false;
  *data = QByteArray(reinterpret_cast<const char*>(bytes.data()), static_cast<qsizetype>(bytes.size()));
  return true;

}

// OpenSSL primitives.

QByteArray X25519PublicKey(const QByteArray &secret) {

  if (secret.size() != kX25519KeySize) return QByteArray();
  EVP_PKEY *pkey = EVP_PKEY_new_raw_private_key(EVP_PKEY_X25519, nullptr, U(secret), static_cast<size_t>(secret.size()));
  if (!pkey) return QByteArray();
  QByteArray result(kX25519KeySize, '\0');
  size_t length = static_cast<size_t>(result.size());
  const bool ok = EVP_PKEY_get_raw_public_key(pkey, U(result), &length) == 1 && length == kX25519KeySize;
  EVP_PKEY_free(pkey);
  return ok ? result : QByteArray();

}

QByteArray X25519(const QByteArray &secret, const QByteArray &peer_public) {

  if (secret.size() != kX25519KeySize || peer_public.size() != kX25519KeySize) return QByteArray();
  EVP_PKEY *pkey = EVP_PKEY_new_raw_private_key(EVP_PKEY_X25519, nullptr, U(secret), kX25519KeySize);
  EVP_PKEY *peer = EVP_PKEY_new_raw_public_key(EVP_PKEY_X25519, nullptr, U(peer_public), kX25519KeySize);
  EVP_PKEY_CTX *ctx = pkey ? EVP_PKEY_CTX_new(pkey, nullptr) : nullptr;
  QByteArray shared(kX25519KeySize, '\0');
  size_t length = static_cast<size_t>(shared.size());
  bool ok = ctx && peer && EVP_PKEY_derive_init(ctx) == 1 && EVP_PKEY_derive_set_peer(ctx, peer) == 1 && EVP_PKEY_derive(ctx, U(shared), &length) == 1 && length == kX25519KeySize;
  EVP_PKEY_CTX_free(ctx);
  EVP_PKEY_free(peer);
  EVP_PKEY_free(pkey);
  if (ok && std::all_of(shared.cbegin(), shared.cend(), [](const char c) { return c == '\0'; })) ok = false;
  return ok ? shared : QByteArray();

}

QByteArray Hkdf(const QByteArray &ikm, const QByteArray &salt, const QByteArray &info, const int size = 32) {

  EVP_PKEY_CTX *ctx = EVP_PKEY_CTX_new_id(EVP_PKEY_HKDF, nullptr);
  if (!ctx) return QByteArray();
  QByteArray out(size, '\0');
  size_t length = static_cast<size_t>(size);
  bool ok = EVP_PKEY_derive_init(ctx) == 1 && EVP_PKEY_CTX_set_hkdf_md(ctx, EVP_sha256()) == 1 && EVP_PKEY_CTX_set1_hkdf_key(ctx, U(ikm), static_cast<int>(ikm.size())) == 1 && EVP_PKEY_CTX_add1_hkdf_info(ctx, U(info), static_cast<int>(info.size())) == 1;
  // An empty salt is the same as no salt: HMAC pads both to the block size with zeros.
  if (ok && !salt.isEmpty()) ok = EVP_PKEY_CTX_set1_hkdf_salt(ctx, U(salt), static_cast<int>(salt.size())) == 1;
  ok = ok && EVP_PKEY_derive(ctx, U(out), &length) == 1 && length == static_cast<size_t>(size);
  EVP_PKEY_CTX_free(ctx);
  return ok ? out : QByteArray();

}

QByteArray HmacSha256(const QByteArray &key, const QByteArray &data) {
  QByteArray out(32, '\0');
  unsigned int length = 32;
  if (!HMAC(EVP_sha256(), key.constData(), static_cast<int>(key.size()), U(data), static_cast<size_t>(data.size()), U(out), &length) || length != 32) return QByteArray();
  return out;
}

// ChaCha20-Poly1305 (RFC 8439), the tag is appended to the ciphertext.
QByteArray Seal(const QByteArray &key, const QByteArray &nonce, const QByteArray &plaintext) {

  EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
  if (!ctx) return QByteArray();
  QByteArray out(plaintext.size() + kTagSize, '\0');
  int length = 0;
  int final_length = 0;
  bool ok = EVP_EncryptInit_ex(ctx, EVP_chacha20_poly1305(), nullptr, U(key), U(nonce)) == 1;
  if (ok && !plaintext.isEmpty()) ok = EVP_EncryptUpdate(ctx, U(out), &length, U(plaintext), static_cast<int>(plaintext.size())) == 1;
  ok = ok && EVP_EncryptFinal_ex(ctx, U(out) + length, &final_length) == 1 && length + final_length == plaintext.size();
  ok = ok && EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_AEAD_GET_TAG, kTagSize, U(out) + plaintext.size()) == 1;
  EVP_CIPHER_CTX_free(ctx);
  return ok ? out : QByteArray();

}

bool Open(const QByteArray &key, const QByteArray &nonce, const QByteArray &ciphertext, QByteArray *plaintext) {

  if (ciphertext.size() < kTagSize) return false;
  const qsizetype size = ciphertext.size() - kTagSize;
  EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
  if (!ctx) return false;
  QByteArray out(size, '\0');
  QByteArray tag = ciphertext.right(kTagSize);
  int length = 0;
  int final_length = 0;
  bool ok = EVP_DecryptInit_ex(ctx, EVP_chacha20_poly1305(), nullptr, U(key), U(nonce)) == 1;
  if (ok && size > 0) ok = EVP_DecryptUpdate(ctx, U(out), &length, U(ciphertext), static_cast<int>(size)) == 1;
  ok = ok && EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_AEAD_SET_TAG, kTagSize, U(tag)) == 1;
  ok = ok && EVP_DecryptFinal_ex(ctx, U(out) + length, &final_length) > 0 && length + final_length == size;
  EVP_CIPHER_CTX_free(ctx);
  if (ok) *plaintext = out;
  return ok;

}

QByteArray Scrypt(const QString &passphrase, const QByteArray &salt, const int log_n) {

  const QByteArray password = passphrase.toUtf8();
  const QByteArray full_salt = QByteArray(kScryptLabel) + salt;
  const quint64 n = 1ULL << log_n;
  const quint64 max_memory = 2ULL * 128ULL * 8ULL * n + (1ULL << 20);
  QByteArray key(32, '\0');
  if (EVP_PBE_scrypt(password.constData(), static_cast<size_t>(password.size()), U(full_salt), static_cast<size_t>(full_salt.size()), n, 8, 1, max_memory, U(key), static_cast<size_t>(key.size())) != 1) return QByteArray();
  return key;

}

QByteArray ZeroNonce() {
  return QByteArray(12, '\0');
}

// The format.

struct Stanza {
  QList<QByteArray> args;  // The type is args[0].
  QByteArray body;
};

QByteArray EncodeStanza(const Stanza &stanza) {

  QByteArray text = "-> " + stanza.args.join(' ') + '\n';
  const QByteArray body = EncodeB64(stanza.body);
  qsizetype position = 0;
  while (body.size() - position >= kColumns) {
    text += body.mid(position, kColumns) + '\n';
    position += kColumns;
  }
  text += body.mid(position) + '\n';
  return text;

}

struct Header {
  QList<Stanza> stanzas;
  QByteArray mac;
  QByteArray mac_input;  // The header up to and including "---".
  qsizetype payload_offset = 0;
};

bool ParseHeader(const QByteArray &data, Header *header, QString *error) {

  qsizetype position = 0;
  auto next_line = [&data, &position](QByteArray *line) {
    const qsizetype end = data.indexOf('\n', position);
    if (end < 0) return false;
    *line = data.mid(position, end - position);
    position = end + 1;
    return true;
  };

  QByteArray line;
  if (!next_line(&line) || line != kVersionLine) {
    if (error) *error = Tr("The file is not encrypted with age version 1.");
    return false;
  }

  while (true) {
    const qsizetype line_start = position;
    if (!next_line(&line)) {
      if (error) *error = Tr("The encrypted file is incomplete.");
      return false;
    }
    if (line.startsWith("--- ")) {
      header->mac_input = data.left(line_start + 3);
      if (!DecodeB64(line.mid(4), &header->mac) || header->mac.size() != 32) {
        if (error) *error = Tr("The encrypted file is damaged.");
        return false;
      }
      header->payload_offset = position;
      return true;
    }
    if (!line.startsWith("-> ")) {
      if (error) *error = Tr("The encrypted file is damaged.");
      return false;
    }
    Stanza stanza;
    stanza.args = line.mid(3).split(' ');
    for (const QByteArray &arg : std::as_const(stanza.args)) {
      // Arguments are visible ASCII characters only (VCHAR), as the age specification requires.
      if (arg.isEmpty() || std::any_of(arg.cbegin(), arg.cend(), [](const char c) { return static_cast<uchar>(c) < 33 || static_cast<uchar>(c) > 126; })) {
        if (error) *error = Tr("The encrypted file is damaged.");
        return false;
      }
    }
    QByteArray body_text;
    while (true) {
      if (!next_line(&line) || line.size() > kColumns) {
        if (error) *error = Tr("The encrypted file is damaged.");
        return false;
      }
      body_text += line;
      if (line.size() < kColumns) break;
    }
    if (!DecodeB64(body_text, &stanza.body)) {
      if (error) *error = Tr("The encrypted file is damaged.");
      return false;
    }
    header->stanzas << stanza;
  }

}

QByteArray EncryptWithStanzas(const QByteArray &plaintext, const QByteArray &file_key, const QList<Stanza> &stanzas) {

  QByteArray header = QByteArray(kVersionLine) + '\n';
  for (const Stanza &stanza : stanzas) header += EncodeStanza(stanza);
  header += "---";
  const QByteArray mac_key = Hkdf(file_key, QByteArray(), "header");
  const QByteArray mac = HmacSha256(mac_key, header);
  const QByteArray nonce = RandomBytes(kNonceSize);
  const QByteArray payload_key = Hkdf(file_key, nonce, "payload");
  if (mac_key.isEmpty() || mac.isEmpty() || nonce.isEmpty() || payload_key.isEmpty()) return QByteArray();

  QByteArray out = header + ' ' + EncodeB64(mac) + '\n' + nonce;
  quint64 counter = 0;
  qsizetype position = 0;
  do {
    const qsizetype size = std::min<qsizetype>(kChunkSize, plaintext.size() - position);
    const bool last = position + size >= plaintext.size();
    QByteArray chunk_nonce(12, '\0');
    for (int i = 0; i < 8; ++i) chunk_nonce[10 - i] = static_cast<char>((counter >> (8 * i)) & 0xff);
    chunk_nonce[11] = last ? '\x01' : '\x00';
    const QByteArray sealed = Seal(payload_key, chunk_nonce, plaintext.mid(position, size));
    if (sealed.isEmpty()) return QByteArray();
    out += sealed;
    position += size;
    ++counter;
    if (last) break;
  } while (true);

  return out;

}

bool DecryptPayload(const QByteArray &data, const Header &header, const QByteArray &file_key, QByteArray *plaintext, QString *error) {

  const QByteArray mac_key = Hkdf(file_key, QByteArray(), "header");
  const QByteArray mac = HmacSha256(mac_key, header.mac_input);
  if (mac.size() != header.mac.size() || CRYPTO_memcmp(mac.constData(), header.mac.constData(), static_cast<size_t>(mac.size())) != 0) {
    if (error) *error = Tr("The encrypted file was changed or is damaged.");
    return false;
  }

  if (data.size() < header.payload_offset + kNonceSize + kTagSize) {
    if (error) *error = Tr("The encrypted file is incomplete.");
    return false;
  }
  const QByteArray nonce = data.mid(header.payload_offset, kNonceSize);
  const QByteArray payload_key = Hkdf(file_key, nonce, "payload");
  qsizetype position = header.payload_offset + kNonceSize;
  QByteArray out;
  quint64 counter = 0;
  while (true) {
    const qsizetype remaining = data.size() - position;
    const qsizetype size = std::min<qsizetype>(kChunkSize + kTagSize, remaining);
    const bool last = remaining <= kChunkSize + kTagSize;
    QByteArray chunk_nonce(12, '\0');
    for (int i = 0; i < 8; ++i) chunk_nonce[10 - i] = static_cast<char>((counter >> (8 * i)) & 0xff);
    chunk_nonce[11] = last ? '\x01' : '\x00';
    QByteArray chunk;
    if (size < kTagSize || !Open(payload_key, chunk_nonce, data.mid(position, size), &chunk)) {
      if (error) *error = Tr("The encrypted file was changed or is damaged.");
      return false;
    }
    // Only an empty file has an empty last chunk.
    if (last && chunk.isEmpty() && counter > 0) {
      if (error) *error = Tr("The encrypted file is damaged.");
      return false;
    }
    out += chunk;
    position += size;
    ++counter;
    if (last) break;
  }

  *plaintext = out;
  return true;

}

// Only someone who has the identity can make it for the file key, and only who made or decrypted the file knows the file key.
// The file key authenticates the rest of the file, so the proof can't be moved to another file.
QByteArray Proof(const QByteArray &identity, const QByteArray &file_key) {
  const QByteArray key = Hkdf(identity, QByteArray(), kProofLabel);
  return key.isEmpty() ? QByteArray() : HmacSha256(key, file_key);
}

bool HasProof(const Header &header, const QByteArray &identity, const QByteArray &file_key) {

  const QByteArray proof = Proof(identity, file_key);
  if (proof.isEmpty()) return false;
  return std::any_of(header.stanzas.cbegin(), header.stanzas.cend(), [&proof](const Stanza &stanza) {
    return stanza.args.size() == 1 && stanza.args.first() == kProofType && stanza.body.size() == proof.size() && CRYPTO_memcmp(stanza.body.constData(), proof.constData(), static_cast<size_t>(proof.size())) == 0;
  });

}

QByteArray EncryptToX25519(const QByteArray &plaintext, const QByteArray &recipient, const QByteArray &proof_identity) {

  if (recipient.size() != kX25519KeySize) return QByteArray();
  const QByteArray file_key = RandomBytes(kFileKeySize);
  const QByteArray ephemeral = RandomBytes(kX25519KeySize);
  const QByteArray ephemeral_public = X25519PublicKey(ephemeral);
  const QByteArray shared = X25519(ephemeral, recipient);
  if (file_key.isEmpty() || ephemeral_public.isEmpty() || shared.isEmpty()) return QByteArray();
  const QByteArray wrap_key = Hkdf(shared, ephemeral_public + recipient, kX25519Label);
  Stanza stanza;
  stanza.args << "X25519" << EncodeB64(ephemeral_public);
  stanza.body = Seal(wrap_key, ZeroNonce(), file_key);
  if (wrap_key.isEmpty() || stanza.body.isEmpty()) return QByteArray();
  QList<Stanza> stanzas;
  stanzas << stanza;
  if (!proof_identity.isEmpty()) {
    Stanza proof;
    proof.args << kProofType;
    proof.body = Proof(proof_identity, file_key);
    if (proof.body.isEmpty()) return QByteArray();
    stanzas << proof;
  }
  return EncryptWithStanzas(plaintext, file_key, stanzas);

}

bool DecryptX25519(const QByteArray &ciphertext, const QByteArray &identity, const bool needs_proof, QByteArray *plaintext, QString *error) {

  Header header;
  if (!ParseHeader(ciphertext, &header, error)) return false;
  const QByteArray own_public = X25519PublicKey(identity);
  if (own_public.isEmpty()) {
    if (error) *error = Tr("The key is invalid.");
    return false;
  }

  for (const Stanza &stanza : std::as_const(header.stanzas)) {
    if (stanza.args.first() == "scrypt") {
      if (error) *error = Tr("The file is encrypted with a passphrase.");
      return false;
    }
  }

  for (const Stanza &stanza : std::as_const(header.stanzas)) {
    if (stanza.args.first() != "X25519") continue;
    QByteArray ephemeral_public;
    if (stanza.args.size() != 2 || !DecodeB64(stanza.args[1], &ephemeral_public) || ephemeral_public.size() != kX25519KeySize || stanza.body.size() != kFileKeySize + kTagSize) {
      if (error) *error = Tr("The encrypted file is damaged.");
      return false;
    }
    const QByteArray shared = X25519(identity, ephemeral_public);
    if (shared.isEmpty()) continue;
    const QByteArray wrap_key = Hkdf(shared, ephemeral_public + own_public, kX25519Label);
    QByteArray file_key;
    if (Open(wrap_key, ZeroNonce(), stanza.body, &file_key) && file_key.size() == kFileKeySize) {
      if (needs_proof && !HasProof(header, identity, file_key)) {
        if (error) *error = Tr("The file has no proof that it was written with the key of the sync folder. Update Quavel on the device which wrote it, or delete the folder of the device when it isn't used anymore.");
        return false;
      }
      return DecryptPayload(ciphertext, header, file_key, plaintext, error);
    }
  }

  if (error) *error = Tr("The file is encrypted with another key.");
  return false;

}

}  // namespace

QByteArray NewIdentity() {
  return RandomBytes(kX25519KeySize);
}

QByteArray RecipientOf(const QByteArray &identity) {
  return X25519PublicKey(identity);
}

QString EncodeIdentity(const QByteArray &identity) {
  if (identity.size() != kX25519KeySize) return QString();
  return Bech32Encode(kIdentityHrp, identity).toUpper();
}

QByteArray DecodeIdentity(const QString &text) {
  QByteArray hrp;
  QByteArray data;
  if (!Bech32Decode(text.trimmed(), &hrp, &data) || hrp != kIdentityHrp || data.size() != kX25519KeySize) return QByteArray();
  return data;
}

QString EncodeRecipient(const QByteArray &recipient) {
  if (recipient.size() != kX25519KeySize) return QString();
  return Bech32Encode(kRecipientHrp, recipient);
}

QByteArray DecodeRecipient(const QString &text) {
  QByteArray hrp;
  QByteArray data;
  if (!Bech32Decode(text.trimmed(), &hrp, &data) || hrp != kRecipientHrp || data.size() != kX25519KeySize) return QByteArray();
  return data;
}

QByteArray EncryptToRecipient(const QByteArray &plaintext, const QByteArray &recipient) {
  return EncryptToX25519(plaintext, recipient, QByteArray());
}

QByteArray EncryptWithProof(const QByteArray &plaintext, const QByteArray &identity) {
  if (identity.size() != kX25519KeySize) return QByteArray();
  return EncryptToX25519(plaintext, X25519PublicKey(identity), identity);
}

QByteArray EncryptWithPassphrase(const QByteArray &plaintext, const QString &passphrase, const int log_n) {

  if (passphrase.isEmpty() || log_n < 1 || log_n > kMaxScryptLogN) return QByteArray();
  const QByteArray file_key = RandomBytes(kFileKeySize);
  const QByteArray salt = RandomBytes(kScryptSaltSize);
  if (file_key.isEmpty() || salt.isEmpty()) return QByteArray();
  const QByteArray wrap_key = Scrypt(passphrase, salt, log_n);
  if (wrap_key.isEmpty()) return QByteArray();
  Stanza stanza;
  stanza.args << "scrypt" << EncodeB64(salt) << QByteArray::number(log_n);
  stanza.body = Seal(wrap_key, ZeroNonce(), file_key);
  if (stanza.body.isEmpty()) return QByteArray();
  return EncryptWithStanzas(plaintext, file_key, QList<Stanza>() << stanza);

}

bool DecryptWithIdentity(const QByteArray &ciphertext, const QByteArray &identity, QByteArray *plaintext, QString *error) {
  return DecryptX25519(ciphertext, identity, false, plaintext, error);
}

bool DecryptWithProof(const QByteArray &ciphertext, const QByteArray &identity, QByteArray *plaintext, QString *error) {
  return DecryptX25519(ciphertext, identity, true, plaintext, error);
}

bool DecryptWithPassphrase(const QByteArray &ciphertext, const QString &passphrase, QByteArray *plaintext, QString *error) {

  Header header;
  if (!ParseHeader(ciphertext, &header, error)) return false;
  if (header.stanzas.size() != 1 || header.stanzas.first().args.first() != "scrypt") {
    if (error) *error = Tr("The file is not encrypted with a passphrase.");
    return false;
  }
  const Stanza &stanza = header.stanzas.first();
  QByteArray salt;
  bool ok_log_n = false;
  const int log_n = stanza.args.size() == 3 ? stanza.args[2].toInt(&ok_log_n) : 0;
  if (stanza.args.size() != 3 || !DecodeB64(stanza.args[1], &salt) || salt.size() != kScryptSaltSize || !ok_log_n || QByteArray::number(log_n) != stanza.args[2] || stanza.body.size() != kFileKeySize + kTagSize) {
    if (error) *error = Tr("The encrypted file is damaged.");
    return false;
  }
  if (log_n < 1 || log_n > kMaxScryptLogN) {
    if (error) *error = Tr("The encrypted file needs too much memory to decrypt.");
    return false;
  }
  const QByteArray wrap_key = Scrypt(passphrase, salt, log_n);
  QByteArray file_key;
  if (wrap_key.isEmpty() || !Open(wrap_key, ZeroNonce(), stanza.body, &file_key) || file_key.size() != kFileKeySize) {
    if (error) *error = Tr("The passphrase is wrong.");
    return false;
  }
  return DecryptPayload(ciphertext, header, file_key, plaintext, error);

}

bool IsAgeFile(const QByteArray &data) {
  return data.startsWith(QByteArray(QByteArray(kVersionLine) + '\n'));
}

}  // namespace SyncAge
