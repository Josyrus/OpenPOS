#include <QTest>
#include "../src/models/User.h"

// Quién puede desactivar o cambiar la contraseña de quién.
class PermissionsTest : public QObject {
    Q_OBJECT
    static User as(Role r) { User u; u.role = r; return u; }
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
    }
};

QTEST_GUILESS_MAIN(PermissionsTest)
#include "PermissionsTest.moc"
