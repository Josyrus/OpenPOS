#include "include/UserRepository.h"
#include "include/DatabaseManager.h"
#include "../services/include/PasswordUtil.h"
#include "../services/include/AttemptLock.h"
#include <QObject>
#include <QSqlQuery>
#include <QSqlError>
#include <QDateTime>

// El rol: nombre y permisos de la tabla roles.
static const QString Select = "SELECT u.*, r.name AS role_name, r.permissions AS role_perms FROM users u LEFT JOIN roles r ON r.id = u.role_id";

// users.role (para versiones anteriores) y role_id; el admin no lleva rol personalizado.
static void bindRole(QSqlQuery &q, const User &user) {
    q.bindValue(":r", roleToString(user.isAdmin() || user.roleId < 0 ? user.role : legacyRole(user.perms)));
    q.bindValue(":rid", user.isAdmin() || user.roleId < 0 ? QVariant(QMetaType(QMetaType::Int)) : QVariant(user.roleId));
}

static User fromQuery(QSqlQuery &q) {
    User u;
    u.id = q.value("id").toInt();
    u.username = q.value("username").toString();
    u.passwordHash = q.value("password_hash").toString();
    u.salt = q.value("salt").toString();
    u.fullName = q.value("full_name").toString();
    u.role = roleFromString(q.value("role").toString());
    u.roleId = q.value("role_id").isNull() || u.isAdmin() ? -1 : q.value("role_id").toInt();
    u.roleName = q.value("role_name").toString();
    // Sin rol asignado (usuario creado por una caja con versión anterior): los permisos de su rol fijo.
    if (q.value("role_perms").isNull()) {
        u.perms = defaultPerms(u.role);
        u.locked = u.perms & Perm::Requieren & Perm::Lockable;
    } else {
        u.perms = Perm::fromText(q.value("role_perms").toString(), &u.locked);
    }
    if (u.isAdmin()) u.locked = 0;
    u.active = q.value("active").toBool();
    u.createdAt = QDateTime::fromString(q.value("created_at").toString(), Qt::ISODate);
    return u;
}

std::optional<User> UserRepository::findByUsername(const QString &username) {
    QSqlQuery q(DatabaseManager::instance().readDb());
    q.prepare(Select + " WHERE u.username = :u");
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
        if (PasswordUtil::isLegacy(u.passwordHash)) changePassword(u.id, password); // sin conexión falla y se reintenta la próxima vez
        return u;
    }
    return std::nullopt;
}

std::optional<User> UserRepository::authenticateHere(const QString &username, const QString &password, QString *error) {
    static AttemptLock lock; // shortcut: en memoria, reabrir OpenPOS lo reinicia; guardarlo en QSettings si alguien lo usa para saltárselo
    if (lock.locked()) {
        *error = QObject::tr("common_too_many_attempts");
        return std::nullopt;
    }
    const auto user = authenticate(username, password);
    if (!user) { // un acierto no borra los fallos, igual que en el teléfono
        lock.failed();
        *error = QObject::tr("common_wrong_user_password_user_disabled");
    }
    return user;
}

bool UserRepository::revoked(int userId) {
    QSqlQuery q(DatabaseManager::instance().readDb());
    q.prepare("SELECT active FROM users WHERE id = ?");
    q.addBindValue(userId);
    return q.exec() && !(q.next() && q.value(0).toBool());
}

bool UserRepository::hasAdmin() {
    QSqlQuery q("SELECT COUNT(*) FROM users WHERE role = 'admin'", DatabaseManager::instance().readDb());
    return !q.next() || q.value(0).toInt() > 0; // si no se pudo leer, no ofrecer crear otro
}

QVector<User> UserRepository::all() {
    QVector<User> result;
    QSqlQuery q(Select + " ORDER BY u.role, u.full_name", DatabaseManager::instance().readDb());
    while (q.next()) result.append(fromQuery(q));
    return result;
}

bool UserRepository::create(User &user, const QString &plainPassword) {
    user.salt = PasswordUtil::generateSalt();
    user.passwordHash = PasswordUtil::hashPassword(plainPassword, user.salt);
    user.createdAt = QDateTime::currentDateTime();

    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare(R"(
        INSERT INTO users (username, password_hash, salt, full_name, role, role_id, active, created_at)
        VALUES (:u, :h, :s, :f, :r, :rid, :a, :c) RETURNING id
    )");
    q.bindValue(":u", user.username);
    q.bindValue(":h", user.passwordHash);
    q.bindValue(":s", user.salt);
    q.bindValue(":f", user.fullName);
    bindRole(q, user);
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
        UPDATE users SET full_name = :f, role = :r, role_id = :rid, active = :a WHERE id = :id
    )");
    q.bindValue(":f", user.fullName);
    bindRole(q, user);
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

bool UserRepository::remove(int userId, const User &by) {
    return DatabaseManager::instance().removeLogged("users", "username", userId, by);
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
