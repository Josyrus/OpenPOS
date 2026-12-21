#pragma once
#include "../models/User.h"
#include <QSqlDatabase>
#include <QVector>

// Un rol personalizado: el administrador le pone nombre y elige sus permisos (Perm).
struct UserRole {
    int id = -1;
    QString name;
    qint64 perms = 0;
    qint64 locked = 0; // permisos con candado (piden autorización)
};

class RoleRepository {
public:
    static QVector<UserRole> all(); // por nombre
    // Los que tienen sentido en ese tipo de tienda: fuera de restaurante, sin Mesero, Cocinero ni Recepcionista.
    static QVector<UserRole> forStore(bool restaurant);
    // Crea (id -1) o cambia un rol; a sus usuarios les actualiza users.role (ver Role). Devuelve el error, o vacío.
    static QString save(UserRole &role);
    static int usersWith(int roleId);
    static bool remove(int roleId, const User &by); // false si alguien lo tiene asignado
    // Bases de antes: crea los roles fijos como roles editables y se los asigna a quien no tenga rol.
    static void seedDefaults(QSqlDatabase db);
};
