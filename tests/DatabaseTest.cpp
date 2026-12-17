#include <QTest>
#include <QTemporaryDir>
#include <QSettings>
#include "../src/database/include/DatabaseManager.h"
#include "../src/database/include/ProductRepository.h"
#include "../src/database/include/SaleRepository.h"
#include "../src/database/include/UserRepository.h"
#include "../src/database/include/StoreConfigRepository.h"
#include "../src/database/include/CustomerRepository.h"

// Recorre el SQL de la app contra SQLite, o contra PostgreSQL si OPENPOS_TEST_PG="host:puerto:base:usuario".
// Debe ser una base vacía: la prueba crea el esquema.
class DatabaseTest : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;

    static Product product(const QString &barcode, const QString &title) {
        Product p;
        p.barcode = barcode;
        p.title = title;
        p.price = 10.5;
        return p;
    }

private slots:
    void initTestCase() {
        QCoreApplication::setOrganizationName("OpenPOSTest");
        QCoreApplication::setApplicationName("DatabaseTest");
        DbConnection c;
        const QStringList pg = qEnvironmentVariable("OPENPOS_TEST_PG").split(':');
        if (pg.size() == 4) {
            c.host = pg[0];
            c.port = pg[1].toInt();
            c.name = pg[2];
            c.user = pg[3];
            QString error;
            c.serverCert = DatabaseManager::fetchServerCertificate(c.host, c.port, &error).toPem();
            QVERIFY2(!c.serverCert.isEmpty(), qPrintable(error));
        }
        DatabaseManager::saveCentral(c);
        QVERIFY2(DatabaseManager::instance().open(m_dir.filePath("pos.db")), qPrintable(DatabaseManager::instance().lastError()));
        QCOMPARE(DatabaseManager::instance().isCentral(), pg.size() == 4);
    }

    void cleanupTestCase() { DatabaseManager::saveCentral({}); }

    void seededAdminAndConfig() {
        QVERIFY(UserRepository::authenticate("admin", "admin123").has_value());
        StoreConfig cfg = StoreConfigRepository::load();
        QCOMPARE(cfg.storeName, QString("Mi Tienda"));
        QVERIFY(!cfg.logoCorner); // por omisión, arriba
        cfg.telegramEnabled = true;
        cfg.logoCorner = true;
        QVERIFY(StoreConfigRepository::save(cfg));
        QVERIFY(StoreConfigRepository::load().telegramEnabled);
        QVERIFY(StoreConfigRepository::load().logoCorner);
    }

    void products() {
        Product p = product("750111", "Leche Entera");
        p.soldByWeight = true;
        p.category = "lácteos";
        p.custom["Marca"] = "Lala";
        QVERIFY(ProductRepository::create(p));
        QVERIFY(p.id > 0);
        Product b = product("750222", "Bolillo");
        b.category = "Pan";
        QVERIFY(ProductRepository::create(b));
        QVERIFY(b.id > p.id);

        auto found = ProductRepository::search("LECHE"); // sin distinguir mayúsculas, como antes en SQLite
        QCOMPARE(found.size(), 1);
        QVERIFY(found[0].soldByWeight);
        QCOMPARE(found[0].custom.value("Marca").toString(), QString("Lala"));
        Product lala = found[0];
        lala.custom["Proveedor"] = "Lácteos SA";
        QVERIFY(ProductRepository::update(lala));
        QVERIFY(ProductRepository::removeCustomField("Marca")); // se va de todos; los demás campos se quedan
        QCOMPARE(ProductRepository::findById(p.id)->custom, QVariantMap({{"Proveedor", "Lácteos SA"}}));
        QVERIFY(ProductRepository::removeCustomField("No existe"));
        QCOMPARE(ProductRepository::categories(), QStringList({"lácteos", "Pan"}));
        QVERIFY(ProductRepository::renameCategory("Pan", "Panadería"));
        QCOMPARE(ProductRepository::findById(b.id)->category, QString("Panadería"));
        QVERIFY(!ProductRepository::create(b)); // código repetido
        QVERIFY(ProductRepository::setActive(b.id, false));
        QCOMPARE(ProductRepository::all(true).size(), 1);
    }

    void stockSaleReturnCut() {
        const User admin = *UserRepository::findByUsername("admin");
        Product p = *ProductRepository::findByBarcode("750111");
        QVERIFY(ProductRepository::addStock(p, 1000, admin));
        QCOMPARE(ProductRepository::stockEntries().size(), 1);

        Sale s;
        s.timestamp = QDateTime::currentDateTime();
        s.userId = admin.id;
        s.sellerName = admin.fullName;
        SaleItem it;
        it.productId = p.id;
        it.title = p.title;
        it.quantity = 250;
        it.unitPrice = 0.02;
        s.items << it;
        QVERIFY(SaleRepository::create(s));
        QVERIFY(s.id > 0);
        QCOMPARE(ProductRepository::findById(p.id)->stock, 750.0);
        QCOMPARE(SaleRepository::salesForDay(QDate::currentDate()).size(), 1);
        QCOMPARE(SaleRepository::totalSalesSince(admin.id, QDateTime(QDate::currentDate(), QTime(0, 0))), 5.0);

        Sale card = s; // con tarjeta: no cuenta en el efectivo del corte; el cliente queda, el RFC no
        card.id = -1;
        card.uuid.clear();
        card.paymentMethod = "tarjeta";
        card.customerName = "Lucía";
        card.customerRfc = "HELL850312AB1";
        QVERIFY(SaleRepository::create(card));
        const QDateTime today(QDate::currentDate(), QTime(0, 0));
        QCOMPARE(SaleRepository::totalSalesSince(admin.id, today), 5.0);
        QCOMPARE(SaleRepository::totalSalesSince(admin.id, today, "tarjeta"), 5.0);
        const auto day = SaleRepository::salesForDay(QDate::currentDate());
        QCOMPARE(day.size(), 2);
        const Sale &saved = day[0].id == card.id ? day[0] : day[1]; // sin ORDER BY: no depender del orden
        QCOMPARE(saved.customerName, QString("Lucía"));
        QCOMPARE(saved.paymentMethod, QString("tarjeta"));
        QVERIFY(saved.customerRfc.isEmpty());
        QCOMPARE(saved.cardAmount, 5.0);
        QVERIFY(ProductRepository::adjustStock(p.id, 250)); // deja las existencias como antes de esta venta

        Sale mixed = card; // mixto: $2 con tarjeta y $3 en efectivo
        mixed.id = -1;
        mixed.uuid.clear();
        mixed.paymentMethod = "mixto";
        mixed.cardAmount = 6; // más que el total: se rechaza
        QVERIFY(!SaleRepository::create(mixed));
        mixed.cardAmount = 2;
        QVERIFY(SaleRepository::create(mixed));
        QCOMPARE(SaleRepository::totalSalesSince(admin.id, today), 8.0);
        QCOMPARE(SaleRepository::totalSalesSince(admin.id, today, "tarjeta"), 7.0);
        QVERIFY(ProductRepository::adjustStock(p.id, 250));

        ReturnRecord r;
        r.saleId = s.id;
        r.productId = p.id;
        r.productTitle = p.title;
        r.quantity = 50;
        r.userId = admin.id;
        r.sellerName = admin.fullName;
        r.timestamp = QDateTime::currentDateTime();
        QVERIFY(SaleRepository::createReturn(r));
        QCOMPARE(SaleRepository::allReturns(true).size(), 1);
        QVERIFY(SaleRepository::markReturnNotified(r.id));
        QCOMPARE(SaleRepository::allReturns(true).size(), 0);

        CashCut c;
        c.userId = admin.id;
        c.sellerName = admin.fullName;
        c.timestamp = QDateTime::currentDateTime();
        c.systemTotal = 5;
        c.cardTotal = 5;
        QVERIFY(SaleRepository::createCashCut(c));
        QVERIFY(c.id > 0);
        QCOMPARE(SaleRepository::allCashCuts().at(0).cardTotal, 5.0);
        QVERIFY(SaleRepository::lastCutTimestamp(admin.id).isValid());
    }

    void users() {
        const User admin = *UserRepository::findByUsername("admin");
        QVERIFY(!UserRepository::remove(admin.id, admin)); // tiene ventas: el historial se protege
        QVERIFY(DatabaseManager::deletions().isEmpty());   // y el intento fallido no deja rastro a medias
        User u;
        u.username = "ana";
        u.fullName = "Ana";
        QVERIFY(UserRepository::create(u, "1234"));
        QVERIFY(UserRepository::setActive(u.id, false));
        QVERIFY(!UserRepository::authenticate("ana", "1234").has_value());
        QVERIFY(UserRepository::remove(u.id, admin));
        QVERIFY(!UserRepository::findByUsername("ana"));
        const Deletion d = DatabaseManager::deletions().first(); // el borrado queda anotado: qué, quién y cuándo
        QCOMPARE(d.table, QString("users"));
        QCOMPARE(d.rowId, u.id);
        QCOMPARE(d.label, QString("ana"));
        QCOMPARE(d.userName, QString("admin"));
        QVERIFY(d.timestamp.isValid());
        QVERIFY(!UserRepository::remove(u.id, admin)); // ya no existe: no se anota otra vez
        QCOMPARE(DatabaseManager::deletions().size(), 1);
    }

    void customers() {
        Customer c;
        c.name = "  Juan   Pérez ";
        c.phone = "abc";
        QVERIFY(!CustomerRepository::validate(c).isEmpty()); // teléfono sin dígitos
        c.phone = "(555) 123-4567";
        c.email = "juan@";
        QVERIFY(!CustomerRepository::validate(c).isEmpty());
        c.email = "";
        c.rfc = "peja800101ab1";
        c.discount = 101;
        QVERIFY(!CustomerRepository::save(c)); // descuento fuera de rango
        c.discount = 10;
        QVERIFY(CustomerRepository::save(c));
        QCOMPARE(c.name, QString("Juan Pérez"));
        QCOMPARE(CustomerRepository::all().at(0).rfc, QString("PEJA800101AB1"));
        c.rfc = "XYZ";
        QVERIFY(!CustomerRepository::save(c));
        c.rfc = "";
        c.discount = 5;
        QVERIFY(CustomerRepository::save(c)); // edita, no duplica
        QCOMPARE(CustomerRepository::all().size(), 1);
        QCOMPARE(CustomerRepository::all().at(0).discount, 5.0);
        QCOMPARE(c.number.size(), 10); // asignado al guardar: segundos UNIX
        QCOMPARE(CustomerRepository::findByNumber(c.number)->id, c.id);
        QVERIFY(!CustomerRepository::findByNumber(""));
        QVERIFY(CustomerRepository::phoneEndsWith(c, "4567")); // (555) 123-4567
        QVERIFY(!CustomerRepository::phoneEndsWith(c, "1234"));
        QVERIFY(!CustomerRepository::phoneEndsWith(c, ""));
        Customer other{-1, c.number, "Ana", "5551234567"};
        QVERIFY(!CustomerRepository::validate(other).isEmpty()); // número repetido
        other.number = "";
        QVERIFY(CustomerRepository::save(other)); // mismo segundo: toma el siguiente libre
        QVERIFY(other.number != c.number);
        QVERIFY(CustomerRepository::remove(other.id, *UserRepository::findByUsername("admin")));
        QVERIFY(CustomerRepository::remove(c.id, *UserRepository::findByUsername("admin")));
        QCOMPARE(DatabaseManager::deletions().first().table, QString("customers"));
        QVERIFY(DatabaseManager::deletions().first().label.isEmpty()); // sin datos personales del cliente
        QVERIFY(CustomerRepository::all().isEmpty());
    }

    void failedRowDoesNotAbortImport() {
        // Lo que hace la importación: en PostgreSQL un error dentro de la transacción la invalida entera.
        auto &mgr = DatabaseManager::instance();
        QVERIFY(mgr.begin());
        QSqlDatabase &db = mgr.db();
        Product dup = product("750111", "Repetido");
        QSqlQuery(db).exec("SAVEPOINT fila");
        QVERIFY(!ProductRepository::create(dup));
        QSqlQuery(db).exec("ROLLBACK TO SAVEPOINT fila");
        QSqlQuery(db).exec("RELEASE SAVEPOINT fila");
        Product ok = product("750333", "Nuevo");
        QSqlQuery(db).exec("SAVEPOINT fila");
        QVERIFY(ProductRepository::create(ok)); // sin categoría
        QVERIFY(ok.id > 0);
        QSqlQuery(db).exec("RELEASE SAVEPOINT fila");
        QVERIFY(mgr.commit());
        QVERIFY(ProductRepository::findByBarcode("750333").has_value());
    }

    // Lo que usa scripts/update.cmake (OpenPOS --backup): un SQLite con los datos de la base en uso, sea local o central.
    void backupCopiesData() {
        const QString dest = m_dir.filePath("respaldo.db");
        QCOMPARE(DatabaseManager::backup(m_dir.filePath("pos.db"), dest), QString());
        QVERIFY(!DatabaseManager::backup(m_dir.filePath("pos.db"), dest).isEmpty()); // nunca encima de otro archivo
        QVERIFY(QFile::exists(dest)); // y el que ya estaba sigue ahí
        int products = 0;
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "revisa-respaldo");
            db.setDatabaseName(dest);
            QVERIFY(db.open());
            QSqlQuery q(db);
            QVERIFY(q.exec("SELECT COUNT(*) FROM products") && q.next());
            products = q.value(0).toInt();
            QVERIFY(q.exec("SELECT store_name FROM store_config") && q.next());
            db.close();
        }
        QSqlDatabase::removeDatabase("revisa-respaldo");
        QSqlQuery live(DatabaseManager::instance().db());
        QVERIFY(live.exec("SELECT COUNT(*) FROM products") && live.next());
        QVERIFY(products > 0);
        QCOMPARE(products, live.value(0).toInt());
    }

    void reconnectsAfterServerDrop() {
        if (!DatabaseManager::instance().isCentral()) QSKIP("Solo con base central");
        // Como un reinicio del servidor: PostgreSQL cierra la conexión de la app.
        auto dropAppConnection = [] {
            const DbConnection c = DatabaseManager::central();
            {
                QSqlDatabase admin = QSqlDatabase::addDatabase("QPSQL", "corta");
                admin.setHostName(c.host);
                admin.setPort(c.port);
                admin.setDatabaseName(c.name);
                admin.setUserName(c.user);
                QVERIFY(admin.open());
                QVERIFY(QSqlQuery(admin).exec("SELECT pg_terminate_backend(pid) FROM pg_stat_activity "
                                              "WHERE datname = current_database() AND pid <> pg_backend_pid()"));
            }
            QSqlDatabase::removeDatabase("corta");
        };

        dropAppConnection();
        QTest::qWait(2100);
        QVERIFY(!ProductRepository::all(false).isEmpty()); // se reconectó sola

        // A mitad de una transacción no: lo hecho en ella se perdió, y reabrir guardaría solo el resto.
        auto &mgr = DatabaseManager::instance();
        QVERIFY(mgr.begin());
        dropAppConnection();
        QTest::qWait(2100);
        Product p = product("750999", "Después del corte");
        QVERIFY(!ProductRepository::create(p));
        mgr.rollback();
        QTest::qWait(2100);
        QVERIFY(ProductRepository::create(p)); // ya fuera de la transacción, vuelve sola
    }

    void sellsOfflineAndUploadsOnReconnect() {
        auto &mgr = DatabaseManager::instance();
        if (!mgr.isCentral()) QSKIP("Solo con base central");
        mgr.sync(); // copia local al día (productos creados en esta prueba)
        const User admin = *UserRepository::findByUsername("admin");
        const Product before = *ProductRepository::findByBarcode("750111");
        auto central = [](const QString &sql) { // consulta directa a la central, aparte de la app
            QVariant v;
            {
                QSqlDatabase db = QSqlDatabase::addDatabase("QPSQL", "revisa");
                const DbConnection c = DatabaseManager::central();
                db.setHostName(c.host);
                db.setPort(c.port);
                db.setDatabaseName(c.name);
                db.setUserName(c.user);
                QSqlQuery q(db);
                if (db.open() && q.exec(sql) && q.next()) v = q.value(0);
            }
            QSqlDatabase::removeDatabase("revisa");
            return v;
        };
        const int salesBefore = central("SELECT COUNT(*) FROM sales").toInt();

        // Conexión de control abierta antes de cerrar la puerta: sigue viva para volver a abrirla.
        const DbConnection c = DatabaseManager::central();
        QSqlDatabase control = QSqlDatabase::addDatabase("QPSQL", "control");
        control.setHostName(c.host);
        control.setPort(c.port);
        control.setDatabaseName("postgres"); // no se pueden cerrar las conexiones de la base en la que uno está
        control.setUserName(c.user);
        QVERIFY(control.open());
        QVERIFY(QSqlQuery(control).exec(QString("ALTER DATABASE %1 ALLOW_CONNECTIONS false").arg(c.name))); // servidor "caído"
        QVERIFY(QSqlQuery(control).exec(QString("SELECT pg_terminate_backend(pid) FROM pg_stat_activity WHERE datname = '%1'").arg(c.name)));
        QTest::qWait(2100);

        // Sin conexión: se sigue encontrando el producto y se puede vender.
        const auto offlineProduct = ProductRepository::findByBarcode("750111");
        QVERIFY(mgr.isOffline());
        QVERIFY(offlineProduct.has_value());
        QVERIFY(UserRepository::authenticate("admin", "admin123").has_value());
        Sale s;
        s.timestamp = QDateTime::currentDateTime();
        s.userId = admin.id;
        s.sellerName = admin.fullName;
        s.items << SaleItem{before.id, before.title, 10, 0.02, 0, true};
        QVERIFY(SaleRepository::create(s));
        QCOMPARE(mgr.pendingSales(), 1);
        QCOMPARE(ProductRepository::findByBarcode("750111")->stock, before.stock - 10); // en la copia local
        ReturnRecord r;
        r.productId = before.id;
        r.productTitle = before.title;
        r.quantity = 1;
        r.userId = admin.id;
        r.sellerName = admin.fullName;
        r.timestamp = QDateTime::currentDateTime();
        QVERIFY(!SaleRepository::createReturn(r)); // lo demás necesita la central

        // Vuelve el servidor: la sonda reconecta sola y sube la venta.
        QVERIFY(QSqlQuery(control).exec(QString("ALTER DATABASE %1 ALLOW_CONNECTIONS true").arg(c.name)));
        QTRY_VERIFY_WITH_TIMEOUT(!mgr.isOffline() && mgr.pendingSales() == 0, 20000);
        QCOMPARE(central("SELECT COUNT(*) FROM sales").toInt(), salesBefore + 1);
        QCOMPARE(central(QString("SELECT stock FROM products WHERE id = %1").arg(before.id)).toDouble(), before.stock - 10);

        // Subirla de nuevo (la app se cerró antes de borrarla de la copia) no la duplica ni descuenta dos veces.
        QVERIFY(SaleRepository::create(s));
        QCOMPARE(central("SELECT COUNT(*) FROM sales").toInt(), salesBefore + 1);
        QCOMPARE(central(QString("SELECT stock FROM products WHERE id = %1").arg(before.id)).toDouble(), before.stock - 10);
        control.close();
    }
};

QTEST_GUILESS_MAIN(DatabaseTest)
#include "DatabaseTest.moc"
