#pragma once
#include "../models/User.h"
#include <QVector>
#include <optional>

class UserRepository {
public:
    static std::optional<User> authenticate(const QString &username, const QString &password);
    static std::optional<User> findByUsername(const QString &username);
    static QVector<User> all();
    static bool hasAdmin(); // false la primera vez: la ventana de inicio pide crearlo
    static bool create(User &user, const QString &plainPassword);
    static bool update(const User &user);
    static bool setActive(int userId, bool active);
    static bool remove(int userId, const User &by); // queda en la bitácora de borrados; falla si tiene ventas, devoluciones, cortes o entradas de inventario (llaves foráneas)
    static bool changePassword(int userId, const QString &newPassword);
    // Foto (JPEG) que ve el cliente en el menú web de la mesa que atiende; vacía = sin foto.
    static QByteArray photo(int userId);
    static bool setPhoto(int userId, const QByteArray &jpeg);
};
