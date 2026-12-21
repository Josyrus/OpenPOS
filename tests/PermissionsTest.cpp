#include <QTest>
#include "../src/models/User.h"

// Quién puede desactivar o cambiar la contraseña de quién.
class PermissionsTest : public QObject {
    Q_OBJECT
    // Como lo deja UserRepository: los permisos del rol inicial equivalente.
    static User as(Role r) { User u; u.role = r; u.perms = defaultPerms(r); return u; }
    static User with(int perms) { User u; u.role = legacyRole(perms); u.perms = perms; return u; }

    void canManageUser() {
        const User admin = as(Role::Admin), gerente = as(Role::Gerente), vendedor = as(Role::Vendedor);
        QVERIFY(admin.canManageUser(admin));
        QVERIFY(admin.canManageUser(gerente));
        QVERIFY(admin.canManageUser(vendedor));
        QVERIFY(gerente.canManageUser(vendedor));
        QVERIFY(!gerente.canManageUser(admin));   // el error reportado
        QVERIFY(!gerente.canManageUser(gerente));
        QVERIFY(!vendedor.canManageUser(vendedor));
        QVERIFY(gerente.canManageUser(as(Role::Mesero)));
        QVERIFY(gerente.canManageUser(as(Role::Recepcionista)));
        QVERIFY(!as(Role::Mesero).canManageUser(as(Role::Mesero)));
        QCOMPARE(roleFromString(roleToString(Role::Recepcionista)), Role::Recepcionista);
        QCOMPARE(roleFromString(roleToString(Role::Cocinero)), Role::Cocinero);
        QVERIFY(!gerente.canManageUser(as(Role::Cocinero))); // el gerente inicial no tiene cocina: no la puede dar
        QVERIFY(!as(Role::Cocinero).canLogIn());
    }

    void customRoles() {
        QCOMPARE(Perm::fromText(Perm::toText(Perm::Ventas | Perm::Cocina)), int(Perm::Ventas | Perm::Cocina));
        QCOMPARE(Perm::fromText("ventas, nada,usuarios"), int(Perm::Ventas | Perm::Usuarios)); // claves desconocidas: se ignoran
        const User admin = as(Role::Admin);
        QVERIFY(admin.has(Perm::All)); // el administrador siempre los tiene todos
        QVERIFY(!admin.servesTables());
        const User encargado = with(Perm::Ventas | Perm::Usuarios);
        QVERIFY(encargado.canAssign(Perm::Ventas));
        QVERIFY(!encargado.canAssign(Perm::Productos));             // no da lo que no tiene
        QVERIFY(!encargado.canAssign(Perm::Ventas | Perm::Usuarios)); // ni a otro que administre usuarios
        QVERIFY(!encargado.canManageUser(admin));
        const User cocineroMesero = with(Perm::Cocina | Perm::Mesas);
        QVERIFY(!cocineroMesero.isCocinero()); // en el teléfono: pantalla de mesero
        QVERIFY(cocineroMesero.canLogIn() && cocineroMesero.servesTables());
        QVERIFY(with(Perm::Cocina).isCocinero());
        QCOMPARE(legacyRole(Perm::Mesas), Role::Mesero);
    }
};

QTEST_GUILESS_MAIN(PermissionsTest)
#include "PermissionsTest.moc"
