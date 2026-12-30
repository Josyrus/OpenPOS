#include <QTest>
#include "SpanishTexts.h"
#include "../src/services/include/TlsIdentity.h"
#include <QTemporaryDir>
#include <QSqlQuery>
#include <QSqlError>
#include "../src/database/include/DatabaseManager.h"
#include "../src/database/include/ProductRepository.h"
#include "../src/database/include/SaleRepository.h"
#include "../src/database/include/UserRepository.h"
#include "../src/database/include/StoreConfigRepository.h"

// pos.db local -> base central. Necesita OPENPOS_TEST_PG="host:puerto:base:usuario" con una base vacía.
class MigrationTest : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;
    DbConnection m_pg;

    int count(const QString &table) {
        QSqlQuery q(QSqlDatabase::database("verificar"));
        return q.exec("SELECT COUNT(*) FROM " + table) && q.next() ? q.value(0).toInt() : -1;
    }

private slots:
    void initTestCase() {
        installSpanishTexts();
        const QStringList pg = qEnvironmentVariable("OPENPOS_TEST_PG").split(':');
        if (pg.size() != 4) QSKIP("Sin OPENPOS_TEST_PG: no hay PostgreSQL de prueba");
        m_pg.host = pg[0];
        m_pg.port = pg[1].toInt();
        m_pg.name = pg[2];
        m_pg.user = pg[3];
        QString error;
        m_pg.serverCert = DatabaseManager::fetchServerCertificate(m_pg.host, m_pg.port, &error).toPem();
        QVERIFY2(!m_pg.serverCert.isEmpty(), qPrintable(error));
        QCoreApplication::setOrganizationName("OpenPOSTest");
        QCoreApplication::setApplicationName("MigrationTest");
        DatabaseManager::saveCentral({}); // la app abre el pos.db local
        QVERIFY(DatabaseManager::instance().open(m_dir.filePath("pos.db")));
        { // ya no hay administrador de fábrica: se crea como en la pantalla de bienvenida
            User admin;
            admin.username = "admin";
            admin.fullName = "Administrador";
            admin.role = Role::Admin;
            QVERIFY(!UserRepository::hasAdmin() || UserRepository::findByUsername("admin"));
            if (!UserRepository::findByUsername("admin")) QVERIFY(UserRepository::create(admin, "admin123"));
            QVERIFY(UserRepository::hasAdmin());
        }

        const User admin = *UserRepository::findByUsername("admin");
        Product p;
        p.barcode = "750111";
        p.title = "Queso";
        p.price = 0.15;
        p.trackStock = true;
        p.soldByWeight = ByWeight;
        p.category = "Lácteos";
        p.image = QByteArray("\x89PNG\x00\x01", 6);
        QVERIFY(ProductRepository::create(p));
        QVERIFY(ProductRepository::addStock(p, 500, admin));
        QSqlQuery noId(DatabaseManager::instance().db());
        QVERIFY(noId.exec("INSERT INTO custom_fields (name, type) VALUES ('Talla', 'texto')"));
        QVERIFY(noId.exec(QString("INSERT INTO product_models (product_id, glb) VALUES (%1, X'676C54')").arg(p.id)));
        Sale s;
        s.timestamp = QDateTime::currentDateTime();
        s.userId = admin.id;
        s.sellerName = admin.fullName;
        s.items << SaleItem{p.id, p.title, 100, 0.15, 0, ByWeight};
        QVERIFY(SaleRepository::create(s));
        ReturnRecord r;
        r.saleId = s.id;
        r.productId = p.id;
        r.productTitle = p.title;
        r.quantity = 10;
        r.userId = admin.id;
        r.sellerName = admin.fullName;
        r.timestamp = QDateTime::currentDateTime();
        QVERIFY(SaleRepository::createReturn(r));
        StoreConfig cfg = StoreConfigRepository::load();
        cfg.storeName = "Abarrotes Prueba";
        cfg.telegramEnabled = true;
        QVERIFY(StoreConfigRepository::save(cfg));

        QSqlDatabase v = QSqlDatabase::addDatabase("QPSQL", "verificar");
        v.setHostName(m_pg.host);
        v.setPort(m_pg.port);
        v.setDatabaseName(m_pg.name);
        v.setUserName(m_pg.user);
        QVERIFY(v.open());
    }

    void connectsOnlyToTheTrustedServer() {
        QVERIFY2(DatabaseManager::testConnection(m_pg).isEmpty(), "con el certificado confirmado conecta");
        QTemporaryDir other; // otro certificado cualquiera: como un equipo que se hace pasar por el servidor
        QSslCertificate cert;
        QSslKey key;
        QString error;
        QVERIFY(TlsIdentity::load(other.path(), &cert, &key, &error));
        DbConnection impostor = m_pg;
        impostor.serverCert = cert.toPem();
        QVERIFY(!DatabaseManager::testConnection(impostor).isEmpty());
        impostor.serverCert.clear();
        QVERIFY(!DatabaseManager::testConnection(impostor).isEmpty());

        QSqlDatabase v = QSqlDatabase::addDatabase("QPSQL", "cifrado");
        v.setHostName(m_pg.host);
        v.setPort(m_pg.port);
        v.setDatabaseName(m_pg.name);
        v.setUserName(m_pg.user);
        v.setConnectOptions("sslmode=disable");
        QVERIFY2(!v.open(), "el servidor de prueba debe rechazar conexiones sin cifrar (hostssl en pg_hba.conf)");
    }

    void migratesOverFreshCentral() {
        // Como si una caja ya se hubiera conectado: esquema creado, con su admin y su configuración.
        int rows = -1;
        QVERIFY(DatabaseManager::migrateToCentral(m_dir.filePath("vacio.db"), m_pg, &rows).contains("No hay datos"));
        QFile(m_dir.filePath("vacio.db")).open(QIODevice::WriteOnly); // SQLite vacío: solo crea el esquema en la central
        QCOMPARE(DatabaseManager::migrateToCentral(m_dir.filePath("vacio.db"), m_pg, &rows), QString());
        QSqlQuery seed(QSqlDatabase::database("verificar"));
        QVERIFY(seed.exec("INSERT INTO users (username, password_hash, salt, full_name, role, active, created_at) "
                          "VALUES ('admin', 'x', 'y', 'Administrador', 'admin', TRUE, 'hoy')"));
        QVERIFY(seed.exec("INSERT INTO store_config (id, store_name) VALUES (1, 'Mi Tienda')"));

        QCOMPARE(DatabaseManager::migrateToCentral(m_dir.filePath("pos.db"), m_pg, &rows), QString());
        QVERIFY(rows > 0);
        QCOMPARE(count("users"), 1);
        QCOMPARE(count("products"), 1);
        QCOMPARE(count("sales"), 1);
        QCOMPARE(count("sale_items"), 1);
        QCOMPARE(count("returns"), 1);
        QCOMPARE(count("stock_entries"), 1);
        QCOMPARE(count("custom_fields"), 1); // sin columna id, igual que product_models
        QCOMPARE(count("product_models"), 1);

        QSqlQuery q(QSqlDatabase::database("verificar"));
        QVERIFY(q.exec("SELECT sold_by_weight, image, category, stock FROM products"));
        QVERIFY(q.next());
        QCOMPARE(q.value(0).toBool(), true);
        QCOMPARE(q.value(1).toByteArray(), QByteArray("\x89PNG\x00\x01", 6));
        QCOMPARE(q.value(2).toString(), QString("Lácteos"));
        QCOMPARE(q.value(3).toDouble(), 410.0); // 500 - 100 + 10
        QVERIFY(q.exec("SELECT store_name, telegram_enabled FROM store_config"));
        QVERIFY(q.next());
        QCOMPARE(q.value(0).toString(), QString("Abarrotes Prueba"));
        QVERIFY(q.value(1).toBool());
        QVERIFY(q.exec("SELECT password_hash FROM users WHERE username = 'admin'"));
        QVERIFY(q.next() && q.value(0).toString() != "x"); // el admin es el de la computadora, no el de la central

        // Las secuencias siguen después de los id copiados: la siguiente venta no choca.
        QVERIFY2(q.exec("INSERT INTO products (barcode, title, price) VALUES ('750222', 'Pan', 2) RETURNING id"),
                 qPrintable(q.lastError().text()));
        QVERIFY(q.next() && q.value(0).toInt() > 1);
    }

    void refusesCentralWithData() {
        int rows = -1;
        QVERIFY(DatabaseManager::migrateToCentral(m_dir.filePath("pos.db"), m_pg, &rows).contains("ya tiene datos"));
        QCOMPARE(rows, 0);
        QCOMPARE(count("products"), 2); // nada cambió
        QCOMPARE(count("sales"), 1);
    }

    void cleanupTestCase() { DatabaseManager::saveCentral({}); }
};

QTEST_GUILESS_MAIN(MigrationTest)
#include "MigrationTest.moc"
