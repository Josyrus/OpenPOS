#include <QTest>
#include <QSqlDatabase>
#include <QSqlQuery>
#include "../src/services/include/ServerEncryption.h"

// "Preparar servidor": deja PostgreSQL aceptando de la red solo conexiones cifradas.
class ServerEncryptionTest : public QObject {
    Q_OBJECT
private slots:
    void hbaOnlyEncryptedFromTheNetwork() {
        const QStringList before = {
            "# comentario",
            "local   all  all                 peer",
            "host    all  all  127.0.0.1/32   scram-sha-256", // esta misma computadora: se queda
            "host    openpos openpos 192.168.1.0/24 md5",       // la red: pasa a cifrado
            "host    otra  otro  10.0.0.0/8   md5",             // otra base: no es nuestra
            "host    replication all 0.0.0.0/0 md5",
        };
        const QStringList after = ServerEncryption::hardenHba(before, "openpos", "openpos", "192.168.1.0/24");
        QCOMPARE(after[2], before[2]);
        QCOMPARE(after[3], QString("hostssl    openpos openpos 192.168.1.0/24 md5"));
        QCOMPARE(after[4], before[4]);
        QCOMPARE(after[5], before[5]);
        QVERIFY(after.last().startsWith("hostssl openpos openpos 192.168.1.0/24 scram-sha-256"));
        // Otra vez: no duplica la línea.
        QCOMPARE(ServerEncryption::hardenHba(after, "openpos", "openpos", "192.168.1.0/24"), after);
    }

    // Con un PostgreSQL desechable: OPENPOS_TEST_PG_SETUP="host:puerto:superusuario". Le cambia la configuración.
    void preparesARealServer() {
        const QStringList pg = qEnvironmentVariable("OPENPOS_TEST_PG_SETUP").split(':');
        if (pg.size() != 3) QSKIP("Sin OPENPOS_TEST_PG_SETUP");
        ServerEncryption::Request r;
        r.host = pg[0];
        r.port = pg[1].toInt();
        r.superUser = pg[2];
        r.network = "127.0.0.0/8";
        r.database = "openpos_test";
        r.dbUser = pg[2];
        const auto first = ServerEncryption::setup(r);
        QVERIFY2(first.error.isEmpty(), qPrintable(first.error));
        QVERIFY(!first.serverCert.isEmpty());
        const auto again = ServerEncryption::setup(r); // se puede repetir: misma huella, las cajas no reconfirman
        QVERIFY2(again.error.isEmpty(), qPrintable(again.error));
        QCOMPARE(again.fingerprint, first.fingerprint);

        auto opens = [&](const QString &sslmode) {
            bool ok;
            {
                QSqlDatabase db = QSqlDatabase::addDatabase("QPSQL", "prueba-" + sslmode);
                db.setHostName("127.0.0.1"); // por la red (TCP), no por el socket local
                db.setPort(r.port);
                db.setDatabaseName("postgres");
                db.setUserName(r.superUser);
                db.setConnectOptions("sslmode=" + sslmode);
                ok = db.open();
            }
            QSqlDatabase::removeDatabase("prueba-" + sslmode);
            return ok;
        };
        QVERIFY(opens("require"));
        // Desde aquí solo se entra por 127.0.0.1, que se deja sin exigir cifrado: se revisan las reglas.
        QSqlDatabase db = QSqlDatabase::addDatabase("QPSQL", "reglas");
        db.setHostName(r.host);
        db.setPort(r.port);
        db.setDatabaseName("postgres");
        db.setUserName(r.superUser);
        QVERIFY(db.open());
        QSqlQuery q(db);
        QVERIFY(q.exec("SELECT count(*) FROM pg_hba_file_rules WHERE type = 'hostssl' AND 'openpos_test' = ANY(database) "
                       "AND address = '127.0.0.0'"));
        QVERIFY(q.next());
        QCOMPARE(q.value(0).toInt(), 1);
        QVERIFY(q.exec("SELECT (pg_stat_file(setting || '/openpos-server.key')).size > 0 FROM pg_settings WHERE name = 'data_directory'"));
    }
};

QTEST_GUILESS_MAIN(ServerEncryptionTest)
#include "ServerEncryptionTest.moc"
