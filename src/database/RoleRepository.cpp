#include "include/RoleRepository.h"
#include "include/DatabaseManager.h"
#include <QSqlQuery>
#include <QSqlError>
#include <QHash>
#include <QDebug>

QVector<UserRole> RoleRepository::all() {
    QVector<UserRole> result;
    QSqlQuery q("SELECT id, name, permissions FROM roles ORDER BY name", DatabaseManager::instance().readDb());
    while (q.next()) {
        UserRole r{q.value(0).toInt(), q.value(1).toString()};
        r.perms = Perm::fromText(q.value(2).toString(), &r.locked);
        result.append(r);
    }
    return result;
}

QVector<UserRole> RoleRepository::forStore(bool restaurant) {
    QVector<UserRole> result = all();
    if (restaurant) return result;
    result.removeIf([](const UserRole &r) {
        // shortcut: Recepcionista tiene los permisos de Vendedor y solo se reconoce por el nombre sembrado; si lo renombran, vuelve a salir.
        return !(r.perms & ~(Perm::Mesas | Perm::Cocina)) || r.name.compare("Recepcionista", Qt::CaseInsensitive) == 0;
    });
    return result;
}

QString RoleRepository::save(UserRole &role) {
    role.name = role.name.simplified();
    if (role.name.isEmpty() || role.name.size() > 40) return QObject::tr("El nombre del rol debe tener de 1 a 40 letras.");
    if (role.name.compare(roleLabel(Role::Admin), Qt::CaseInsensitive) == 0 || role.name.compare("Administrador", Qt::CaseInsensitive) == 0)
        return QObject::tr("Ese nombre es del administrador.");
    for (const UserRole &r : all())
        if (r.id != role.id && r.name.compare(role.name, Qt::CaseInsensitive) == 0) return QObject::tr("Ya hay un rol con ese nombre.");

    DatabaseManager &dm = DatabaseManager::instance();
    if (!dm.begin()) return dm.db().lastError().text();
    QSqlQuery q(dm.db());
    if (role.id < 0) {
        q.prepare("INSERT INTO roles (name, permissions) VALUES (?, ?) RETURNING id");
        q.addBindValue(role.name);
        q.addBindValue(Perm::toText(role.perms, role.locked));
        const int id = DatabaseManager::insertReturningId(q);
        if (id < 0) { const QString e = q.lastError().text(); dm.rollback(); return e; }
        role.id = id;
    } else {
        q.prepare("UPDATE roles SET name = ?, permissions = ? WHERE id = ?");
        q.addBindValue(role.name);
        q.addBindValue(Perm::toText(role.perms, role.locked));
        q.addBindValue(role.id);
        QSqlQuery users(dm.db()); // cajas con una versión anterior leen users.role
        users.prepare("UPDATE users SET role = ? WHERE role_id = ? AND role <> 'admin'");
        users.addBindValue(roleToString(legacyRole(role.perms)));
        users.addBindValue(role.id);
        if (!q.exec() || !users.exec()) {
            const QString e = q.lastError().isValid() ? q.lastError().text() : users.lastError().text();
            dm.rollback();
            return e;
        }
    }
    return dm.commit() ? QString() : dm.db().lastError().text();
}

int RoleRepository::usersWith(int roleId) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("SELECT COUNT(*) FROM users WHERE role_id = ? AND role <> 'admin'");
    q.addBindValue(roleId);
    return q.exec() && q.next() ? q.value(0).toInt() : -1;
}

bool RoleRepository::remove(int roleId, const User &by) {
    if (usersWith(roleId) != 0) return false; // nadie se queda sin rol
    return DatabaseManager::instance().removeLogged("roles", "name", roleId, by);
}

void RoleRepository::seedDefaults(QSqlDatabase db) {
    static const Role Defaults[] = {Role::Gerente, Role::Vendedor, Role::Mesero, Role::Recepcionista, Role::Cocinero};
    QSqlQuery any(db);
    const bool empty = any.exec("SELECT COUNT(*) FROM roles") && any.next() && any.value(0).toInt() == 0;
    any.finish();
    for (Role r : Defaults) {
        const QString key = roleToString(r);
        QSqlQuery pending(db); // usuarios de antes (o creados por una caja con versión anterior) sin rol asignado
        pending.prepare("SELECT COUNT(*) FROM users WHERE role = ? AND role_id IS NULL");
        pending.addBindValue(key);
        if (!empty && !(pending.exec() && pending.next() && pending.value(0).toInt() > 0)) continue;
        pending.finish();

        // El nombre se guarda en español: es dato del negocio, el admin puede cambiarlo.
        static const QHash<QString, QString> names{{"gerente", "Gerente"}, {"vendedor", "Vendedor"}, {"mesero", "Mesero"},
                                                   {"recepcionista", "Recepcionista"}, {"cocinero", "Cocinero"}};
        QSqlQuery find(db);
        find.prepare("SELECT id FROM roles WHERE name = ?");
        find.addBindValue(names.value(key));
        int id = find.exec() && find.next() ? find.value(0).toInt() : -1;
        find.finish();
        if (id < 0) {
            QSqlQuery ins(db);
            ins.prepare("INSERT INTO roles (name, permissions) VALUES (?, ?) RETURNING id");
            ins.addBindValue(names.value(key));
            ins.addBindValue(Perm::toText(defaultPerms(r), defaultPerms(r) & Perm::Requieren));
            id = DatabaseManager::insertReturningId(ins);
            if (id < 0) { qWarning() << "No se pudo crear el rol" << key << ins.lastError().text(); continue; }
        }
        QSqlQuery upd(db);
        upd.prepare("UPDATE users SET role_id = ? WHERE role = ? AND role_id IS NULL");
        upd.addBindValue(id);
        upd.addBindValue(key);
        upd.exec();
    }
}
