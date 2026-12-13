#pragma once
#include <QString>
#include <QCryptographicHash>
#include <QUuid>

namespace PasswordUtil {

inline QString generateSalt() {
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

inline QString hashPassword(const QString &password, const QString &salt) {
    QByteArray data = (password + salt).toUtf8();
    return QString(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
}

inline bool verifyPassword(const QString &password, const QString &salt, const QString &expectedHash) {
    return hashPassword(password, salt) == expectedHash;
}

} // namespace PasswordUtil
