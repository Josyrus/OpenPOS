#pragma once
#include <QString>
#include <QDateTime>

enum class Role {
    Admin,
    Gerente,
    Vendedor
};

inline QString roleToString(Role r) {
    switch (r) {
        case Role::Admin:    return "admin";
        case Role::Gerente:  return "gerente";
        case Role::Vendedor: return "vendedor";
    }
    return "vendedor";
}

inline Role roleFromString(const QString &s) {
    if (s == "admin") return Role::Admin;
    if (s == "gerente") return Role::Gerente;
    return Role::Vendedor;
}

struct User {
    int id = -1;
    QString username;
    QString passwordHash;   // hash SHA-256 + salt
    QString salt;
    QString fullName;
    Role role = Role::Vendedor;
    bool active = true;
    QDateTime createdAt;

    bool isAdmin() const { return role == Role::Admin; }
    bool isGerente() const { return role == Role::Gerente; }
    bool isVendedor() const { return role == Role::Vendedor; }
    // Admin y Gerente comparten varios privilegios de gestión
    bool canManageProducts() const { return role == Role::Admin || role == Role::Gerente; }
    bool canCreateSellers() const { return role == Role::Admin || role == Role::Gerente; }
    bool canCreateAdmins() const { return role == Role::Admin; }
    bool canEditStoreConfig() const { return role == Role::Admin; }
    // Activar/desactivar o cambiar la contraseña de otro: el admin a cualquiera, el gerente solo a vendedores.
    bool canManageUser(const User &target) const { return isAdmin() || (isGerente() && target.isVendedor()); }
};
