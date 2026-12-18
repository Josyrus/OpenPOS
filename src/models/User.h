#pragma once
#include <QString>
#include <QDateTime>
#include <QCoreApplication>

enum class Role {
    Admin,
    Gerente,
    Vendedor,
    Mesero,        // restaurante: toma pedidos desde el teléfono
    Recepcionista, // restaurante: asigna mesas y cobra
    Cocinero       // restaurante: todavía sin pantalla; no puede iniciar sesión
};

inline QString roleToString(Role r) {
    switch (r) {
        case Role::Admin:    return "admin";
        case Role::Gerente:  return "gerente";
        case Role::Vendedor: return "vendedor";
        case Role::Mesero:   return "mesero";
        case Role::Recepcionista: return "recepcionista";
        case Role::Cocinero: return "cocinero";
    }
    return "vendedor";
}

// Nombre del rol para mostrar, en el idioma de la app (roleToString es la clave que se guarda en la base).
inline QString roleLabel(Role r) {
    switch (r) {
        case Role::Admin:    return QCoreApplication::translate("QObject", "Administrador");
        case Role::Gerente:  return QCoreApplication::translate("QObject", "Gerente");
        case Role::Vendedor: return QCoreApplication::translate("QObject", "Vendedor");
        case Role::Mesero:   return QCoreApplication::translate("QObject", "Mesero");
        case Role::Recepcionista: return QCoreApplication::translate("QObject", "Recepcionista");
        case Role::Cocinero: return QCoreApplication::translate("QObject", "Cocinero");
    }
    return QString();
}

inline Role roleFromString(const QString &s) {
    if (s == "admin") return Role::Admin;
    if (s == "gerente") return Role::Gerente;
    if (s == "mesero") return Role::Mesero;
    if (s == "recepcionista") return Role::Recepcionista;
    if (s == "cocinero") return Role::Cocinero;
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
    bool isMesero() const { return role == Role::Mesero; }
    // Personal de piso: lo que un gerente puede crear y administrar.
    bool isStaff() const { return role == Role::Vendedor || role == Role::Mesero || role == Role::Recepcionista || role == Role::Cocinero; }
    bool canLogIn() const { return role != Role::Cocinero; } // el cocinero todavía no tiene pantalla
    // Admin y Gerente comparten varios privilegios de gestión
    bool canManageProducts() const { return role == Role::Admin || role == Role::Gerente; }
    bool canCreateSellers() const { return role == Role::Admin || role == Role::Gerente; }
    bool canCreateAdmins() const { return role == Role::Admin; }
    bool canEditStoreConfig() const { return role == Role::Admin; }
    // Activar/desactivar o cambiar la contraseña de otro: el admin a cualquiera, el gerente solo al personal de piso.
    bool canManageUser(const User &target) const { return isAdmin() || (isGerente() && target.isStaff()); }
};
