#include "include/UserRepository.h"
#include "include/DatabaseManager.h"
#include "../services/include/PasswordUtil.h"
#include <QSqlQuery>
#include <QSqlError>
#include <QDateTime>

static User fromQuery(QSqlQuery &q) {
    User u;
    u.id = q.value("id").toInt();
    u.username = q.value("username").toString();
    u.passwordHash = q.value("password_hash").toString();
    u.salt = q.value("salt").toString();
    u.fullName = q.value("full_name").toString();
    u.role = roleFromString(q.value("role").toString());
    u.active = q.value("active").toBool();
    u.createdAt = QDateTime::fromString(q.value("created_at").toString(), Qt::ISODate);
    return u;
}

std::optional<User> UserRepository::findByUsername(const QString &username) {
    QSqlQuery q(DatabaseManager::instance().readDb());
    q.prepare("SELECT * FROM users WHERE username = :u");
    q.bindValue(":u", username);
    if (q.exec() && q.next()) {
        return fromQuery(q);
    }
    return std::nullopt;
}

std::optional<User> UserRepository::authenticate(const QString &username, const QString &password) {
    auto userOpt = findByUsername(username);
    if (!userOpt.has_value()) return std::nullopt;
    User u = userOpt.value();
    if (!u.active) return std::nullopt;
    if (PasswordUtil::verifyPassword(password, u.salt, u.passwordHash)) {
        return u;
    }
    return std::nullopt;
}

QVector<User> UserRepository::all() {
    QVector<User> result;
    QSqlQuery q("SELECT * FROM users ORDER BY role, full_name", DatabaseManager::instance().readDb());
    while (q.next()) result.append(fromQuery(q));
    return result;
}

bool UserRepository::create(User &user, const QString &plainPassword) {
    user.salt = PasswordUtil::generateSalt();
    user.passwordHash = PasswordUtil::hashPassword(plainPassword, user.salt);
    user.createdAt = QDateTime::currentDateTime();

    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare(R"(
        INSERT INTO users (username, password_hash, salt, full_name, role, active, created_at)
        VALUES (:u, :h, :s, :f, :r, :a, :c) RETURNING id
    )");
    q.bindValue(":u", user.username);
    q.bindValue(":h", user.passwordHash);
    q.bindValue(":s", user.salt);
    q.bindValue(":f", user.fullName);
    q.bindValue(":r", roleToString(user.role));
    q.bindValue(":a", user.active);
    q.bindValue(":c", user.createdAt.toString(Qt::ISODate));

    const int newId = DatabaseManager::insertReturningId(q);
    if (newId < 0) return false;
    user.id = newId;
    return true;
}

bool UserRepository::update(const User &user) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare(R"(
        UPDATE users SET full_name = :f, role = :r, active = :a WHERE id = :id
    )");
    q.bindValue(":f", user.fullName);
    q.bindValue(":r", roleToString(user.role));
    q.bindValue(":a", user.active);
    q.bindValue(":id", user.id);
    return q.exec();
}

bool UserRepository::setActive(int userId, bool active) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("UPDATE users SET active = :a WHERE id = :id");
    q.bindValue(":a", active);
    q.bindValue(":id", userId);
    return q.exec();
}

bool UserRepository::remove(int userId) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("DELETE FROM users WHERE id = :id");
    q.bindValue(":id", userId);
    return q.exec() && q.numRowsAffected() == 1;
}

bool UserRepository::changePassword(int userId, const QString &newPassword) {
    QString salt = PasswordUtil::generateSalt();
    QString hash = PasswordUtil::hashPassword(newPassword, salt);
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("UPDATE users SET password_hash = :h, salt = :s WHERE id = :id");
    q.bindValue(":h", hash);
    q.bindValue(":s", salt);
    q.bindValue(":id", userId);
    return q.exec();
}

QByteArray UserRepository::photo(int userId) {
    QSqlQuery q(DatabaseManager::instance().readDb());
    q.prepare("SELECT photo FROM users WHERE id = :id");
    q.bindValue(":id", userId);
    return q.exec() && q.next() ? q.value(0).toByteArray() : QByteArray();
}

bool UserRepository::setPhoto(int userId, const QByteArray &jpeg) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("UPDATE users SET photo = :p WHERE id = :id");
    q.bindValue(":p", jpeg.isEmpty() ? QVariant(QMetaType(QMetaType::QByteArray)) : QVariant(jpeg));
    q.bindValue(":id", userId);
    return q.exec();
}
