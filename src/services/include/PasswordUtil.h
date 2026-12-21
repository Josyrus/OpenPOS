#pragma once
#include <QString>
#include <QCryptographicHash>
#include <QUuid>
#include <openssl/crypto.h>
#include <openssl/evp.h>

namespace PasswordUtil {

// PBKDF2: lento a propósito (~decenas de ms). Con un solo SHA-256, quien copie pos.db probaría miles de millones por segundo.
constexpr int Iterations = 100000;
constexpr const char *Prefix = "pbkdf2$";

inline QString generateSalt() {
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

inline QString hashPassword(const QString &password, const QString &salt) {
    const QByteArray pw = password.toUtf8(), s = salt.toUtf8();
    unsigned char out[32];
    PKCS5_PBKDF2_HMAC(pw.constData(), int(pw.size()), reinterpret_cast<const unsigned char *>(s.constData()), int(s.size()),
                      Iterations, EVP_sha256(), sizeof out, out);
    return Prefix + QByteArray(reinterpret_cast<const char *>(out), sizeof out).toHex();
}

// Guardada antes de PBKDF2: se acepta y se vuelve a guardar con PBKDF2 al iniciar sesión.
inline bool isLegacy(const QString &hash) { return !hash.startsWith(Prefix); }

inline bool verifyPassword(const QString &password, const QString &salt, const QString &expectedHash) {
    const QByteArray got = (isLegacy(expectedHash) ? QString(QCryptographicHash::hash((password + salt).toUtf8(), QCryptographicHash::Sha256).toHex())
                                                   : hashPassword(password, salt)).toLatin1();
    const QByteArray want = expectedHash.toLatin1();
    return got.size() == want.size() && CRYPTO_memcmp(got.constData(), want.constData(), got.size()) == 0; // sin delatar por el tiempo
}

} // namespace PasswordUtil
