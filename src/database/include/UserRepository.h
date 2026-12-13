#pragma once
#include "../models/User.h"
#include <QVector>
#include <optional>

class UserRepository {
public:
    static std::optional<User> authenticate(const QString &username, const QString &password);
    static std::optional<User> findByUsername(const QString &username);
    static QVector<User> all();
    static bool create(User &user, const QString &plainPassword);
    static bool update(const User &user);
    static bool setActive(int userId, bool active);
    static bool remove(int userId); // falla si tiene ventas, devoluciones, cortes o entradas de inventario (llaves foráneas)
    static bool changePassword(int userId, const QString &newPassword);
};
