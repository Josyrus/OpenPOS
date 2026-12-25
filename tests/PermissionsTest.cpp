#include <QTest>
#include "../src/models/User.h"

// Quién puede desactivar o cambiar la contraseña de quién.
class PermissionsTest : public QObject {
    Q_OBJECT
    // Como lo deja UserRepository: los permisos del rol inicial equivalente.
    static User as(Role r) { User u; u.role = r; u.perms = defaultPerms(r); return u; }
    static User with(qint64 perms) { User u; u.role = legacyRole(perms); u.perms = perms; return u; }

private slots:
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
        QCOMPARE(Perm::fromText(Perm::toText(Perm::Ventas | Perm::Cocina, 0)), qint64(Perm::Ventas | Perm::Cocina));
        QCOMPARE(Perm::fromText("venta.cobrar, nada,usuario.editar"), qint64(Perm::Ventas | Perm::Usuarios)); // claves desconocidas: se ignoran
        const User admin = as(Role::Admin);
        QVERIFY(admin.has(Perm::All)); // el administrador siempre los tiene todos
        QVERIFY(!admin.servesTables());
        const User encargado = with(Perm::Ventas | Perm::Usuarios);
        QVERIFY(encargado.canAssign(Perm::Ventas, 0));
        QVERIFY(!encargado.canAssign(Perm::Productos, 0));             // no da lo que no tiene
        QVERIFY(!encargado.canAssign(Perm::Ventas | Perm::Usuarios, 0)); // ni a otro que administre usuarios
        QVERIFY(!encargado.canManageUser(admin));
        const User cocineroMesero = with(Perm::Cocina | Perm::Mesas);
        QVERIFY(!cocineroMesero.isCocinero()); // en el teléfono: pantalla de mesero
        QVERIFY(cocineroMesero.canLogIn() && cocineroMesero.servesTables());
        QVERIFY(with(Perm::Cocina).isCocinero());
        QCOMPARE(legacyRole(Perm::Mesas), Role::Mesero);
    }

    void allPermsRoundTrip() {
        qint64 every = 0;
        for (const Perm::Def &d : Perm::defs()) {
            QVERIFY2(!(every & d.bit), d.key); // ningún bit repetido
            every |= d.bit;
            QCOMPARE(Perm::fromText(Perm::toText(d.bit, 0)), Perm::withImplied(d.bit));
        }
        QCOMPARE(every, qint64(Perm::All));
        QCOMPARE(Perm::fromText(Perm::toText(Perm::All, 0)), qint64(Perm::All));
    }

    // Los roles guardados con los cinco permisos de antes conservan lo que podían hacer.
    void legacyRolesExpand() {
        const qint64 vendedor = Perm::fromText("ventas");
        QVERIFY((vendedor & Perm::Requieren) == Perm::Requieren); // sigue devolviendo y cortando...
        QVERIFY(vendedor & Perm::Reimprimir);
        QVERIFY(!(vendedor & Perm::Autorizar));                    // ...pero ahora con autorización
        QVERIFY(!(vendedor & Perm::CorteEsperado));                // el corte ciego sigue ciego
        const qint64 gerente = Perm::fromText("ventas,mesas,productos,usuarios");
        QCOMPARE(gerente, defaultPerms(Role::Gerente));
        QVERIFY(gerente & Perm::Autorizar);
        QVERIFY(gerente & Perm::CfgJuegosVer); // ya administraba los juegos
        QVERIFY(!(gerente & (Perm::Roles | Perm::Registros | Perm::CfgTienda | Perm::CfgTelegram)));
        // Con una clave nueva las de antes ya no se expanden: son solo para las cajas con versión anterior.
        const QString text = Perm::toText(Perm::Ventas, 0);
        QVERIFY(text.contains("ventas"));
        QCOMPARE(Perm::fromText(text), qint64(Perm::Ventas));
    }

    void editImpliesView() {
        QVERIFY(Perm::fromText("config.telegram") & Perm::CfgTelegramVer);
        QVERIFY(!(Perm::fromText("config.telegram.ver") & Perm::CfgTelegram));
    }

    // Con Roles no se arma un rol con más de lo que uno tiene, ni con Usuarios o Roles, ni se toca el propio.
    void rolesCannotEscalate() {
        User jefe = with(Perm::Ventas | Perm::Descuentos | Perm::Roles);
        jefe.roleId = 7;
        QVERIFY(jefe.canEditRole(Perm::Ventas | Perm::Descuentos, 0, 3));
        QVERIFY(jefe.canEditRole(Perm::Ventas, 0, -1));                    // uno nuevo
        QVERIFY(!jefe.canEditRole(Perm::Ventas | Perm::Autorizar, 0, 3));  // no lo tiene
        QVERIFY(!jefe.canEditRole(Perm::Ventas | Perm::Roles, 0, 3));      // otro que edite roles
        QVERIFY(!jefe.canEditRole(Perm::Ventas | Perm::Usuarios, 0, 3));
        QVERIFY(!jefe.canEditRole(Perm::Ventas, 0, 7));                    // el suyo
        QVERIFY(!with(Perm::Ventas).canEditRole(Perm::Ventas, 0, 3));      // sin el permiso
        QVERIFY(as(Role::Admin).canEditRole(Perm::All, 0, 3));
    }

    // Candado: se guarda con "!" y los roles de antes traen cerrados devoluciones, salidas, descuentos, cancelar y corte.
    void locks() {
        qint64 locked = 0;
        const qint64 perms = Perm::fromText(Perm::toText(Perm::Ventas | Perm::Productos | Perm::Autorizar, Perm::Productos | Perm::Autorizar), &locked);
        QCOMPARE(perms, qint64(Perm::Ventas | Perm::Productos | Perm::Autorizar));
        QCOMPARE(locked, qint64(Perm::Productos)); // Autorizar no lleva candado
        Perm::fromText(Perm::toText(Perm::Ventas | Perm::Descuentos, 0), &locked);
        QCOMPARE(locked, qint64(0));               // abierto a propósito: se queda abierto
        Perm::fromText("ventas", &locked);         // caja de antes
        QCOMPARE(locked, qint64(Perm::Requieren));
        Perm::fromText("venta.cobrar,venta.descuento", &locked); // versión sin candados
        QCOMPARE(locked, qint64(Perm::Descuentos));

        User cajero = with(Perm::Ventas | Perm::Descuentos);
        cajero.locked = Perm::Descuentos;
        QVERIFY(cajero.needsAuthorization(Perm::Descuentos));
        QVERIFY(!cajero.needsAuthorization(Perm::Ventas));
        User supervisor = with(Perm::Ventas | Perm::Descuentos | Perm::Autorizar | Perm::Roles);
        supervisor.locked = Perm::Descuentos;
        QVERIFY(!supervisor.needsAuthorization(Perm::Descuentos)); // se autoriza a sí mismo

        // Quien hace algo con candado no arma un rol que lo haga sin él.
        User jefe = with(Perm::Ventas | Perm::Descuentos | Perm::Roles);
        jefe.locked = Perm::Descuentos;
        QVERIFY(jefe.canEditRole(Perm::Ventas | Perm::Descuentos, Perm::Descuentos, 3));
        QVERIFY(!jefe.canEditRole(Perm::Ventas | Perm::Descuentos, 0, 3));
        QVERIFY(supervisor.canEditRole(Perm::Ventas | Perm::Descuentos, 0, 3));
    }
};

QTEST_GUILESS_MAIN(PermissionsTest)
#include "PermissionsTest.moc"
