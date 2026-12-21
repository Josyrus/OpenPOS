#pragma once
#include <QString>
#include <QDateTime>
#include <QCoreApplication>
#include <QList>
#include <QPair>
#include <QStringList>

// Clave del rol en users.role. Con los roles personalizados solo distingue al administrador; para los demás es
// el rol fijo más parecido, para que una caja con una versión anterior siga entendiendo a quién tiene enfrente.
enum class Role {
    Admin,
    Gerente,
    Vendedor,
    Mesero,
    Recepcionista,
    Cocinero
};

// Permisos que el administrador da a cada rol (tabla roles). El administrador los tiene todos y no se le pueden quitar.
namespace Perm {
enum : int {
    Ventas = 1,     // Ventas, devoluciones y corte; en restaurante también asigna mesas y cobra
    Mesas = 2,      // atiende mesas (mesero): sale en la lista para asignarle mesas
    Cocina = 4,     // pantalla de cocina en el teléfono
    Productos = 8,  // productos, clientes, promociones, estadísticas; mesas de otros meseros
    Usuarios = 16,  // crea y administra usuarios con menos permisos que él
    All = 31
};
inline const QList<QPair<int, QString>> &keys() {
    static const QList<QPair<int, QString>> k{{Ventas, "ventas"}, {Mesas, "mesas"}, {Cocina, "cocina"}, {Productos, "productos"}, {Usuarios, "usuarios"}};
    return k;
}
// Se guardan como texto ("ventas,mesas"): agregar un permiso después no cambia la tabla.
inline QString toText(int perms) {
    QStringList out;
    for (const auto &[bit, key] : keys()) if (perms & bit) out << key;
    return out.join(',');
}
inline int fromText(const QString &text) {
    int perms = 0;
    for (const QString &key : text.split(',', Qt::SkipEmptyParts))
        for (const auto &[bit, k] : keys()) if (k == key.trimmed()) perms |= bit;
    return perms;
}
inline QString label(int bit) {
    switch (bit) {
        case Ventas: return QCoreApplication::translate("QObject", "Vender y hacer el corte de caja");
        case Mesas: return QCoreApplication::translate("QObject", "Atender mesas (mesero)");
        case Cocina: return QCoreApplication::translate("QObject", "Cocina: ver pedidos en el teléfono");
        case Productos: return QCoreApplication::translate("QObject", "Productos, clientes, promociones y estadísticas");
        case Usuarios: return QCoreApplication::translate("QObject", "Administrar usuarios (con menos permisos que él)");
    }
    return QString();
}
}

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

// Permisos de los roles de antes: con ellos se crean los roles iniciales, y se usan si un usuario aún no tiene rol asignado.
inline int defaultPerms(Role r) {
    switch (r) {
        case Role::Admin: return Perm::All;
        case Role::Gerente: return Perm::Ventas | Perm::Mesas | Perm::Productos | Perm::Usuarios;
        case Role::Vendedor: case Role::Recepcionista: return Perm::Ventas;
        case Role::Mesero: return Perm::Mesas;
        case Role::Cocinero: return Perm::Cocina;
    }
    return 0;
}

// El rol fijo más parecido a unos permisos (lo que se guarda en users.role, ver Role).
inline Role legacyRole(int perms) {
    if (perms & Perm::Usuarios) return Role::Gerente;
    if (perms & Perm::Ventas) return Role::Vendedor;
    if (perms & Perm::Mesas) return Role::Mesero;
    if (perms & Perm::Cocina) return Role::Cocinero;
    return Role::Vendedor;
}

struct User {
    int id = -1;
    QString username;
    QString passwordHash;   // hash SHA-256 + salt
    QString salt;
    QString fullName;
    Role role = Role::Vendedor; // Admin o la clave del rol fijo más parecido (ver Role)
    int roleId = -1;            // rol personalizado (tabla roles); -1 = administrador, o usuario de antes sin rol asignado
    QString roleName;           // nombre del rol personalizado
    int perms = 0;              // permisos de su rol (UserRepository los llena)
    bool active = true;
    QDateTime createdAt;

    bool isAdmin() const { return role == Role::Admin; }
    bool has(int perm) const { return isAdmin() || (perms & perm) == perm; }
    QString roleTitle() const { return isAdmin() || roleName.isEmpty() ? roleLabel(role) : roleName; }
    // En el POS entra quien tiene algo que hacer en él: con solo cocina se usa la app del teléfono.
    bool canLogIn() const { return isAdmin() || (perms & ~Perm::Cocina) != 0; }
    // En el teléfono ve la pantalla de cocina (no la del mesero).
    bool isCocinero() const { return !isAdmin() && (perms & Perm::Cocina) && !(perms & Perm::Mesas); }
    // Sale en la lista de meseros; el admin es el dueño: no atiende mesas.
    bool servesTables() const { return !isAdmin() && (perms & Perm::Mesas); }
    bool canSell() const { return has(Perm::Ventas); }
    bool canManageProducts() const { return has(Perm::Productos); }
    bool canCreateSellers() const { return has(Perm::Usuarios); }
    bool canCreateAdmins() const { return isAdmin(); }
    bool canEditStoreConfig() const { return isAdmin(); }
    // Puede dar un rol con esos permisos: el admin cualquiera; con Usuarios, solo uno con menos que él y sin Usuarios.
    bool canAssign(int rolePerms) const {
        return isAdmin() || (has(Perm::Usuarios) && !(rolePerms & Perm::Usuarios) && (rolePerms & ~perms) == 0);
    }
    // Activar/desactivar, cambiar contraseña, rol o foto de otro.
    bool canManageUser(const User &target) const { return isAdmin() || (!target.isAdmin() && canAssign(target.perms)); }
};
