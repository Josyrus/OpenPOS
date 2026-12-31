#pragma once
#include <QString>
#include <QDateTime>
#include <QCoreApplication>
#include <QList>
#include <QPair>
#include <QStringList>
#include "StoredText.h"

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

// Permisos que el administrador da a cada rol (tabla roles): uno por acción del programa.
// El administrador los tiene todos y no se le pueden quitar.
namespace Perm {
enum : qint64 {
    // Ventas y caja
    Ventas = 1LL << 0,         // cobrar tickets, abrir caja y registrar entradas; en restaurante asigna mesas y cobra
    Descuentos = 1LL << 1,     // descuento manual en una línea (pide autorización)
    Cancelar = 1LL << 2,       // vaciar el ticket, quitar productos o bajar cantidades (pide autorización)
    Devoluciones = 1LL << 3,   // pide autorización
    Retiros = 1LL << 4,        // salidas de efectivo (pide autorización)
    Corte = 1LL << 5,          // pide autorización
    CorteEsperado = 1LL << 6,  // con corte ciego, ver cuánto debería haber
    Autorizar = 1LL << 7,      // aprueba las acciones con candado de otros con su usuario y contraseña; las suyas no lo piden
    // Restaurante
    Mesas = 1LL << 8,          // atiende mesas (mesero): sale en la lista para asignarle mesas
    Cocina = 1LL << 9,         // pantalla de cocina en el teléfono
    MesasAdmin = 1LL << 10,    // agregar mesas, QR, mesas de otros meseros, marcar platillos
    Estadisticas = 1LL << 11,
    // Catálogo
    Productos = 1LL << 12,     // crear y editar productos, categorías, existencias y etiquetas
    ProductosBaja = 1LL << 13,
    ProductosCsv = 1LL << 14,
    Clientes = 1LL << 15,
    ClientesBorrar = 1LL << 16,
    Promociones = 1LL << 17,   // promociones y vales
    // Administración
    Usuarios = 1LL << 18,      // crea y administra usuarios con menos permisos que él
    UsuariosBorrar = 1LL << 19,
    Roles = 1LL << 20,         // crea y edita roles con menos permisos que él
    Registros = 1LL << 21,
    // Configuración, por sección: ver (solo lectura) y editar
    CfgTiendaVer = 1LL << 22,
    CfgTienda = 1LL << 23,
    CfgIdiomaVer = 1LL << 24,
    CfgIdioma = 1LL << 25,
    CfgTelegramVer = 1LL << 26,
    CfgTelegram = 1LL << 27,
    CfgEscanerVer = 1LL << 28, // solo se consulta: muestra el código para enlazar teléfonos
    CfgJuegosVer = 1LL << 29,
    CfgJuegos = 1LL << 30,
    CfgActualizar = 1LL << 31,
    CfgDevolucionesVer = 1LL << 32, // política de devoluciones
    CfgDevoluciones = 1LL << 33,
    ValesDevolucion = 1LL << 34,    // reembolsar una devolución con un vale de despensa de la tienda
    Reimprimir = 1LL << 35,         // otra copia del ticket de una venta ya cobrada (pide autorización)
    Fiado = 1LL << 36,              // dejar una venta a cuenta del cliente (pide autorización)
    All = (1LL << 37) - 1,
    // Candado: cada rol marca qué permisos piden que alguien con Autorizar apruebe la acción. Estos van cerrados
    // al darlos por primera vez y en los roles de antes; los demás, abiertos.
    Requieren = Descuentos | Cancelar | Devoluciones | Retiros | Corte | Reimprimir | Fiado,
    // Los que pueden llevar candado. Sin él: Autorizar (no se autoriza a sí mismo), mesas y cocina (se usan desde el
    // teléfono, donde no hay quién autorice) y ver lo esperado (es un dato dentro del corte, no una acción).
    Lockable = All & ~(Autorizar | Mesas | Cocina | CorteEsperado),
    // Solo tienen sentido en un restaurante: fuera de él no se muestran.
    SoloRestaurante = Mesas | Cocina | MesasAdmin | CfgJuegosVer | CfgJuegos,
};
struct Def {
    qint64 bit;
    const char *key;   // se guarda en roles.permissions
    const char *group;
    const char *label;
};
inline const QList<Def> &defs() {
    static const QList<Def> d{
        {Ventas, "venta.cobrar", QT_TRANSLATE_NOOP("QObject", "perm_group_sales"), QT_TRANSLATE_NOOP("QObject", "perm_sell_charge_tickets_open_register")},
        {Descuentos, "venta.descuento", QT_TRANSLATE_NOOP("QObject", "perm_group_sales"), QT_TRANSLATE_NOOP("QObject", "perm_give_manual_discounts")},
        {Cancelar, "venta.cancelar", QT_TRANSLATE_NOOP("QObject", "perm_group_sales"), QT_TRANSLATE_NOOP("QObject", "perm_cancel_ticket_remove_products")},
        {Reimprimir, "venta.reimprimir", QT_TRANSLATE_NOOP("QObject", "perm_group_sales"), QT_TRANSLATE_NOOP("QObject", "perm_reprint_receipts")},
        {Fiado, "venta.fiado", QT_TRANSLATE_NOOP("QObject", "perm_group_sales"), QT_TRANSLATE_NOOP("QObject", "perm_sell_on_credit")},
        {Devoluciones, "venta.devolucion", QT_TRANSLATE_NOOP("QObject", "perm_group_sales"), QT_TRANSLATE_NOOP("QObject", "perm_returns")},
        {ValesDevolucion, "venta.devolucion.vale", QT_TRANSLATE_NOOP("QObject", "perm_group_sales"), QT_TRANSLATE_NOOP("QObject", "perm_refund_returns_store_voucher")},
        {Retiros, "caja.salida", QT_TRANSLATE_NOOP("QObject", "perm_group_sales"), QT_TRANSLATE_NOOP("QObject", "perm_cash_out")},
        {Corte, "caja.corte", QT_TRANSLATE_NOOP("QObject", "perm_group_sales"), QT_TRANSLATE_NOOP("QObject", "common_do_cash_count")},
        {CorteEsperado, "caja.esperado", QT_TRANSLATE_NOOP("QObject", "perm_group_sales"), QT_TRANSLATE_NOOP("QObject", "perm_see_expected_amount_blind_cash")},
        {Autorizar, "autorizar", QT_TRANSLATE_NOOP("QObject", "perm_group_sales"), QT_TRANSLATE_NOOP("QObject", "perm_authorize_other_users_locked_actions")},
        {Mesas, "mesa.atender", QT_TRANSLATE_NOOP("QObject", "tables_restaurant_mode"), QT_TRANSLATE_NOOP("QObject", "perm_tables")},
        {Cocina, "cocina.ver", QT_TRANSLATE_NOOP("QObject", "tables_restaurant_mode"), QT_TRANSLATE_NOOP("QObject", "perm_kitchen")},
        {MesasAdmin, "mesa.administrar", QT_TRANSLATE_NOOP("QObject", "tables_restaurant_mode"), QT_TRANSLATE_NOOP("QObject", "perm_add_tables_print_qr_codes")},
        {Productos, "producto.editar", QT_TRANSLATE_NOOP("QObject", "perm_group_catalog"), QT_TRANSLATE_NOOP("QObject", "perm_create_edit_products_categories_stock")},
        {ProductosBaja, "producto.baja", QT_TRANSLATE_NOOP("QObject", "perm_group_catalog"), QT_TRANSLATE_NOOP("QObject", "perm_products_off")},
        {ProductosCsv, "producto.csv", QT_TRANSLATE_NOOP("QObject", "perm_group_catalog"), QT_TRANSLATE_NOOP("QObject", "perm_products_csv")},
        {Clientes, "cliente.editar", QT_TRANSLATE_NOOP("QObject", "perm_group_catalog"), QT_TRANSLATE_NOOP("QObject", "perm_create_edit_customers")},
        {ClientesBorrar, "cliente.borrar", QT_TRANSLATE_NOOP("QObject", "perm_group_catalog"), QT_TRANSLATE_NOOP("QObject", "perm_delete_customers")},
        {Promociones, "promocion", QT_TRANSLATE_NOOP("QObject", "perm_group_catalog"), QT_TRANSLATE_NOOP("QObject", "perm_promotions_vouchers")},
        {Estadisticas, "estadisticas", QT_TRANSLATE_NOOP("QObject", "perm_group_admin"), QT_TRANSLATE_NOOP("QObject", "perm_stats")},
        {Usuarios, "usuario.editar", QT_TRANSLATE_NOOP("QObject", "perm_group_admin"), QT_TRANSLATE_NOOP("QObject", "perm_users")},
        {UsuariosBorrar, "usuario.borrar", QT_TRANSLATE_NOOP("QObject", "perm_group_admin"), QT_TRANSLATE_NOOP("QObject", "perm_delete_users")},
        {Roles, "rol.editar", QT_TRANSLATE_NOOP("QObject", "perm_group_admin"), QT_TRANSLATE_NOOP("QObject", "perm_create_edit_roles_fewer_permissions")},
        {Registros, "registros", QT_TRANSLATE_NOOP("QObject", "perm_group_admin"), QT_TRANSLATE_NOOP("QObject", "perm_logs")},
        {CfgTiendaVer, "config.tienda.ver", QT_TRANSLATE_NOOP("QObject", "common_settings"), QT_TRANSLATE_NOOP("QObject", "perm_view_store_ticket")},
        {CfgTienda, "config.tienda", QT_TRANSLATE_NOOP("QObject", "common_settings"), QT_TRANSLATE_NOOP("QObject", "perm_edit_store_ticket")},
        {CfgIdiomaVer, "config.idioma.ver", QT_TRANSLATE_NOOP("QObject", "common_settings"), QT_TRANSLATE_NOOP("QObject", "perm_view_language")},
        {CfgIdioma, "config.idioma", QT_TRANSLATE_NOOP("QObject", "common_settings"), QT_TRANSLATE_NOOP("QObject", "perm_change_language")},
        {CfgTelegramVer, "config.telegram.ver", QT_TRANSLATE_NOOP("QObject", "common_settings"), QT_TRANSLATE_NOOP("QObject", "perm_view_telegram")},
        {CfgTelegram, "config.telegram", QT_TRANSLATE_NOOP("QObject", "common_settings"), QT_TRANSLATE_NOOP("QObject", "perm_edit_telegram")},
        {CfgEscanerVer, "config.escaner.ver", QT_TRANSLATE_NOOP("QObject", "common_settings"), QT_TRANSLATE_NOOP("QObject", "perm_view_phone_scanner_details_includes")},
        {CfgJuegosVer, "config.juegos.ver", QT_TRANSLATE_NOOP("QObject", "common_settings"), QT_TRANSLATE_NOOP("QObject", "perm_view_characters_truth_dare")},
        {CfgJuegos, "config.juegos", QT_TRANSLATE_NOOP("QObject", "common_settings"), QT_TRANSLATE_NOOP("QObject", "perm_edit_characters_truth_dare")},
        {CfgDevolucionesVer, "config.devoluciones.ver", QT_TRANSLATE_NOOP("QObject", "common_settings"), QT_TRANSLATE_NOOP("QObject", "perm_view_return_policy")},
        {CfgDevoluciones, "config.devoluciones", QT_TRANSLATE_NOOP("QObject", "common_settings"), QT_TRANSLATE_NOOP("QObject", "perm_edit_return_policy")},
        {CfgActualizar, "config.actualizar", QT_TRANSLATE_NOOP("QObject", "common_settings"), QT_TRANSLATE_NOOP("QObject", "common_update_openpos")},
    };
    return d;
}
// Editar una sección de la configuración incluye verla.
inline qint64 withImplied(qint64 perms) {
    if (perms & CfgTienda) perms |= CfgTiendaVer;
    if (perms & CfgIdioma) perms |= CfgIdiomaVer;
    if (perms & CfgTelegram) perms |= CfgTelegramVer;
    if (perms & CfgJuegos) perms |= CfgJuegosVer;
    if (perms & CfgDevoluciones) perms |= CfgDevolucionesVer;
    return perms;
}
// Las claves de antes (cinco permisos generales). Al leer un texto sin ninguna clave nueva, cada una se expande a lo que
// permitía; al guardar se escriben también, para que una caja con una versión anterior siga entendiendo el rol.
inline const QList<QPair<qint64, QString>> &legacyKeys() {
    static const QList<QPair<qint64, QString>> k{
        {Ventas | Descuentos | Cancelar | Devoluciones | Retiros | Corte | Reimprimir | Fiado, "ventas"},
        {Mesas, "mesas"},
        {Cocina, "cocina"},
        {Productos | ProductosBaja | ProductosCsv | Clientes | ClientesBorrar | Promociones | MesasAdmin | Estadisticas | CfgJuegos | CfgJuegosVer, "productos"},
        {Usuarios | Autorizar, "usuarios"}}; // el gerente de antes autoriza a sus cajeros
    return k;
}
// Se guardan como texto ("venta.cobrar,caja.corte!"): agregar un permiso después no cambia la tabla.
// "!" al final: con candado. "candados" dice que el texto ya los trae (antes de ellos, los de Requieren lo tenían siempre).
inline QString toText(qint64 perms, qint64 locked) {
    QStringList out{"candados"};
    for (const Def &d : defs()) if (perms & d.bit) out << QString(d.key) + ((locked & d.bit & Lockable) ? "!" : "");
    // Para las cajas de antes: su permiso general si tiene la acción principal de ese grupo.
    if (perms & Ventas) out << "ventas";
    if (perms & Mesas) out << "mesas";
    if (perms & Cocina) out << "cocina";
    if (perms & Productos) out << "productos";
    if (perms & Usuarios) out << "usuarios";
    return out.join(',');
}
// Los permisos del texto; en *locked, los que llevan candado.
inline qint64 fromText(const QString &text, qint64 *locked = nullptr) {
    qint64 perms = 0, legacy = 0, marked = 0;
    bool current = false, withLocks = false;
    for (const QString &raw : text.split(',', Qt::SkipEmptyParts)) {
        QString key = raw.trimmed();
        if (key == "candados") { withLocks = true; continue; }
        const bool lock = key.endsWith('!');
        if (lock) key.chop(1);
        for (const Def &d : defs())
            if (key == d.key) {
                perms |= d.bit;
                if (lock) marked |= d.bit;
                current = true;
            }
        for (const auto &[bits, k] : legacyKeys()) if (key == k) legacy |= bits;
    }
    const qint64 result = withImplied(current ? perms : legacy);
    if (locked) *locked = (current && withLocks ? marked : result & Requieren) & result & Lockable;
    return result;
}
inline QString groupLabel(const char *group) { return QCoreApplication::translate("QObject", group); }
inline QString label(qint64 bit) {
    for (const Def &d : defs()) if (d.bit == bit) return QCoreApplication::translate("QObject", d.label);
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
        case Role::Admin:    return QCoreApplication::translate("QObject", "perm_administrator");
        case Role::Gerente:  return QCoreApplication::translate("QObject", "perm_manager");
        case Role::Vendedor: return QCoreApplication::translate("QObject", "common_cashier");
        case Role::Mesero:   return QCoreApplication::translate("QObject", "perm_waiter");
        case Role::Recepcionista: return QCoreApplication::translate("QObject", "perm_host");
        case Role::Cocinero: return QCoreApplication::translate("QObject", "perm_cook");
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
inline qint64 defaultPerms(Role r) {
    switch (r) {
        case Role::Admin: return Perm::All;
        case Role::Gerente: return Perm::fromText("ventas,mesas,productos,usuarios");
        case Role::Vendedor: case Role::Recepcionista: return Perm::fromText("ventas");
        case Role::Mesero: return Perm::Mesas;
        case Role::Cocinero: return Perm::Cocina;
    }
    return 0;
}

// El rol fijo más parecido a unos permisos (lo que se guarda en users.role, ver Role).
inline Role legacyRole(qint64 perms) {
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
    QString roleName;           // nombre del rol, como está en la base; en pantalla, roleTitle()
    qint64 perms = 0;           // permisos de su rol (UserRepository los llena)
    qint64 locked = 0;          // de esos, los que llevan candado: piden autorización (ver needsAuthorization)
    bool active = true;
    QDateTime createdAt;

    bool isAdmin() const { return role == Role::Admin; }
    bool has(qint64 perm) const { return isAdmin() || (perms & perm) == perm; }
    // Tiene el permiso, pero con candado: alguien con Autorizar debe aprobar cada vez. Quien tiene Autorizar no lo necesita.
    bool needsAuthorization(qint64 perm) const { return !isAdmin() && (locked & perm) && !has(Perm::Autorizar); }
    QString roleTitle() const { return isAdmin() || roleName.isEmpty() ? roleLabel(role) : StoredText::showRole(roleName); }
    // En el POS entra quien tiene algo que hacer en él: con solo cocina se usa la app del teléfono.
    bool canLogIn() const { return isAdmin() || (perms & ~Perm::Cocina) != 0; }
    // En el teléfono ve la pantalla de cocina (no la del mesero).
    bool isCocinero() const { return !isAdmin() && (perms & Perm::Cocina) && !(perms & Perm::Mesas); }
    // Sale en la lista de meseros; el admin es el dueño: no atiende mesas.
    bool servesTables() const { return !isAdmin() && (perms & Perm::Mesas); }
    bool canSell() const { return has(Perm::Ventas); }
    bool canCreateAdmins() const { return isAdmin(); }
    // Lo que él tiene con candado, el rol también: no se da sin candado lo que uno mismo debe pedir autorizado.
    bool locksCovered(qint64 rolePerms, qint64 roleLocked) const {
        return isAdmin() || has(Perm::Autorizar) || (rolePerms & locked & ~roleLocked) == 0;
    }
    // Puede dar un rol con esos permisos: el admin cualquiera; con Usuarios, solo uno con menos que él y sin Usuarios.
    bool canAssign(qint64 rolePerms, qint64 roleLocked) const {
        return isAdmin() || (has(Perm::Usuarios) && !(rolePerms & Perm::Usuarios) && (rolePerms & ~perms) == 0
                             && locksCovered(rolePerms, roleLocked));
    }
    // Crear o cambiar un rol: el admin cualquiera; con Roles, uno que no sea el suyo, con menos permisos que él
    // y sin Usuarios ni Roles (así nadie se da a sí mismo, ni a otro, más de lo que tiene).
    bool canEditRole(qint64 rolePerms, qint64 roleLocked, int id) const {
        return isAdmin() || (has(Perm::Roles) && (id < 0 || id != roleId) && !(rolePerms & (Perm::Usuarios | Perm::Roles))
                             && (rolePerms & ~perms) == 0 && locksCovered(rolePerms, roleLocked));
    }
    // Activar/desactivar, cambiar contraseña, rol o foto de otro.
    bool canManageUser(const User &target) const { return isAdmin() || (!target.isAdmin() && canAssign(target.perms, target.locked)); }
};
