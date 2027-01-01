#include <QTest>
#include "SpanishTexts.h"
#include "../src/services/include/PasswordUtil.h"
#include <QCryptographicHash>
#include <QTemporaryDir>
#include <QImage>
#include <QSettings>
#include <QSqlQuery>
#include <QTimer>
#include <QSemaphore>
#include <QThread>
#include "../src/database/include/DatabaseManager.h"
#include "../src/database/include/ProductRepository.h"
#include "../src/database/include/LotRepository.h"
#include "../src/database/include/SupplierRepository.h"
#include "../src/database/include/SaleRepository.h"
#include "../src/database/include/ReportRepository.h"
#include "../src/database/include/UserRepository.h"
#include "../src/database/include/RoleRepository.h"
#include "../src/database/include/StoreConfigRepository.h"
#include "../src/database/include/CustomerRepository.h"
#include "../src/database/include/PromotionRepository.h"
#include "../src/database/include/OrderRepository.h"
#include "../src/database/include/RestaurantRepository.h"

// Recorre el SQL de la app contra SQLite, o contra PostgreSQL si OPENPOS_TEST_PG="host:puerto:base:usuario".
// Debe ser una base vacía: la prueba crea el esquema.
class DatabaseTest : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;

    // Lo cobrado hoy en esta caja, por medio de pago.
    static double sold(const QString &method = "efectivo") {
        double sum = 0;
        for (const SellerTotals &t : SaleRepository::salesBySeller(QDateTime(QDate::currentDate(), QTime(0, 0))))
            sum += method == "tarjeta" ? t.card : method == "transferencia" ? t.transfer : method == "vales" ? t.vale : t.cash;
        return sum;
    }

    static Product product(const QString &barcode, const QString &title) {
        Product p;
        p.barcode = barcode;
        p.title = title;
        p.price = 10.5;
        p.trackStock = true;
        return p;
    }

private slots:
    // En la base siempre va lo mismo; cada caja lo ve en su idioma, y lo escrito a mano no se toca.
    void storedTextsAreShownInEachLanguage() {
        const QString reason = "Falla: Dañado — se cayó", component = "Uso interno · Componente de Kit";
        QCOMPARE(StoredText::showReason(reason), reason); // en español se ve tal cual
        TextsFile english("en");
        QVERIFY(QCoreApplication::installTranslator(&english));
        QCOMPARE(StoredText::showReason(reason), QString("Defect: Damaged — se cayó"));
        QCOMPARE(StoredText::showReason(component), QString("Internal use · Component of Kit"));
        QCOMPARE(StoredText::showReason("Devolución de la venta #12"), QString("Return of sale #12"));
        QCOMPARE(StoredText::showReason("Pago del refresco"), QString("Pago del refresco"));
        QCOMPARE(StoredText::saveReason("Damaged"), QString("Dañado"));
        QCOMPARE(StoredText::saveReason("Broken box"), QString("Broken box"));
        QCOMPARE(StoredText::showRole("Gerente"), QString("Manager"));
        QCOMPARE(StoredText::saveRole(" Manager "), QString("Gerente"));
        QCOMPARE(StoredText::showRole("Almacén"), QString("Almacén"));
        QCoreApplication::removeTranslator(&english);
    }

    void initTestCase() {
        installSpanishTexts();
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
        { // ya no hay administrador de fábrica: se crea como en la pantalla de bienvenida
            User admin;
            admin.username = "admin";
            admin.fullName = "Administrador";
            admin.role = Role::Admin;
            QVERIFY(!UserRepository::hasAdmin() || UserRepository::findByUsername("admin"));
            if (!UserRepository::findByUsername("admin")) QVERIFY(UserRepository::create(admin, "admin123"));
            QVERIFY(UserRepository::hasAdmin());
        }
    }

    void cleanupTestCase() { DatabaseManager::saveCentral({}); }

    void seededAdminAndConfig() {
        QVERIFY(UserRepository::authenticate("admin", "admin123").has_value());
        QCOMPARE(UserRepository::findByUsername("admin")->perms, qint64(Perm::All));
        StoreConfig cfg = StoreConfigRepository::load();
        QCOMPARE(cfg.storeName, QString("Mi Tienda"));
        QVERIFY(!cfg.logoCorner); // por omisión, arriba
        QVERIFY(cfg.paymentCopy); // por omisión, sale el comprobante para el negocio
        QVERIFY(!cfg.blindCut);   // por omisión, el corte muestra lo esperado
        QVERIFY(cfg.hiddenSections.isEmpty()); // por omisión, todas las secciones
        cfg.hiddenSections = {"clientes", "ventas", "registros"}; // "ventas" no se apaga: se descarta
        QVERIFY(StoreConfigRepository::save(cfg));
        QCOMPARE(StoreConfigRepository::load().hiddenSections, QStringList({"clientes", "registros"}));
        cfg.hiddenSections.clear();
        QVERIFY(StoreConfigRepository::save(cfg));
        cfg.telegramEnabled = true;
        cfg.taxId = "XAXX010101000";
        cfg.address = "Av. Hidalgo 123, Centro";
        cfg.contactInfo = "Tel. 55 1234 5678";
        cfg.logoCorner = true;
        cfg.blindCut = true;
        cfg.paymentCopy = false;
        QVERIFY(StoreConfigRepository::save(cfg));
        QCOMPARE(StoreConfigRepository::load().taxId, cfg.taxId);
        QCOMPARE(StoreConfigRepository::load().address, cfg.address);
        QCOMPARE(StoreConfigRepository::load().contactInfo, cfg.contactInfo);
        QVERIFY(StoreConfigRepository::load().blindCut);
        QVERIFY(!StoreConfigRepository::load().paymentCopy);
        QVERIFY(StoreConfigRepository::load().telegramEnabled);
        QVERIFY(StoreConfigRepository::load().logoCorner);
        cfg.transferInfo = "CLABE 012180001234567891";
        cfg.codiPayload = R"({"TYP":20,"v":{"DEV":"x"}})";
        QVERIFY(StoreConfigRepository::save(cfg));
        QCOMPARE(StoreConfigRepository::load().codiPayload, cfg.codiPayload);
        QCOMPARE(StoreConfigRepository::load().transferInfo, cfg.transferInfo);
        // Los tres datos en un solo campo, como se guardaba antes: se reparten.
        cfg.transferInfo = "CLABE 012180001234567891 · Juan Pérez · BBVA";
        QVERIFY(StoreConfigRepository::save(cfg));
        cfg = StoreConfigRepository::load();
        QCOMPARE(cfg.transferInfo, QString("012180001234567891"));
        QCOMPARE(cfg.transferHolder, QString("Juan Pérez"));
        QCOMPARE(cfg.transferBank, QString("BBVA"));
        cfg.transferBank = "Banorte";
        QVERIFY(StoreConfigRepository::save(cfg));
        QCOMPARE(StoreConfigRepository::load().transferBank, QString("Banorte"));
        cfg.codiPayload.clear();
        QVERIFY(StoreConfigRepository::save(cfg));
        QVERIFY(StoreConfigRepository::load().codiPayload.isEmpty());
    }

    void products() {
        Product p = product("750111", "Leche Entera");
        p.soldByWeight = ByWeight;
        p.category = "lácteos";
        p.custom["Marca"] = "Lala";
        const QMap<double, double> tiers{{5000, 0.018}, {10000, 0.0155}, {50000, 0.0123}};
        p.wholesale = tiers;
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
        QCOMPARE(found[0].wholesale, tiers);
        Product lala = found[0];
        lala.custom["Proveedor"] = "Lácteos SA";
        lala.soldByWeight = ByVolume;
        QVERIFY(ProductRepository::update(lala));
        QCOMPARE(ProductRepository::findById(p.id)->soldByWeight, ByVolume);
        QVERIFY(ProductRepository::removeCustomField("Marca")); // se va de todos; los demás campos se quedan
        QCOMPARE(ProductRepository::findById(p.id)->custom, QVariantMap({{"Proveedor", "Lácteos SA"}}));
        QVERIFY(ProductRepository::removeCustomField("No existe"));
        QCOMPARE(ProductRepository::findById(p.id)->wholesale, tiers); // editar lo demás no los toca
        lala = *ProductRepository::findById(p.id);
        lala.wholesale.clear();
        QVERIFY(ProductRepository::update(lala));
        QVERIFY(ProductRepository::findById(p.id)->wholesale.isEmpty());
        QCOMPARE(ProductRepository::categories(), QStringList({"lácteos", "Pan"}));
        QVERIFY(ProductRepository::renameCategory("Pan", "Panadería"));
        QCOMPARE(ProductRepository::findById(b.id)->category, QString("Panadería"));
        QVERIFY(!ProductRepository::create(b)); // código repetido
        QVERIFY(ProductRepository::setActive(b.id, false));
        QCOMPARE(ProductRepository::all(true).size(), 1);
        QCOMPARE(ProductRepository::all(true)[0].imageSize, 0); // sin foto
        lala.image = "foto"; // los listados solo dicen cuánto pesa
        QVERIFY(ProductRepository::update(lala));
        for (const Product &listed : {ProductRepository::all(true)[0], ProductRepository::search("leche")[0]}) {
            QCOMPARE(listed.imageSize, 4);
            QVERIFY(listed.image.isEmpty());
        }
        QCOMPARE(ProductRepository::image(p.id), QByteArray("foto"));
        lala.image.clear();
        QVERIFY(ProductRepository::update(lala));
    }

    void wholesalePrice() {
        SaleItem it;
        it.unitPrice = 10;
        QCOMPARE(it.priceFor(1000), 10.0); // sin mayoreo, el suyo
        it.listPrice = 10;
        it.wholesale = {{12, 9}, {50, 7.5}, {100, 11}};
        it.unitPrice = 7.5; // como queda en el ticket tras alcanzar un mayoreo
        QCOMPARE(it.priceFor(11), 10.0); // bajó la cantidad: vuelve al normal
        QCOMPARE(it.priceFor(12), 9.0);
        QCOMPARE(it.priceFor(50), 7.5);
        QCOMPARE(it.priceFor(100), 7.5); // llevar más nunca sale más caro
    }

    // Catálogo de la bienvenida: todo con foto, sin precio y sin poderse vender hasta ponérselo; repetirlo no duplica ni pisa.
    void preloadedCatalog() {
        QStringList files;
        for (const char *country : {"mx", "us", "fr", "cn"}) files << QString(OPENPOS_SOURCE_DIR "/resources/catalog/%1.json").arg(country);
        const int before = ProductRepository::all(false).size();
        QVERIFY(!ProductRepository::addCatalog({files[0], "no-existe.json"}));
        QCOMPARE(ProductRepository::all(false).size(), before); // todo o nada
        QVERIFY(ProductRepository::addCatalog(files));
        QVector<Product> added;
        for (const Product &p : ProductRepository::all(false))
            if (p.price == 0 && !p.active) added << p;
        QCOMPARE(ProductRepository::all(false).size(), before + added.size());
        QVERIFY(added.size() > 200);
        for (const Product &p : added) {
            QVERIFY2(!p.title.isEmpty() && !p.category.isEmpty() && (p.barcode.size() == 13 || p.barcode.size() == 12), qPrintable(p.barcode));
            QVERIFY2(!QImage::fromData(ProductRepository::image(p.id)).isNull(), qPrintable(p.barcode));
        }
        Product priced = *ProductRepository::findById(added[0].id), phone = added[1];
        priced.price = phone.price = 18;
        QVERIFY(ProductRepository::update(priced) && ProductRepository::updateBasics(phone));
        QVERIFY(ProductRepository::findById(priced.id)->active && ProductRepository::findById(phone.id)->active);
        QVERIFY(ProductRepository::setActive(priced.id, false));
        priced.active = false;
        QVERIFY(ProductRepository::update(priced)); // ya tenía precio: desactivado se queda
        QVERIFY(!ProductRepository::findById(priced.id)->active);
        QVERIFY(ProductRepository::addCatalog(files));
        QCOMPARE(ProductRepository::all(false).size(), before + added.size());
        QCOMPARE(ProductRepository::findById(priced.id)->price, 18.0);
        QSqlQuery clean(DatabaseManager::instance().db()); // lo demás de la prueba cuenta productos
        for (const Product &p : added) QVERIFY(clean.exec("DELETE FROM products WHERE id = " + QString::number(p.id)));
    }

    // Ventas de otro programa: ni existencias ni corte, y repetir el archivo no las duplica.
    void importedHistory() {
        Product p = product("SOFT-1", "Café");
        p.stock = 5;
        QVERIFY(ProductRepository::create(p));
        const double before = sold();
        const auto make = [&](const QString &uuid) {
            Sale s;
            s.uuid = uuid;
            s.timestamp = QDateTime::currentDateTime();
            s.userId = UserRepository::findByUsername("admin")->id;
            s.sellerName = "Soft Restaurant";
            SaleItem it;
            it.productId = p.id;
            it.title = p.title;
            it.quantity = 2;
            it.unitPrice = 30;
            s.items = {it};
            return s;
        };
        QVector<Sale> sales{make("softrestaurant-1"), make("softrestaurant-2")};
        QString error;
        QCOMPARE(SaleRepository::importHistory(sales, &error), 2);
        QCOMPARE(SaleRepository::findSale(sales[0].id)->total(), 60.0);
        QCOMPARE(ProductRepository::findById(p.id)->stock, 5.0);
        QCOMPARE(sold(), before);
        sales = {make("softrestaurant-2"), make("softrestaurant-3")};
        QCOMPARE(SaleRepository::importHistory(sales, &error), 1);
        // Una mala: no entra ninguna.
        sales = {make("softrestaurant-4"), make("softrestaurant-5")};
        sales[1].paymentMethod = "vales";
        QCOMPARE(SaleRepository::importHistory(sales, &error), -1);
        QVERIFY(!error.isEmpty());
        QVERIFY(!SaleRepository::exists("softrestaurant-4"));
        QSqlQuery q(DatabaseManager::instance().db()); // las demás pruebas cuentan las ventas de hoy
        QVERIFY(q.exec("DELETE FROM sale_items WHERE sale_id IN (SELECT id FROM sales WHERE uuid LIKE 'softrestaurant-%')"));
        QVERIFY(q.exec("DELETE FROM sales WHERE uuid LIKE 'softrestaurant-%'"));
        QVERIFY(q.exec("DELETE FROM products WHERE barcode = 'SOFT-1'"));
    }

    void stockSaleReturnCut() {
        SaleItem weighed; // por peso: a centavos, como sale en el ticket
        weighed.quantity = 0.347;
        weighed.unitPrice = 23.5;
        QCOMPARE(weighed.subtotal(), 8.15);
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
        QCOMPARE(sold(), 5.0);
        // Para reimprimir: por peso sale del producto, si no el ticket diría "250 x $0.02".
        QVERIFY(SaleRepository::findSale(s.id)->items[0].byWeight);
        QVERIFY(!s.pending && !SaleRepository::findSale(s.id)->pending);
        QVERIFY(SaleRepository::salesSince(QDate::currentDate().startOfDay()).first().items[0].byWeight);

        Sale card = s; // con tarjeta: no cuenta en el efectivo del corte; el cliente queda, el RFC no
        card.id = -1;
        card.uuid.clear();
        card.paymentMethod = "tarjeta";
        card.customerName = "Lucía";
        card.customerRfc = "HELL850312AB1";
        card.cardReference = "987654"; // cobrada en la terminal integrada
        QVERIFY(SaleRepository::create(card));
        QCOMPARE(SaleRepository::findSale(card.id)->cardReference, QString("987654"));
        QVERIFY(SaleRepository::findSale(s.id)->cardReference.isEmpty());
        QVERIFY(SaleRepository::exists(card.uuid) && !SaleRepository::exists("no-existe"));
        const QDateTime today(QDate::currentDate(), QTime(0, 0));
        QCOMPARE(sold(), 5.0);
        QCOMPARE(sold("tarjeta"), 5.0);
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
        QCOMPARE(sold(), 8.0);
        QCOMPARE(sold("tarjeta"), 7.0);
        QVERIFY(ProductRepository::adjustStock(p.id, 250));

        Sale transfer = card; // transferencia: no va a la caja ni a la tarjeta
        transfer.id = -1;
        transfer.uuid.clear();
        transfer.paymentMethod = "transferencia";
        transfer.cardAmount = 3; // se ignora
        QVERIFY(SaleRepository::create(transfer));
        QCOMPARE(sold(), 8.0);
        QCOMPARE(sold("tarjeta"), 7.0);
        QCOMPARE(sold("transferencia"), 5.0);
        QVERIFY(ProductRepository::adjustStock(p.id, 250));

        Sale vales = card; // vales externos: $3 en vales y $2 en efectivo
        vales.id = -1;
        vales.uuid.clear();
        vales.paymentMethod = "vales";
        vales.valeAmount = 6; // más que el total: se rechaza
        QVERIFY(!SaleRepository::create(vales));
        vales.valeAmount = 3;
        QVERIFY(SaleRepository::create(vales));
        QCOMPARE(sold(), 10.0);
        QCOMPARE(sold("vales"), 3.0);
        QCOMPARE(sold("tarjeta"), 7.0);
        QVERIFY(ProductRepository::adjustStock(p.id, 250));

        Sale multi = card; // mixto con varios medios: $1 tarjeta, $2 transferencia, $1 vales y $1 efectivo
        multi.id = -1;
        multi.uuid.clear();
        multi.paymentMethod = "mixto";
        multi.cardAmount = 1;
        multi.transferAmount = 2;
        multi.valeAmount = 3; // entre todos, más que el total: se rechaza
        QVERIFY(!SaleRepository::create(multi));
        multi.valeAmount = 1;
        QVERIFY(SaleRepository::create(multi));
        QCOMPARE(sold(), 11.0);
        QCOMPARE(sold("tarjeta"), 8.0);
        QCOMPARE(sold("transferencia"), 7.0);
        QCOMPARE(sold("vales"), 4.0);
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
        QCOMPARE(r.refund, 1.0); // 50 de 250 a $0.02
        // El reembolso en efectivo sale de la caja: el corte lo resta como salida.
        const auto cashOut = [&] {
            double out = 0;
            for (const CashMovement &m : SaleRepository::cashMovementsSince(today)) if (m.kind == "salida") out += m.amount;
            return out;
        };
        QCOMPARE(cashOut(), 1.0);
        ReturnRecord byCard = r; // con tarjeta: se reembolsa a la tarjeta, no de la caja
        byCard.saleId = card.id;
        QVERIFY(SaleRepository::createReturn(byCard));
        QCOMPARE(cashOut(), 1.0);
        ReturnRecord byMixed = r; // $2 tarjeta y $3 efectivo: de $1 reembolsado, $0.60 salen de la caja
        byMixed.saleId = mixed.id;
        QVERIFY(SaleRepository::createReturn(byMixed));
        QCOMPARE(cashOut(), 1.6);
        QString error;
        ReturnRecord tooMany = r;
        tooMany.quantity = 201; // quedan 200
        QVERIFY(!SaleRepository::createReturn(tooMany, &error));
        QVERIFY(error.contains("200"));
        tooMany.saleId = -1; // sin venta no hay devolución
        QVERIFY(!SaleRepository::createReturn(tooMany));
        QCOMPARE(SaleRepository::allReturns(true).size(), 3);
        for (const ReturnRecord &n : SaleRepository::allReturns(true)) QVERIFY(SaleRepository::markReturnNotified(n.id));
        QCOMPARE(SaleRepository::allReturns(true).size(), 0);

        CashCut c;
        c.userId = admin.id;
        c.sellerName = admin.fullName;
        c.timestamp = QDateTime::currentDateTime();
        c.systemTotal = 5;
        c.cardTotal = 5;
        c.transferTotal = 4;
        c.valeTotal = 2;
        QVERIFY(SaleRepository::createCashCut(c));
        QVERIFY(c.id > 0);
        QCOMPARE(SaleRepository::allCashCuts().at(0).cardTotal, 5.0);
        QCOMPARE(SaleRepository::allCashCuts().at(0).transferTotal, 4.0);
        QCOMPARE(SaleRepository::allCashCuts().at(0).total(), 16.0);

        // Por partes: ninguno repetido ni perdido, aunque tengan la misma hora.
        for (int i = 0; i < 4; ++i) QVERIFY(SaleRepository::createCashCut(c));
        QList<int> all, paged;
        for (const CashCut &x : SaleRepository::allCashCuts()) all << x.id;
        QCOMPARE(SaleRepository::cashCutCount(), int(all.size()));
        for (int from = 0; from < all.size(); from += 2) {
            const auto part = SaleRepository::allCashCuts(2, from);
            QVERIFY(part.size() <= 2);
            for (const CashCut &x : part) paged << x.id;
        }
        QCOMPARE(paged, all);
    }

    // El corte es de la caja (computadora): sigue abierta aunque cambie el usuario y junta lo de todos.
    void cashDrawerIsPerRegister() {
        const QString mine = DatabaseManager::registerId();
        QCOMPARE(DatabaseManager::registerId(), mine); // no cambia entre llamadas
        const auto useRegister = [](const QString &id) { QSettings().setValue("register/id", id); };
        useRegister("caja-a");
        User ana, beto;
        ana.username = "corte-ana";
        ana.fullName = "Ana Corte";
        beto.username = "corte-beto";
        beto.fullName = "Beto Corte";
        for (User *u : {&ana, &beto}) QVERIFY(UserRepository::create(*u, "1234"));
        QVERIFY(!SaleRepository::isDrawerOpen()); // nueva: hay que contar el fondo

        const QDateTime start = QDateTime::currentDateTime().addDays(-1); // abierta ayer: pasar la medianoche no la pone en 0
        const auto move = [](const User &u, const QDateTime &when, const QString &kind, double amount) {
            CashMovement m{-1, u.id, u.fullName, when, kind, amount, "prueba"};
            return SaleRepository::addCashMovement(m);
        };
        const auto sell = [](const User &u, const QDateTime &when, double amount, const QString &method = "efectivo") {
            Sale s;
            s.timestamp = when;
            s.userId = u.id;
            s.sellerName = u.fullName;
            s.paymentMethod = method;
            s.items << SaleItem{-1, "Algo", 1, amount};
            return SaleRepository::create(s);
        };
        QVERIFY(move(ana, start.addSecs(-5), "salida", 40)); // con la caja cerrada: ya va en el fondo que se cuenta
        QVERIFY(move(ana, start, "apertura", 500));
        QVERIFY(SaleRepository::isDrawerOpen());
        QCOMPARE(*SaleRepository::drawerOpenedAt(), QDateTime::fromString(start.toString(Qt::ISODate), Qt::ISODate));
        QVERIFY(sell(ana, start.addSecs(1), 100));
        QVERIFY(sell(beto, start.addSecs(2), 30)); // entra Beto: misma caja, sin volver a abrirla
        QVERIFY(sell(beto, start.addSecs(3), 70, "tarjeta"));
        QVERIFY(move(beto, start.addSecs(4), "entrada", 20));

        useRegister("caja-b"); // otra computadora: su propia caja
        QVERIFY(!SaleRepository::isDrawerOpen());
        QVERIFY(move(ana, start, "apertura", 200));
        QVERIFY(sell(ana, start.addSecs(1), 999));
        useRegister("caja-a");

        const QDateTime since = *SaleRepository::drawerOpenedAt();
        const auto totals = SaleRepository::salesBySeller(since);
        QCOMPARE(totals.size(), 2);
        QCOMPARE(totals[0].sellerName, ana.fullName);
        QCOMPARE(totals[0].cash, 100.0);
        QCOMPARE(totals[1].cash, 30.0);
        QCOMPARE(totals[1].card, 70.0);
        QCOMPARE(totals[1].total(), 100.0);
        double drawer = 0;
        for (const CashMovement &m : SaleRepository::cashMovementsSince(since)) drawer += m.kind == "salida" ? -m.amount : m.amount;
        QCOMPARE(drawer, 520.0); // fondo y entrada, sin la salida anterior a la apertura

        CashCut cut;
        cut.userId = beto.id;
        cut.sellerName = beto.fullName;
        cut.registerName = "Mostrador";
        cut.sellers = "Ana Corte: $100.00 · Beto Corte: $100.00";
        cut.timestamp = start.addSecs(10);
        cut.openingTotal = 500;
        cut.systemTotal = 130;
        cut.cashIn = 20;
        cut.countedTotal = 650;
        cut.difference = cut.countedTotal - cut.expectedCash();
        QCOMPARE(cut.difference, 0.0);
        QVERIFY(SaleRepository::createCashCut(cut));
        QVERIFY(!SaleRepository::isDrawerOpen()); // cerrada para todos
        useRegister("caja-b");
        QVERIFY(SaleRepository::isDrawerOpen()); // la otra sigue abierta
        useRegister("caja-a");
        bool found = false;
        for (const CashCut &c : SaleRepository::allCashCuts())
            if (c.id == cut.id) {
                found = true;
                QCOMPARE(c.openingTotal, 500.0);
                QCOMPARE(c.registerName, cut.registerName);
                QCOMPARE(c.sellers, cut.sellers);
                CashCut shift = c;
                SaleRepository::loadShift(shift);
                QCOMPARE(shift.openedAt, since);
                QCOMPARE(shift.salesCount, 3); // sin la de la otra caja
                QVERIFY(shift.firstSale > 0 && shift.firstSale < shift.lastSale);
            }
        QVERIFY(found);

        QVERIFY(move(ana, start.addSecs(11), "apertura", 150)); // turno nuevo: desde cero, solo con su fondo
        QVERIFY(SaleRepository::salesBySeller(*SaleRepository::drawerOpenedAt()).isEmpty());
        QCOMPARE(SaleRepository::cashMovementsSince(*SaleRepository::drawerOpenedAt()).size(), 1);
        useRegister(mine);
    }

    void minStockRoundTrip() {
        Product p;
        p.barcode = "min-stock";
        p.title = "Mínimo";
        p.trackStock = true;
        p.minStock = 5;
        QVERIFY(ProductRepository::create(p));
        QCOMPARE(ProductRepository::findById(p.id)->minStock, 5.0);
        p.minStock = 2.5;
        QVERIFY(ProductRepository::update(p));
        QCOMPARE(ProductRepository::findById(p.id)->minStock, 2.5);
    }

    void compositeProducts() {
        const User admin = *UserRepository::findByUsername("admin");
        auto make = [](const QString &bc, double price, bool byWeight, double stock) {
            Product p;
            p.barcode = bc;
            p.title = bc;
            p.price = price;
            p.soldByWeight = byWeight ? ByWeight : ByPiece;
            p.stock = stock;
            p.trackStock = true;
            p.active = true;
            [&] { QVERIFY(ProductRepository::create(p)); }();
            return p;
        };
        Product pan = make("comp-pan", 3, false, 10);
        Product jamon = make("comp-jamon", 0.2, true, 1000); // $200/kg
        Product torta = make("comp-torta", 1, false, 0);
        QString error;
        QVERIFY2(ProductRepository::setComposite(torta.id, {{pan.id, 2}, {jamon.id, 50}}, 5, &error), qPrintable(error));
        QCOMPARE(ProductRepository::findById(torta.id)->price, 2 * 3 + 50 * 0.2 + 5.0); // $21
        QCOMPARE(ProductRepository::components(torta.id).size(), 2);
        QVector<SaleItem> lines(3); // la última, "Varios": sin producto
        lines[0].productId = torta.id;
        lines[1].productId = pan.id;
        SaleRepository::loadComponents(lines);
        QCOMPARE(lines[0].components, QString("2 comp-pan, 0.050 kg comp-jamon"));
        QVERIFY(lines[1].components.isEmpty() && lines[2].components.isEmpty());

        pan.price = 4; // sube un componente: sube el compuesto
        QVERIFY(ProductRepository::update(pan, false)); // al importar: se recalcula una vez, al final
        QCOMPARE(ProductRepository::findById(torta.id)->price, 21.0);
        QVERIFY(ProductRepository::recalcCompositePrices(DatabaseManager::instance().db()));
        QCOMPARE(ProductRepository::findById(torta.id)->price, 23.0);
        QVERIFY(ProductRepository::update(pan));
        QCOMPARE(ProductRepository::findById(torta.id)->price, 23.0);

        // Sin anidar: ni un compuesto como componente, ni un componente convertido en compuesto, ni él mismo.
        QVERIFY(!ProductRepository::setComposite(pan.id, {{jamon.id, 1}}, 0, &error));
        Product otra = make("comp-otra", 1, false, 0);
        QVERIFY(!ProductRepository::setComposite(otra.id, {{torta.id, 1}}, 0, &error));
        QVERIFY(!ProductRepository::setComposite(otra.id, {{otra.id, 1}}, 0, &error));

        Sale s;
        s.timestamp = QDateTime::currentDateTime();
        s.userId = admin.id;
        s.sellerName = admin.fullName;
        SaleItem it;
        it.productId = torta.id;
        it.title = torta.title;
        it.quantity = 3;
        it.unitPrice = 23;
        s.items << it;
        QVERIFY(SaleRepository::create(s));
        QCOMPARE(ProductRepository::findById(pan.id)->stock, 4.0);      // 10 - 3×2
        QCOMPARE(ProductRepository::findById(jamon.id)->stock, 850.0);  // 1000 - 3×50 g

        ReturnRecord r;
        r.saleId = s.id;
        r.productId = torta.id;
        r.productTitle = torta.title;
        r.quantity = 1;
        r.userId = admin.id;
        r.sellerName = admin.fullName;
        r.timestamp = QDateTime::currentDateTime();
        QVERIFY2(SaleRepository::createReturn(r, &error), qPrintable(error));
        QCOMPARE(ProductRepository::findById(pan.id)->stock, 6.0);
        QCOMPARE(ProductRepository::findById(jamon.id)->stock, 900.0);

        QVERIFY(ProductRepository::setComposite(torta.id, {}, 0, &error)); // deja de ser compuesto
        QVERIFY(!ProductRepository::compositeIds().contains(torta.id));
        for (const Product &p : {pan, jamon, torta, otra}) QVERIFY(ProductRepository::setActive(p.id, false));
    }

    void costAndProfit() {
        const User admin = *UserRepository::findByUsername("admin");
        const QDate day(2020, 5, 10); // sin ventas de otras pruebas
        const auto make = [](const QString &code, double price, double cost) {
            Product p = product(code, code);
            p.price = price;
            p.cost = cost;
            [&] { QVERIFY(ProductRepository::create(p)); }();
            return p;
        };
        const auto sell = [&](const QDate &when, const QVector<SaleItem> &items) {
            Sale s;
            s.timestamp = QDateTime(when, QTime(23, 59, 59));
            s.userId = admin.id;
            s.sellerName = admin.fullName;
            s.items = items;
            [&] { QVERIFY(SaleRepository::create(s)); }();
            return s.id;
        };
        const auto of = [](const QVector<ProductProfit> &all, int id) {
            for (const ProductProfit &p : all) if (p.productId == id) return p;
            return ProductProfit();
        };
        Product pan = make("costo-pan", 10, 6), jam = make("costo-jamon", 0.2, 0.12), sin = make("costo-sin", 5, 0);
        Product torta = make("costo-torta", 1, 0);
        QString error;
        QVERIFY2(ProductRepository::setComposite(torta.id, {{pan.id, 1}, {jam.id, 50}}, 5, &error), qPrintable(error));
        QCOMPARE(ProductRepository::findById(torta.id)->cost, 12.0); // 6 + 50 × 0.12
        QVERIFY(ProductRepository::setComposite(torta.id, {{pan.id, 1}, {sin.id, 1}}, 5, &error));
        QCOMPARE(ProductRepository::findById(torta.id)->cost, 0.0); // falta el de uno: no se sabe

        const int first = sell(day, {{pan.id, "Pan", 4, 10, 2}, {jam.id, "Jamón", 250, 0.2}, {sin.id, "Sin", 2, 5}, {-1, "Varios", 1, 3}});
        sell(day.addDays(1), {{pan.id, "Pan", 1, 10}}); // fuera del periodo
        pan.cost = 9; // subió después: lo ya vendido no cambia
        QVERIFY(ProductRepository::update(pan));
        auto all = SaleRepository::profits(day, day);
        QCOMPARE(all.size(), 4);
        QCOMPARE(all.first().productId, jam.id); // 50 - 30 = 20: el que más dejó
        QCOMPARE(all.first().profit(), 20.0);
        QCOMPARE(of(all, pan.id).profit(), 14.0); // 38 - 24
        QCOMPARE(of(all, sin.id).uncosted, 10.0);
        QCOMPARE(of(all, sin.id).profit(), 0.0);
        QCOMPARE(of(all, -1).uncosted, 3.0);
        sin.cost = 4; // capturado tarde: se usa el actual
        QVERIFY(ProductRepository::update(sin));
        QCOMPARE(of(SaleRepository::profits(day, day), sin.id).profit(), 2.0);

        ReturnRecord r;
        r.saleId = first;
        r.productId = pan.id;
        r.quantity = 1;
        r.userId = admin.id;
        r.sellerName = admin.fullName;
        r.timestamp = QDateTime(day.addDays(2), QTime(12, 0));
        QVERIFY2(SaleRepository::createReturn(r, &error), qPrintable(error)); // vuelve al inventario, con el costo de su venta
        QCOMPARE(of(SaleRepository::profits(day.addDays(2), day.addDays(2)), pan.id).profit(), -3.5); // -9.50 + 6
        r.restock = false; // merma: el costo no se recupera
        r.quantity = 1;
        QVERIFY2(SaleRepository::createReturn(r, &error), qPrintable(error));
        QCOMPARE(of(SaleRepository::profits(day.addDays(2), day.addDays(2)), pan.id).profit(), -13.0);
        QCOMPARE(of(SaleRepository::profits(day, day.addDays(2)), pan.id).profit(), 5.0); // 14 + 4 - 13

        // Los reportes para el dueño, con esas mismas ventas.
        const auto report = [&](ReportRepository::Report kind, const QDate &from, const QDate &to) {
            QString failed;
            const QVector<QStringList> rows = ReportRepository::rows(kind, from, to, &failed);
            [&] {
                QVERIFY2(!rows.isEmpty(), qPrintable(failed));
                for (const QStringList &row : rows) QCOMPARE(row.size(), rows.first().size()); // cada dato bajo su título
            }();
            return rows;
        };
        const auto daily = report(ReportRepository::Daily, day, day.addDays(2));
        QCOMPARE(daily.size(), 4); // títulos y tres días: el último solo tuvo devoluciones
        QCOMPARE(daily[1].mid(0, 4), QStringList({"2020-05-10", "1", "101.00", "101.00"})); // 38 + 50 + 10 + 3
        QCOMPARE(daily[3].mid(8), QStringList({"19.00", "-19.00"}));
        const auto products = report(ReportRepository::Products, day, day.addDays(2));
        QCOMPARE(products.size(), 5);
        const auto row = std::find_if(products.cbegin(), products.cend(), [](const QStringList &r) { return r[0] == "costo-pan"; });
        QVERIFY(row != products.cend());
        QCOMPARE(row->at(3), QString("3")); // 4 + 1 - 2 devueltos
        QCOMPARE(row->at(7), QString("5.00"));
        QCOMPARE(report(ReportRepository::Sales, day, day).size(), 2);
        QCOMPARE(report(ReportRepository::Returns, day, day.addDays(2)).size(), 3);
        QCOMPARE(report(ReportRepository::Customers, day, day.addDays(2)).size(), 1); // ventas sin cliente
        report(ReportRepository::Cuts, day, QDate::currentDate());
        const auto inventory = report(ReportRepository::Inventory, day, day);
        const auto listed = [&](const QString &code) { return std::any_of(inventory.cbegin(), inventory.cend(), [&](const QStringList &r) { return r[0] == code; }); };
        QVERIFY(listed("costo-pan") && !listed("costo-torta")); // un compuesto no tiene existencias propias

        // Fuera de las listas que revisan las demás pruebas.
        for (const char *sql : {"DELETE FROM returns WHERE timestamp < '2021'", "DELETE FROM cash_movements WHERE timestamp < '2021'",
                                "DELETE FROM sale_items WHERE sale_id IN (SELECT id FROM sales WHERE timestamp < '2021')",
                                "DELETE FROM sales WHERE timestamp < '2021'"})
            QVERIFY(QSqlQuery(DatabaseManager::instance().db()).exec(sql));
        for (const Product &p : {pan, jam, sin, torta}) QVERIFY(ProductRepository::setActive(p.id, false));
    }

    void ticketAgainstReturns() {
        const auto item = [](int id, const QString &title, double quantity, double price) {
            SaleItem it;
            it.productId = id;
            it.title = title;
            it.quantity = quantity;
            it.unitPrice = price;
            return it;
        };
        const auto returned = [](int id, double quantity, double refund) {
            ReturnRecord r;
            r.productId = id;
            r.quantity = quantity;
            r.refund = refund;
            return r;
        };
        Sale s;
        s.items = {item(1, "Pan", 2, 5), item(-1, "Varios", 1, 3), item(1, "Pan", 1, 5), item(-1, "Copias", 1, 4), item(2, "Leche", 1, 20)};
        const auto lines = SaleRepository::compareWithReturns(s, {returned(1, 1, 5), returned(1, 1, 5), returned(9, 1, 7)});
        QCOMPARE(lines.size(), 5); // los dos renglones de Pan juntos; lo que no se vendió, al final
        QCOMPARE(lines[0].sold, 3.0);
        QCOMPARE(lines[0].paid, 15.0);
        QCOMPARE(lines[0].returned, 2.0);
        QCOMPARE(lines[0].refunded, 10.0);
        QCOMPARE(lines[2].title, QString("Copias"));
        QCOMPARE(lines[3].returned, 0.0);
        QCOMPARE(lines[4].productId, 9);
        QCOMPARE(lines[4].sold, 0.0);
    }

    void cancelWholeSale() {
        const User admin = *UserRepository::findByUsername("admin");
        Product a = product("can-a", "Taza"), b = product("can-b", "Azúcar can");
        a.stock = 10;
        b.stock = 1000;
        b.soldByWeight = ByWeight;
        QVERIFY(ProductRepository::create(a) && ProductRepository::create(b));
        const auto item = [](int id, const QString &title, double quantity, double price, double discount = 0) {
            SaleItem it;
            it.productId = id;
            it.title = title;
            it.quantity = quantity;
            it.unitPrice = price;
            it.discount = discount;
            return it;
        };
        Sale s;
        s.timestamp = QDateTime::currentDateTime();
        s.userId = admin.id;
        s.sellerName = admin.fullName;
        s.items = {item(a.id, a.title, 3, 10, 0.01), item(-1, "Varios", 1, 5.5), item(b.id, b.title, 333, 0.0235)};
        QVERIFY(SaleRepository::create(s));
        ReturnRecord r;
        r.saleId = s.id;
        r.productId = a.id;
        r.quantity = 1;
        r.userId = admin.id;
        r.sellerName = admin.fullName;
        r.timestamp = QDateTime::currentDateTime();
        r.refundMethod = "efectivo";
        QVERIFY(SaleRepository::createReturn(r)); // ya se había devuelto una taza
        const double before = r.refund;

        ReturnRecord whole;
        whole.saleId = s.id;
        whole.userId = admin.id;
        whole.sellerName = admin.fullName;
        whole.timestamp = r.timestamp;
        whole.refundMethod = "efectivo";
        QVector<ReturnRecord> rows;
        QString error;
        ReturnRecord late = whole; // fuera de plazo: nada
        late.timestamp = s.timestamp.addYears(1);
        QVERIFY(!SaleRepository::cancelSale(late, &rows, &error));
        QCOMPARE(ProductRepository::findById(a.id)->stock, 8.0);

        Sale ticket = *SaleRepository::findSale(s.id);
        SaleRepository::loadCancellation(ticket);
        QVERIFY(!ticket.cancelledAt.isValid()); // devuelto en parte no es cancelado

        QVERIFY2(SaleRepository::cancelSale(whole, &rows, &error), qPrintable(error));
        SaleRepository::loadCancellation(ticket);
        QVERIFY(ticket.cancelledAt.isValid());
        QCOMPARE(ticket.cancelledBy, admin.fullName);
        QCOMPARE(qRound(ticket.refunded * 100), qRound(s.total() * 100));
        QCOMPARE(rows.size(), 3);
        QCOMPARE(rows[0].quantity, 2.0); // solo lo que quedaba
        double refund = before;
        for (const ReturnRecord &x : rows) refund += x.refund;
        QCOMPARE(qRound(refund * 100), qRound(s.total() * 100)); // justo lo pagado, sin centavos de más ni de menos
        QCOMPARE(ProductRepository::findById(a.id)->stock, 10.0);
        QCOMPARE(ProductRepository::findById(b.id)->stock, 1000.0);
        QVector<ReturnRecord> saved = SaleRepository::allReturns();
        saved.removeIf([&](const ReturnRecord &x) { return x.saleId != s.id; });
        for (const TicketLine &l : SaleRepository::compareWithReturns(*SaleRepository::findSale(s.id), saved)) QCOMPARE(l.returned, l.sold);
        QVERIFY(!SaleRepository::cancelSale(whole, &rows, &error)); // ya no queda nada
        QVERIFY(error.contains("todo"));
        for (const ReturnRecord &x : saved) QVERIFY(SaleRepository::markReturnNotified(x.id));
        for (const Product &p : {a, b}) QVERIFY(ProductRepository::setActive(p.id, false));
    }

    // Sin "Controlar inventario" (un servicio) nada mueve sus existencias; dentro de un compuesto, solo cuentan los demás.
    void untrackedStockNeverMoves() {
        const User admin = UserRepository::all().first();
        Product cut = product("serv-corte", "Corte"), gel = product("serv-gel", "Gel"), kit = product("serv-kit", "Corte con gel");
        cut.trackStock = kit.trackStock = false;
        gel.stock = 10;
        QVERIFY(ProductRepository::create(cut) && ProductRepository::create(gel) && ProductRepository::create(kit));
        QString error;
        QVERIFY(ProductRepository::setComposite(kit.id, {{cut.id, 1}, {gel.id, 2}}, 0, &error));
        const auto stock = [](const Product &p) { return ProductRepository::findById(p.id)->stock; };

        Sale s;
        s.timestamp = QDateTime::currentDateTime();
        s.userId = admin.id;
        s.sellerName = admin.fullName;
        s.items = {SaleItem{cut.id, cut.title, 3, 10.5}, SaleItem{kit.id, kit.title, 1, 31.5}};
        QVERIFY(SaleRepository::create(s));
        QCOMPARE(stock(cut), 0.0);
        QCOMPARE(stock(kit), 0.0);
        QCOMPARE(stock(gel), 8.0);
        ReturnRecord r;
        r.saleId = s.id;
        r.productId = cut.id;
        r.productTitle = cut.title;
        r.quantity = 1;
        r.userId = admin.id;
        r.sellerName = admin.fullName;
        r.timestamp = QDateTime::currentDateTime();
        r.refundMethod = "efectivo";
        QVERIFY2(SaleRepository::createReturn(r, &error), qPrintable(error));
        QCOMPARE(stock(cut), 0.0);
        const auto before = ProductRepository::stockEntries().size();
        StockEntry e;
        e.productId = kit.id;
        e.productTitle = kit.title;
        e.quantity = -1;
        QVERIFY(ProductRepository::moveStock({e}, "Merma", admin) > 0);
        QCOMPARE(stock(gel), 6.0);
        QCOMPARE(ProductRepository::stockEntries().size(), before + 2); // el compuesto y el gel; el corte no
        QVERIFY(SaleRepository::markReturnNotified(r.id));
        for (const Product &p : {kit, cut, gel}) QVERIFY(ProductRepository::setActive(p.id, false));
    }

    void stockMovements() {
        const User admin = *UserRepository::findByUsername("admin");
        Product a = product("inv-a", "Clavos"), b = product("inv-b", "Queso inv");
        a.stock = 10;
        b.stock = 5000;
        b.soldByWeight = ByWeight;
        QVERIFY(ProductRepository::create(a) && ProductRepository::create(b));
        const auto before = ProductRepository::stockEntries().size();
        const auto entry = [](const Product &p, double quantity) {
            StockEntry e;
            e.productId = p.id;
            e.productTitle = p.title;
            e.quantity = quantity;
            return e;
        };
        const int folio = ProductRepository::moveStock({entry(a, -3), entry(b, -1250)}, "Merma", admin);
        QVERIFY(folio > 0);
        QCOMPARE(ProductRepository::findById(a.id)->stock, 7.0);
        QCOMPARE(ProductRepository::findById(b.id)->stock, 3750.0);
        auto log = ProductRepository::stockEntries();
        QCOMPARE(log.size(), before + 2);
        QCOMPARE(log[0].folio, folio); // los dos con el mismo folio; el último primero
        QCOMPARE(log[1].folio, folio);
        QCOMPARE(log[0].reason, QString("Merma"));
        QVERIFY(log[0].byWeight && !log[1].byWeight);
        QCOMPARE(Product::quantityText(log[0].quantity, ByWeight), QString("-1.250 kg"));
        QCOMPARE(Product::quantityText(log[1].quantity, ByPiece), QString("-3"));

        // Todo o nada: si un producto no existe, el otro no cambia ni queda anotado.
        StockEntry missing = entry(a, 1);
        missing.productId = 999999;
        QCOMPARE(ProductRepository::moveStock({entry(a, 5), missing}, "", admin), -1);
        QCOMPARE(ProductRepository::findById(a.id)->stock, 7.0);
        QCOMPARE(ProductRepository::moveStock({}, "", admin), -1);

        // Un compuesto mueve también sus componentes, con el mismo folio, al salir y al entrar.
        Product kit = product("inv-kit", "Kit");
        QVERIFY(ProductRepository::create(kit));
        QString error;
        QVERIFY2(ProductRepository::setComposite(kit.id, {{a.id, 2}, {b.id, 50}}, 0, &error), qPrintable(error));
        const int kitFolio = ProductRepository::moveStock({entry(kit, -2)}, "Merma", admin);
        QVERIFY(kitFolio > 0);
        QCOMPARE(ProductRepository::findById(a.id)->stock, 3.0);    // 7 - 2×2
        QCOMPARE(ProductRepository::findById(b.id)->stock, 3650.0); // 3750 - 2×50 g
        QCOMPARE(ProductRepository::findById(kit.id)->stock, -2.0); // como en una venta
        log = ProductRepository::stockEntries();
        QCOMPARE(log.size(), before + 5);
        for (int i = 0; i < 3; ++i) QCOMPARE(log[i].folio, kitFolio);
        QCOMPARE(log[2].reason, QString("Merma")); // el compuesto va primero en su folio
        QVERIFY(log[0].reason.startsWith("Merma") && log[0].reason.endsWith("Kit"));
        QVERIFY(ProductRepository::moveStock({entry(kit, 2)}, "", admin) > 0);
        QCOMPARE(ProductRepository::findById(a.id)->stock, 7.0);
        QCOMPARE(ProductRepository::findById(kit.id)->stock, 0.0);
        QVERIFY(ProductRepository::setComposite(kit.id, {}, 0, &error));
        QVERIFY(ProductRepository::setActive(kit.id, false));

        // Editar el producto anota la diferencia, sin moverla otra vez; sin cambio, nada.
        a.stock = 9;
        QVERIFY(ProductRepository::update(a) && ProductRepository::logStockEdit(a, 7, "Ajuste", admin));
        QVERIFY(ProductRepository::logStockEdit(a, 9, "Ajuste", admin));
        log = ProductRepository::stockEntries();
        QCOMPARE(log.size(), before + 9); // 2 + 3 + 3 + 1
        QCOMPARE(log[0].quantity, 2.0);
        QVERIFY(log[0].folio > folio);
        QCOMPARE(ProductRepository::findById(a.id)->stock, 9.0);
        for (const Product &p : {a, b}) QVERIFY(ProductRepository::setActive(p.id, false));
    }

    void users() {
        { // PBKDF2; el SHA-256 de antes se acepta y se cambia al entrar
            QVERIFY(PasswordUtil::hashPassword("1234", "sal").startsWith("pbkdf2$"));
            QVERIFY(PasswordUtil::verifyPassword("1234", "sal", PasswordUtil::hashPassword("1234", "sal")));
            QVERIFY(!PasswordUtil::verifyPassword("1235", "sal", PasswordUtil::hashPassword("1234", "sal")));
            User legacy;
            legacy.username = "legado";
            legacy.fullName = "Legado";
            legacy.role = Role::Vendedor;
            QVERIFY(UserRepository::create(legacy, "x"));
            QSqlQuery old(DatabaseManager::instance().db());
            old.prepare("UPDATE users SET password_hash = ?, salt = 's' WHERE username = 'legado'");
            old.addBindValue(QString(QCryptographicHash::hash("viejas", QCryptographicHash::Sha256).toHex())); // "vieja" + "s"
            QVERIFY(old.exec());
            QVERIFY(UserRepository::authenticate("legado", "vieja"));
            QVERIFY(!PasswordUtil::isLegacy(UserRepository::findByUsername("legado")->passwordHash));
            QVERIFY(UserRepository::authenticate("legado", "vieja"));
            QVERIFY(old.exec("DELETE FROM users WHERE username = 'legado'")); // sin dejar rastro en la bitácora de borrados
        }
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

    void attemptsAtRegisterAndRevokedSession() {
        User u;
        u.username = "bloqueo";
        u.fullName = "Bloqueo";
        u.active = true;
        QVERIFY(UserRepository::create(u, "secreta1"));
        QString error;
        QVERIFY(UserRepository::authenticateHere("bloqueo", "secreta1", &error));
        for (int i = 0; i < 5; ++i) {
            QVERIFY(!UserRepository::authenticateHere("bloqueo", "mala", &error));
            QCOMPARE(error, QObject::tr("common_wrong_user_password_user_disabled"));
        }
        QVERIFY(!UserRepository::authenticateHere("bloqueo", "secreta1", &error)); // ni con la buena, hasta que pase el tiempo
        QCOMPARE(error, QObject::tr("common_too_many_attempts"));

        QVERIFY(!UserRepository::revoked(u.id));
        QVERIFY(UserRepository::setActive(u.id, false));
        QVERIFY(UserRepository::revoked(u.id));
        QVERIFY(QSqlQuery(DatabaseManager::instance().db()).exec("DELETE FROM users WHERE username = 'bloqueo'"));
        QVERIFY(UserRepository::revoked(u.id));
    }

    void customRoles() {
        // Usuario de antes (sin rol asignado): al abrir la base recibe el rol inicial equivalente.
        QSqlQuery old(DatabaseManager::instance().db());
        QVERIFY(old.exec("INSERT INTO users (username, password_hash, salt, full_name, role, active, created_at) "
                         "VALUES ('viejo', 'x', 'y', 'Mesero viejo', 'mesero', TRUE, 'hoy')"));
        RoleRepository::seedDefaults(DatabaseManager::instance().db());
        auto viejo = UserRepository::findByUsername("viejo");
        QVERIFY(viejo && viejo->roleId > 0);
        QCOMPARE(viejo->roleName, QString("Mesero"));
        QCOMPARE(viejo->perms, int(Perm::Mesas));
        QCOMPARE(RoleRepository::all().size(), 5); // no se duplican al volver a abrir
        RoleRepository::seedDefaults(DatabaseManager::instance().db());
        QCOMPARE(RoleRepository::all().size(), 5);
        QStringList tienda; // fuera de restaurante no salen Mesero, Cocinero ni Recepcionista
        for (const UserRole &r : RoleRepository::forStore(false)) tienda << r.name;
        QCOMPARE(tienda, QStringList({"Gerente", "Vendedor"}));
        QCOMPARE(RoleRepository::forStore(true).size(), 5);

        UserRole barra{-1, "Barra", Perm::Ventas | Perm::Cocina};
        QCOMPARE(RoleRepository::save(barra), QString());
        UserRole otra{-1, " barra ", Perm::Ventas};
        QVERIFY(!RoleRepository::save(otra).isEmpty()); // nombre repetido
        UserRole admin{-1, "Administrador", Perm::Ventas};
        QVERIFY(!RoleRepository::save(admin).isEmpty());

        viejo->roleId = barra.id;
        viejo->perms = barra.perms;
        QVERIFY(UserRepository::update(*viejo));
        viejo = UserRepository::findByUsername("viejo");
        QCOMPARE(viejo->roleName, QString("Barra"));
        QVERIFY(viejo->isCocinero() && viejo->canSell()); // en el teléfono: cocina; en el POS: vende
        QCOMPARE(viejo->role, Role::Vendedor); // lo que ve una caja con versión anterior
        QCOMPARE(viejo->locked, qint64(0)); // sin candados: vende sin pedir autorización

        barra.locked = Perm::Ventas; // el candado se guarda en el rol y llega a sus usuarios
        QCOMPARE(RoleRepository::save(barra), QString());
        QVERIFY(UserRepository::findByUsername("viejo")->needsAuthorization(Perm::Ventas));
        barra.locked = 0;

        barra.perms = Perm::Mesas | Perm::Usuarios; // cambiar el rol cambia a todos los que lo tienen
        QCOMPARE(RoleRepository::save(barra), QString());
        viejo = UserRepository::findByUsername("viejo");
        QVERIFY(viejo->servesTables() && !viejo->canSell());
        QCOMPARE(viejo->role, Role::Gerente);

        const User admin0 = *UserRepository::findByUsername("admin");
        QVERIFY(admin0.isAdmin() && admin0.has(Perm::All) && admin0.roleId == -1);
        QVERIFY(!RoleRepository::remove(barra.id, admin0)); // alguien lo tiene
        QVERIFY(UserRepository::remove(viejo->id, admin0));
        QVERIFY(RoleRepository::remove(barra.id, admin0));
    }

    void authorizationLog() {
        User cajero; cajero.id = 41; cajero.fullName = "Ana Cajera";
        User jefe; jefe.id = 42; jefe.fullName = "Beto Supervisor";
        QVERIFY(DatabaseManager::logAuthorization("Hacer devoluciones", cajero, jefe));
        const auto log = DatabaseManager::authorizations();
        QVERIFY(!log.isEmpty());
        QCOMPARE(log.first().action, QString("Hacer devoluciones"));
        QCOMPARE(log.first().userName, QString("Ana Cajera"));
        QCOMPARE(log.first().authorizerName, QString("Beto Supervisor"));
        QVERIFY(log.first().timestamp.isValid());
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

    // Fiado: no es efectivo del corte, sube el saldo; abonos y devoluciones lo bajan.
    void customerCredit() {
        const User admin = *UserRepository::findByUsername("admin");
        Product item = product("fiado", "Fiado");
        QVERIFY(ProductRepository::create(item));
        QVERIFY(ProductRepository::adjustStock(item.id, 100));
        Customer c;
        c.name = "Fía Do";
        c.phone = "5550001111";
        QVERIFY(CustomerRepository::save(c));
        const auto balance = [&] { return CustomerRepository::find(c.id)->balance; };
        const auto credit = [] {
            double sum = 0;
            for (const SellerTotals &t : SaleRepository::salesBySeller(QDateTime(QDate::currentDate(), QTime(0, 0)))) sum += t.credit;
            return sum;
        };
        const double cashBefore = sold(), creditBefore = credit();
        const QDateTime start = QDateTime::currentDateTime().addSecs(-1);

        Sale s;
        s.timestamp = QDateTime::currentDateTime();
        s.userId = admin.id;
        s.sellerName = admin.fullName;
        s.paymentMethod = "fiado";
        s.items << SaleItem{item.id, item.title, 10, 10};
        s.creditAmount = 70;
        QVERIFY(!SaleRepository::create(s)); // sin cliente no hay a quién cobrarle
        s.customerId = c.id;
        s.creditAmount = 101;
        QVERIFY(!SaleRepository::create(s)); // más que el total
        QCOMPARE(balance(), 0.0);
        s.creditAmount = 70; // $30 de anticipo en efectivo
        QVERIFY(SaleRepository::create(s));
        QVERIFY(SaleRepository::create(s)); // la misma otra vez: no se carga doble
        QCOMPARE(balance(), 70.0);
        QCOMPARE(sold() - cashBefore, 30.0);
        QCOMPARE(credit() - creditBefore, 70.0);
        QCOMPARE(SaleRepository::findSale(s.id)->creditAmount, 70.0);
        c.discount = 5;
        QVERIFY(CustomerRepository::save(c)); // editar sus datos no toca el saldo
        QCOMPARE(balance(), 70.0);
        QVERIFY(!CustomerRepository::remove(c.id, admin)); // debe

        CashMovement cash;
        QVERIFY(!CustomerRepository::pay(c.id, 70.01, "efectivo", admin, &cash)); // más de lo que debe
        QVERIFY(CustomerRepository::pay(c.id, 20, "efectivo", admin, &cash));
        QCOMPARE(cash.kind, QString("entrada"));
        QVERIFY(cash.id > 0);
        const int movements = SaleRepository::cashMovementsSince(start).size();
        QVERIFY(CustomerRepository::pay(c.id, 15, "tarjeta", admin, &cash));
        QVERIFY(CustomerRepository::pay(c.id, 5, "transferencia", admin, &cash));
        QCOMPARE(SaleRepository::cashMovementsSince(start).size(), movements); // solo el efectivo entra a la caja
        QCOMPARE(balance(), 30.0);
        const auto [card, transfer] = CustomerRepository::nonCashPayments(DatabaseManager::registerId(), start.toString(Qt::ISODate),
                                                                          QDateTime::currentDateTime().addSecs(1).toString(Qt::ISODate));
        QCOMPARE(card, 15.0);
        QCOMPARE(transfer, 5.0);

        // Devuelve 8 de 10: $80; $70 eran fiados y bajan de su saldo, y solo $10 salen de la caja.
        const auto cashOut = [&] {
            double sum = 0;
            for (const CashMovement &m : SaleRepository::cashMovementsSince(start)) if (m.kind == "salida") sum += m.amount;
            return sum;
        };
        const double outBefore = cashOut();
        ReturnRecord r;
        r.saleId = s.id;
        r.productId = item.id;
        r.productTitle = item.title;
        r.quantity = 5;
        r.reason = "prueba";
        r.refundMethod = "efectivo";
        r.userId = admin.id;
        r.sellerName = admin.fullName;
        r.timestamp = QDateTime::currentDateTime();
        QString error;
        QVERIFY2(SaleRepository::createReturn(r, &error), qPrintable(error));
        QCOMPARE(r.credited, 50.0);
        QCOMPARE(balance(), -20.0); // ya había abonado: le queda a favor
        QCOMPARE(cashOut(), outBefore);
        r.quantity = 3;
        QVERIFY2(SaleRepository::createReturn(r, &error), qPrintable(error));
        QCOMPARE(r.credited, 20.0);
        QCOMPARE(balance(), -40.0);
        QCOMPARE(cashOut() - outBefore, 10.0);
        r.quantity = 2;
        r.refundMethod.clear(); // el teléfono: la proporción pagada en efectivo de lo que no fue fiado, que es todo
        QVERIFY2(SaleRepository::createReturn(r, &error), qPrintable(error));
        QCOMPARE(r.credited, 0.0);
        QCOMPARE(cashOut() - outBefore, 30.0);

        QVERIFY(!CustomerRepository::adjust(c.id, 0, 25, "libreta", admin)); // el saldo que vio ya no es ese
        QVERIFY(CustomerRepository::adjust(c.id, -40, 0, "libreta", admin));
        double sum = 0;
        const auto account = CustomerRepository::account(c.id);
        for (const AccountEntry &e : account) sum += e.amount;
        QCOMPARE(account.size(), 7); // venta, tres abonos, dos devoluciones y el ajuste
        QVERIFY(qAbs(sum - balance()) < 0.005); // el estado de cuenta suma el saldo
        QVERIFY(CustomerRepository::remove(c.id, admin));
        QVERIFY(ProductRepository::setActive(item.id, false));
    }

    // Lotes: lo que queda de cada uno sale de las existencias, primero lo que vence antes.
    void expiringLots() {
        const User admin = *UserRepository::findByUsername("admin");
        const QDate today = QDate::currentDate();
        Product p = product("lotes", "Leche");
        p.expiryDays = 7;
        QVERIFY(ProductRepository::create(p));
        QCOMPARE(ProductRepository::findById(p.id)->expiryDays, 7);
        const auto receive = [&](double quantity, const QDate &expires, const QString &code) {
            StockEntry e;
            e.productId = p.id;
            e.productTitle = p.title;
            e.quantity = quantity;
            e.expires = expires;
            e.lot = code;
            return ProductRepository::moveStock({e}, "", admin) > 0;
        };
        // "A:3 B:10 -:2": lo que queda de cada lote; "-" es lo que no tiene fecha.
        const auto left = [&](const QVector<ProductLot> &lots) {
            QStringList out;
            for (const ProductLot &l : lots) if (l.productId == p.id) out << QString("%1:%2").arg(l.id < 0 ? "-" : l.code).arg(l.quantity);
            return out.join(' ');
        };
        const auto lotId = [&](const QString &code) {
            for (const ProductLot &l : LotRepository::all()) if (l.productId == p.id && l.code == code) return l.id;
            return -1;
        };
        QVERIFY(receive(10, today.addDays(30), "B")); // el que llega primero vence después
        QVERIFY(receive(5, today.addDays(3), "A"));
        QCOMPARE(left(LotRepository::all()), QString("A:5 B:10"));
        QCOMPARE(left(LotRepository::expiring(today)), QString("A:5"));
        QVERIFY(LotRepository::expiring(today.addDays(-10)).isEmpty() && left(LotRepository::expiring(today.addDays(40))) == "A:5 B:10");

        Sale s;
        s.timestamp = QDateTime::currentDateTime();
        s.userId = admin.id;
        s.sellerName = admin.fullName;
        s.items << SaleItem{p.id, p.title, 3, 10};
        QVERIFY(SaleRepository::create(s));
        QCOMPARE(left(LotRepository::all()), QString("A:2 B:10"));
        QVERIFY(ProductRepository::adjustStock(p.id, -4));
        QCOMPARE(left(LotRepository::all()), QString("B:8"));
        QVERIFY(ProductRepository::addStock(p, 6, admin)); // sin fecha (el teléfono): no revive al lote A, ya vendido
        QCOMPARE(left(LotRepository::all()), QString("B:8 -:6"));
        QVERIFY(LotRepository::expiring(today).isEmpty());

        Product edited = *ProductRepository::findById(p.id); // editar las existencias, igual
        edited.stock = 7; // se vendió lo que no tenía fecha y uno de B
        QVERIFY(ProductRepository::update(edited) && ProductRepository::logStockEdit(edited, 14, "Ajuste", admin));
        edited.stock = 9;
        QVERIFY(ProductRepository::update(edited) && ProductRepository::logStockEdit(edited, 7, "Ajuste", admin));
        QCOMPARE(left(LotRepository::all()), QString("B:7 -:2"));

        ProductLot c;
        c.productId = p.id;
        c.code = "C";
        c.quantity = 2;
        QVERIFY(!LotRepository::save(c)); // sin fecha
        c.expires = today.addDays(-1);
        QVERIFY(LotRepository::save(c));
        QCOMPARE(left(LotRepository::expiring(today)), QString("C:2")); // ya venció
        StockEntry waste; // sale de B aunque C venza antes
        waste.productId = p.id;
        waste.productTitle = p.title;
        waste.quantity = -4;
        waste.lotId = lotId("B");
        QVERIFY(ProductRepository::moveStock({waste}, "Producto caducado", admin) > 0);
        QCOMPARE(left(LotRepository::all()), QString("C:2 B:3"));
        c.id = lotId("C");
        c.quantity = 0; // ya no queda: pasa a no tener fecha
        QVERIFY(LotRepository::save(c));
        QCOMPARE(left(LotRepository::all()), QString("B:3 -:2"));

        // Con la etiqueta de un lote se mueve ese, aunque otro venza antes.
        QVERIFY(receive(4, today.addDays(1), "D"));
        const int b = lotId("B"), d = lotId("D");
        QCOMPARE(left(LotRepository::all()), QString("D:4 B:3 -:2"));
        const auto scanned = ProductRepository::findByBarcode(LotRepository::labelCode(b).toLower());
        QVERIFY(scanned && scanned->id == p.id && scanned->scannedLot == b);
        QCOMPARE(ProductRepository::findByBarcode("lotes")->scannedLot, -1);
        QVERIFY(!ProductRepository::findByBarcode("LOTE999999") && !ProductRepository::findByBarcode("LOTE"));
        const auto sell = [&](std::initializer_list<std::pair<int, double>> lines) {
            Sale sale;
            sale.timestamp = QDateTime::currentDateTime();
            sale.userId = admin.id;
            sale.sellerName = admin.fullName;
            for (const auto &[lot, quantity] : lines) {
                sale.items << SaleItem{p.id, p.title, quantity, 10};
                sale.items.last().lotId = lot;
            }
            return SaleRepository::create(sale) ? sale.id : -1;
        };
        const auto giveBack = [&](int saleId, double quantity, int lot, bool restock = true) {
            ReturnRecord r;
            r.saleId = saleId;
            r.productId = p.id;
            r.productTitle = p.title;
            r.quantity = quantity;
            r.lotId = lot;
            r.restock = restock;
            r.userId = admin.id;
            r.sellerName = admin.fullName;
            r.timestamp = QDateTime::currentDateTime();
            return SaleRepository::createReturn(r);
        };
        const int both = sell({{b, 3}, {d, 2}, {-1, 1}}); // la que no se escaneó sale de lo que no tiene fecha
        QVERIFY(both > 0);
        QCOMPARE(left(LotRepository::all()), QString("D:2 -:1"));
        QVERIFY(ProductRepository::findByBarcode(LotRepository::labelCode(b))); // agotado, pero su etiqueta aún dice cuándo vence
        QVERIFY(giveBack(both, 1, d));
        QCOMPARE(left(LotRepository::all()), QString("D:3 -:1"));
        QVERIFY(giveBack(both, 1, b, false)); // merma: no regresa
        QCOMPARE(left(LotRepository::all()), QString("D:3 -:1"));
        QVERIFY(giveBack(both, 3, -1)); // sin escanear: lo que falta de sus líneas, 2 de B y 1 de D
        QCOMPARE(left(LotRepository::all()), QString("D:4 B:2 -:1"));
        const int plain = sell({{-1, 1}}); // vendida sin etiqueta y devuelta con ella
        QVERIFY(giveBack(plain, 1, b));
        QCOMPARE(left(LotRepository::all()), QString("D:4 B:3"));
        QVERIFY(sell({{d, 5}}) > 0); // más de las que quedaban del lote: el resto sale de los demás
        QCOMPARE(left(LotRepository::all()), QString("B:2"));
        QCOMPARE(ProductRepository::findById(p.id)->stock, 2.0);
        StockEntry one, two; // una entrada con dos fechas
        one.productId = two.productId = p.id;
        one.productTitle = two.productTitle = p.title;
        one.quantity = two.quantity = 6;
        one.expires = today.addDays(5);
        one.lot = "E";
        two.expires = today.addDays(35);
        two.lot = "F";
        QVERIFY(ProductRepository::moveStock({one, two}, "", admin) > 0);
        QCOMPARE(left(LotRepository::all()), QString("E:6 B:2 F:6"));
        Order order; // el pedido recuerda de qué lote se apartó
        order.createdAt = QDateTime::currentDateTime();
        order.userId = admin.id;
        order.sellerName = admin.fullName;
        order.customerName = "Ana";
        order.items.append({-1, p.id, p.title, QString(), 1, 10, 0, ByPiece, lotId("F")});
        QVERIFY(OrderRepository::create(order));
        QCOMPARE(OrderRepository::find(order.id)->items.first().lotId, lotId("F"));

        QVERIFY(LotRepository::claimNotice(today) && !LotRepository::claimNotice(today) && LotRepository::claimNotice(today.addDays(1)));
        edited = *ProductRepository::findById(p.id);
        edited.expiryDays = 0; // se apaga: deja de salir
        QVERIFY(ProductRepository::update(edited));
        QCOMPARE(left(LotRepository::all()), QString());
        QVERIFY(ProductRepository::setActive(p.id, false));
    }

    void restock() {
        const User admin = *UserRepository::findByUsername("admin");
        const QDate today = QDate::currentDate(), from = today.addDays(-9); // diez días contando hoy
        const auto make = [](const QString &code, const QString &title, double stock, double minStock, SaleUnit unit = ByPiece) {
            Product p = product(code, title);
            p.stock = stock;
            p.minStock = minStock;
            p.soldByWeight = unit;
            p.cost = 2;
            return ProductRepository::create(p) ? p : Product();
        };
        const Product bread = make("res-pan", "Pan res", 8, 3), ham = make("res-jamon", "Jamon res", 100, 0, ByWeight), kit = make("res-torta", "Torta res", 0, 0),
                      idle = make("res-quieto", "Quieto res", 1, 4), plenty = make("res-sobra", "Sobra res", 500, 0), owed = make("res-debe", "Debe res", 0, 0);
        QString error;
        QVERIFY2(ProductRepository::setComposite(kit.id, {{bread.id, 1}, {ham.id, 50}}, 0, &error), qPrintable(error));
        Sale s;
        s.timestamp = QDateTime(from, QTime(12, 0));
        s.userId = admin.id;
        s.sellerName = admin.fullName;
        s.items << SaleItem{bread.id, bread.title, 6, 1} << SaleItem{kit.id, kit.title, 5, 1} << SaleItem{plenty.id, plenty.title, 10, 1}
                << SaleItem{owed.id, owed.title, 10, 1};
        QVERIFY(SaleRepository::create(s));
        ReturnRecord r;
        r.saleId = s.id;
        r.productId = bread.id;
        r.productTitle = bread.title;
        r.quantity = 1;
        r.userId = admin.id;
        r.sellerName = admin.fullName;
        r.timestamp = QDateTime::currentDateTime();
        QVERIFY(SaleRepository::createReturn(r));

        QHash<QString, RestockItem> found;
        QStringList order;
        for (const RestockItem &item : ReportRepository::restock(from, today, 7))
            if (item.barcode.startsWith("res-")) found.insert(item.barcode, item), order << item.barcode;
        QCOMPARE(order, QStringList({"res-debe", "res-jamon", "res-pan", "res-quieto"})); // lo que se acaba antes; sin el compuesto ni lo que sobra
        QCOMPARE(found["res-pan"].perDay, 1.0);       // 6 - 1 devuelto + 5 dentro de la torta, en 10 días
        QCOMPARE(found["res-pan"].stock, -2.0);
        QCOMPARE(found["res-pan"].suggested, 10.0);   // 7 días + 3 de mínimo; lo negativo cuenta como 0
        QCOMPARE(found["res-jamon"].suggested, 200.0); // 25 g al día: 175, de 100 en 100
        QCOMPARE(found["res-debe"].suggested, 7.0);
        QCOMPARE(found["res-quieto"].suggested, 3.0); // sin ventas, hasta su mínimo
        QCOMPARE(found["res-quieto"].daysLeft(), -1.0);
        // En 0, sin ventas ni mínimo: no se sabe cuánto pedir, pero es un faltante.
        const Product empty = make("res-cero", "Cero res", 0, 0);
        const auto lists = [&](bool missing) {
            const auto items = ReportRepository::restock(from, today, 7, missing);
            return std::any_of(items.cbegin(), items.cend(), [](const RestockItem &i) { return i.barcode == "res-cero" && i.suggested == 0; });
        };
        QVERIFY(!lists(false) && lists(true));
        QVERIFY(ProductRepository::setActive(empty.id, false));
        QCOMPARE(ReportRepository::orderRows({found["res-jamon"]}).last(), QStringList({"res-jamon", "Jamon res", "0.2", "kg"}));
        const auto rows = ReportRepository::restockRows({found["res-jamon"]});
        QCOMPARE(rows.size(), 2);
        QCOMPARE(rows[0].size(), rows[1].size());
        QCOMPARE(rows[1][5], QString("0.2")); // en kg

        // Proveedores: agrupa, primero el del producto que se acaba antes; sin proveedor, al final.
        Supplier bakery, dairy;
        bakery.name = "  Panadería   Ana ";
        bakery.phone = "555";
        dairy.name = "Lácteos";
        QVERIFY(SupplierRepository::save(bakery, &error) && SupplierRepository::save(dairy, &error));
        QCOMPARE(bakery.name, QString("Panadería Ana"));
        Supplier again;
        again.name = "panadería ana";
        QVERIFY(!SupplierRepository::save(again, &error) && !error.isEmpty());
        again.name = " ";
        QVERIFY(!SupplierRepository::save(again, &error));
        QVERIFY(SupplierRepository::assign({bread.id, idle.id}, bakery.id));
        Product edited = *ProductRepository::findById(ham.id); // también desde el formulario
        edited.supplierId = dairy.id;
        QVERIFY(ProductRepository::update(edited));
        const auto grouped = [&] {
            QStringList out;
            for (const RestockItem &item : ReportRepository::restock(from, today, 7))
                if (item.barcode.startsWith("res-")) out << item.supplier + ":" + item.barcode;
            return out;
        };
        QCOMPARE(grouped(), QStringList({"Lácteos:res-jamon", "Panadería Ana:res-pan", "Panadería Ana:res-quieto", ":res-debe"}));
        for (const Supplier &saved : SupplierRepository::all()) QCOMPARE(saved.products, saved.id == bakery.id ? 2 : 1);
        const auto items = ReportRepository::restock(from, today, 7);
        QCOMPARE(ReportRepository::orderText(items, bakery.id, "Mi tienda").split('\n').size(), 3); // título y dos productos
        QVERIFY(ReportRepository::orderText(items, bakery.id, "Mi tienda").contains("• Pan res: 10"));
        QVERIFY(ReportRepository::orderText(items, dairy.id, "").contains("• Jamon res: 0.200 "));
        QVERIFY(ReportRepository::orderText(items, 999999, "Mi tienda").isEmpty());
        QVERIFY(SupplierRepository::remove(bakery.id, admin));
        QCOMPARE(ProductRepository::findById(bread.id)->supplierId, -1);
        QCOMPARE(grouped(), QStringList({"Lácteos:res-jamon", ":res-debe", ":res-pan", ":res-quieto"}));
        QVERIFY(SupplierRepository::assign({ham.id}, -1));
        QCOMPARE(ProductRepository::findById(ham.id)->supplierId, -1);
        QVERIFY(ProductRepository::setComposite(kit.id, {}, 0, &error));
        for (const Product &p : {bread, ham, kit, idle, plenty, owed}) QVERIFY(ProductRepository::setActive(p.id, false));
    }

    void removeProduct() {
        const User admin = *UserRepository::findByUsername("admin");
        Product part = product("del-1", "Parte"), combo = product("del-2", "Combo"), sold = product("del-3", "Vendido");
        for (Product *p : {&part, &combo, &sold}) QVERIFY(ProductRepository::create(*p));
        QString error;
        QVERIFY(ProductRepository::setComposite(combo.id, {{part.id, 1}}, 0, &error));
        Promotion promo;
        promo.name = "Del combo";
        promo.productId = combo.id;
        promo.percent = 10;
        promo.start = promo.end = QDate::currentDate();
        QVERIFY(PromotionRepository::save(promo));
        const auto sell = [&] {
            Sale s;
            s.timestamp = QDateTime::currentDateTime();
            s.userId = admin.id;
            s.sellerName = admin.fullName;
            s.items << SaleItem{sold.id, sold.title, 1, 10.5};
            return SaleRepository::create(s) ? s.id : -1;
        };
        QVERIFY(sell() > 0);

        const int logged = DatabaseManager::deletions().size();
        QVERIFY(!ProductRepository::remove(sold.id, admin, &error)); // su historial se protege
        QVERIFY(!ProductRepository::remove(part.id, admin, &error)); // cambiaría el precio del combo
        QVERIFY(ProductRepository::findById(sold.id) && ProductRepository::findById(part.id));
        QCOMPARE(DatabaseManager::deletions().size(), logged);

        QVERIFY2(ProductRepository::remove(combo.id, admin, &error), qPrintable(error)); // con su receta y su promoción
        QVERIFY(!ProductRepository::findById(combo.id));
        for (const Promotion &p : PromotionRepository::all()) QVERIFY(p.productId != combo.id);
        QCOMPARE(DatabaseManager::deletions().first().label, QString("Combo"));
        QVERIFY2(ProductRepository::remove(part.id, admin, &error), qPrintable(error)); // ya no es componente de nadie

        // Otra caja lo vendió sin conexión y sube la venta después: entra con su título, sin producto.
        sold.id = part.id;
        const int late = sell();
        QVERIFY(late > 0);
        QSqlQuery q(DatabaseManager::instance().db());
        QVERIFY(q.exec(QString("SELECT product_id, title FROM sale_items WHERE sale_id = %1").arg(late)) && q.next());
        QVERIFY(q.value(0).isNull());
        QCOMPARE(q.value(1).toString(), QString("Vendido"));
        QVERIFY(ProductRepository::setActive(ProductRepository::findByBarcode("del-3")->id, false));
    }

    void ordersAndQuotes() {
        const User admin = *UserRepository::findByUsername("admin");
        Product cake = product("750999", "Pastel chico");
        QVERIFY(ProductRepository::create(cake));
        Order o;
        o.createdAt = QDateTime::currentDateTime();
        o.userId = admin.id;
        o.sellerName = admin.fullName;
        o.customerName = "Rosa";
        o.customerPhone = "555 000 1111";
        o.items.append({-1, cake.id, cake.title, QString(), 2, cake.price, 1, ByPiece});
        o.items.append({-1, -1, "Pastel de 3 pisos", "Chocolate, para el sábado", 1, 0, 0, ByPiece}); // precio por acordar
        QVERIFY(o.isQuote());
        Order empty = o;
        empty.items.clear();
        QVERIFY(!OrderRepository::create(empty)); // sin líneas no hay pedido
        QVERIFY(OrderRepository::create(o));
        QVERIFY(o.id > 0);

        auto saved = OrderRepository::find(o.id);
        QVERIFY(saved);
        QCOMPARE(saved->status, QString("pendiente"));
        QCOMPARE(saved->items.size(), 2);
        QCOMPARE(saved->items[0].productId, cake.id);
        QCOMPARE(saved->items[1].productId, -1);
        QCOMPARE(saved->items[1].details, QString("Chocolate, para el sábado"));
        QVERIFY(saved->isQuote());
        QCOMPARE(saved->total(), 20.0); // 2 × 10.50 − 1; lo personalizado aún en 0

        const int customId = saved->items[1].id;
        QVERIFY(!OrderRepository::setItemPrice(o.id, saved->items[0].id, 99)); // lo del catálogo tiene su precio
        QVERIFY(!OrderRepository::setItemPrice(o.id, customId, -5));
        QVERIFY(OrderRepository::setItemPrice(o.id, customId, 450));
        saved = OrderRepository::find(o.id);
        QVERIFY(!saved->isQuote()); // ya es pedido
        QCOMPARE(saved->total(), 470.0);

        // Se cobra con una venta que incluye la línea personalizada (sin producto: no toca existencias).
        Sale sale;
        sale.timestamp = QDateTime::currentDateTime();
        sale.userId = admin.id;
        sale.sellerName = admin.fullName;
        for (const OrderItem &it : saved->items) {
            SaleItem s;
            s.productId = it.productId;
            s.title = it.title;
            s.quantity = it.quantity;
            s.unitPrice = it.unitPrice;
            sale.items.append(s);
        }
        const double stockBefore = ProductRepository::findById(cake.id)->stock;
        QVERIFY(SaleRepository::create(sale));
        QCOMPARE(ProductRepository::findById(cake.id)->stock, stockBefore - 2);
        QVERIFY(OrderRepository::complete(o.id, sale.id));
        QVERIFY(!OrderRepository::complete(o.id, sale.id)); // ya no está pendiente
        QVERIFY(!OrderRepository::cancel(o.id));
        QVERIFY(!OrderRepository::setItemPrice(o.id, customId, 1)); // cobrado: ya no cambia
        saved = OrderRepository::find(o.id);
        QCOMPARE(saved->status, QString("completado"));
        QCOMPARE(saved->saleId, sale.id);

        Order other = o; // otro pedido, cancelado
        other.id = -1;
        QVERIFY(OrderRepository::create(other));
        QVERIFY(OrderRepository::cancel(other.id));
        const QVector<Order> all = OrderRepository::all();
        QVERIFY(all.size() >= 2);
        QCOMPARE(all[0].id, other.id); // el más reciente primero
        QCOMPARE(all[0].status, QString("cancelado"));
        QCOMPARE(all[0].items.size(), 2);
    }

    // Sin llavero, cada lectura esperaba procesando eventos, y Ventas se cerraba al mostrarse. Solo la primera puede esperar.
    void secretWaitsOnlyOnce() {
        DatabaseManager::secret("prueba/llavero");
        bool eventsRan = false;
        QTimer::singleShot(0, this, [&] { eventsRan = true; });
        DatabaseManager::secret("prueba/llavero");
        QVERIFY(!eventsRan);
        QCoreApplication::processEvents();
    }

    void centralPasswordInKeychain() {
        const DbConnection before = DatabaseManager::central();
        DbConnection c = before;
        c.host = before.host.isEmpty() ? "central.invalid" : before.host;
        c.password = "secreta";
        DatabaseManager::saveCentral(c);
        QCOMPARE(DatabaseManager::central().password, QString("secreta")); // del llavero, o de QSettings si no hay llavero
        DatabaseManager::saveCentral(before);
        QCOMPARE(DatabaseManager::central().password, before.password);

        StoreConfig cfg = StoreConfigRepository::load();
        cfg.telegramBotToken = "123:abc";
        QVERIFY(StoreConfigRepository::save(cfg));
        QCOMPARE(StoreConfigRepository::load().telegramBotToken, QString("123:abc"));
        QSqlQuery q("SELECT telegram_bot_token FROM store_config WHERE id = 1", DatabaseManager::instance().db());
        QVERIFY(q.next());
        QVERIFY(q.value(0).toString().isEmpty()); // no queda en la base compartida
        cfg.telegramBotToken.clear();
        QVERIFY(StoreConfigRepository::save(cfg));
        QVERIFY(StoreConfigRepository::load().telegramBotToken.isEmpty());
    }

    void promotionsAndVouchers() {
        auto line = [](int productId, const QString &category, double qty, double price) {
            SaleItem it;
            it.productId = productId;
            it.category = category;
            it.quantity = qty;
            it.unitPrice = price;
            return it;
        };
        Promotion pct;
        pct.name = "10 % en pan";
        pct.productId = 1;
        pct.percent = 10;
        Promotion twoForOne;
        twoForOne.name = "2x1 en lácteos";
        twoForOne.category = "Lácteos";
        twoForOne.kind = "nxm";
        twoForOne.id = 8;

        // Categoría: 3 piezas de dos productos distintos, se regala 1, la más barata.
        QVector<SaleItem> items{line(1, "Pan", 2, 10), line(2, "Lácteos", 2, 30), line(3, "Lácteos", 1, 20)};
        items[0].discount = 3; // del cliente: mayor que el 10 % de la promoción ($2), gana
        QCOMPARE(PromotionRepository::apply(items, {pct, twoForOne}, std::nullopt), 0.0);
        QCOMPARE(items[0].discount, 3.0);
        QCOMPARE(items[1].discount, 0.0);
        QCOMPARE(items[2].discount, 20.0);
        QCOMPARE(items[1].promotionId, 8); // la que se paga también es parte del 2x1
        QCOMPARE(items[2].promotionId, 8);
        QCOMPARE(items[0].promotionId, -1);

        // Vale no acumulable: solo la línea sin oferta ($60). Acumulable: sobre lo que queda de todo, sin pasarse.
        Voucher v;
        v.value = 100;
        items = {line(1, "Pan", 2, 10), line(2, "Lácteos", 2, 30), line(3, "Lácteos", 1, 20)};
        QCOMPARE(PromotionRepository::apply(items, {pct, twoForOne}, v), 60.0);
        QCOMPARE(items[1].discount, 60.0);
        QCOMPARE(items[0].discount, 2.0);
        v.stackable = true;
        v.percent = true;
        v.value = 50;
        items = {line(1, "Pan", 2, 10), line(2, "Lácteos", 2, 30), line(3, "Lácteos", 1, 20)};
        QCOMPARE(PromotionRepository::apply(items, {pct, twoForOne}, v), 39.0); // 50 % de (18 + 60 + 0)
        items[0].manualDiscount = 0; // F6 a mano: ninguna promoción la toca
        items[0].discount = 0;
        PromotionRepository::apply(items, {pct}, std::nullopt);
        QCOMPARE(items[0].discount, 0.0);

        QVERIFY(!PromotionRepository::validate(pct).isEmpty()); // sin fechas
        pct.start = QDate::currentDate();
        pct.end = pct.start;
        QVERIFY(PromotionRepository::save(pct));
        QCOMPARE(PromotionRepository::activeOn(QDate::currentDate()).size(), 1);
        QCOMPARE(PromotionRepository::activeOn(QDate::currentDate().addDays(1)).size(), 0);

        // Vale de un solo uso: la segunda venta con el mismo código se rechaza entera.
        const auto vouchers = PromotionRepository::createVouchers(2, false, 5, false);
        QCOMPARE(vouchers.size(), 2);
        QVERIFY(vouchers[0].code.startsWith("VALE"));
        QVERIFY(vouchers[0].code != vouchers[1].code);
        const User admin = *UserRepository::findByUsername("admin");
        Sale s;
        s.timestamp = QDateTime::currentDateTime();
        s.userId = admin.id;
        s.sellerName = admin.fullName;
        s.items << line(-1, QString(), 1, 10);
        s.items[0].title = "Varios";
        s.voucherCode = vouchers[0].code;
        QVERIFY(SaleRepository::create(s));
        QVERIFY(PromotionRepository::findVoucher(vouchers[0].code.toLower())->usedAt.isValid());
        QCOMPARE(SaleRepository::findSale(s.id)->voucherCode, s.voucherCode); // sale en el ticket reimpreso
        QVERIFY(!SaleRepository::findSale(s.id)->items[0].byWeight);          // "Varios": sin producto
        Sale copy = s;
        copy.uuid.clear();
        QVERIFY(!SaleRepository::create(copy));
        QVERIFY(!PromotionRepository::findVoucher(vouchers[1].code)->usedAt.isValid());

        // Devolución de un 2x1 de categoría guardado: 2 leches de $30 y un yogurt de $20 regalado, pagado $60.
        // Se devuelve completo o nada: con una sola leche el cliente se quedaría piezas a precio de promoción.
        Product milk = product("780001", "Leche"), yogurt = product("780002", "Yogurt");
        QVERIFY(ProductRepository::create(milk));
        QVERIFY(ProductRepository::create(yogurt));
        Sale promo;
        promo.timestamp = QDateTime::currentDateTime();
        promo.userId = admin.id;
        promo.sellerName = admin.fullName;
        promo.items << line(milk.id, QString(), 2, 30) << line(yogurt.id, QString(), 1, 20);
        promo.items[0].title = milk.title;
        promo.items[1].title = yogurt.title;
        promo.items[1].discount = 20;
        promo.items[0].promotionId = promo.items[1].promotionId = 8;
        promo.items << line(milk.id, QString(), 1, 30); // otro renglón de leche, sin promoción: también va
        promo.items[2].title = milk.title;
        QVERIFY(SaleRepository::create(promo));
        ReturnRecord r;
        r.saleId = promo.id;
        r.productId = milk.id;
        r.quantity = 1;
        r.userId = admin.id;
        r.sellerName = admin.fullName;
        r.timestamp = QDateTime::currentDateTime();
        QString error;
        QVERIFY(!SaleRepository::createReturn(r, &error));
        QVERIFY(error.contains(yogurt.title));
        r.quantity = 3;
        QVector<ReturnRecord> rows;
        QVERIFY(SaleRepository::createReturn(r, &error, &rows));
        QCOMPARE(rows.size(), 2);
        QCOMPARE(rows[0].productId, milk.id);
        QCOMPARE(rows[0].refund + rows[1].refund, 90.0);
        QCOMPARE(rows[1].quantity, 1.0);
        QVERIFY(!SaleRepository::createReturn(r)); // ya se devolvió
        r.productId = yogurt.id;
        r.quantity = 1;
        QVERIFY(!SaleRepository::createReturn(r));

        // Plazos en días naturales: por falla 60 (ley); sin falla, solo los de la política de la tienda (0 = no ofrece).
        Sale old;
        old.timestamp = QDateTime::currentDateTime().addDays(-30);
        old.userId = admin.id;
        old.sellerName = admin.fullName;
        old.items << line(milk.id, QString(), 3, 30);
        old.items[0].title = milk.title;
        QVERIFY(SaleRepository::create(old));
        ReturnRecord late = r;
        late.saleId = old.id;
        late.productId = milk.id;
        late.defect = false;
        QVERIFY(!SaleRepository::createReturn(late, &error)); // sin política
        StoreConfig cfg = StoreConfigRepository::load();
        cfg.returnDays = 15;
        QVERIFY(StoreConfigRepository::save(cfg));
        QVERIFY(!SaleRepository::createReturn(late, &error)); // 30 días > 15
        cfg.returnDays = 30;
        QVERIFY(StoreConfigRepository::save(cfg));
        QVERIFY2(SaleRepository::createReturn(late, &error), qPrintable(error)); // justo el día 30
        late.defect = true;
        late.timestamp = QDateTime::currentDateTime().addDays(31); // día 61 desde la venta
        QVERIFY(!SaleRepository::createReturn(late, &error));
        late.timestamp = QDateTime::currentDateTime().addDays(30); // día 60
        QVERIFY2(SaleRepository::createReturn(late, &error), qPrintable(error));
        cfg.returnDays = 0;
        QVERIFY(StoreConfigRepository::save(cfg));

        // Con garantía, por falla hasta sus días: 100 días después pasa si tiene 120, no si no tiene.
        Product tv = product("780003", "Televisor");
        tv.warrantyDays = 120;
        QVERIFY(ProductRepository::create(tv));
        QCOMPARE(ProductRepository::findByBarcode("780003")->warrantyDays, 120);
        Sale tvSale = old;
        tvSale.id = -1;
        tvSale.uuid.clear();
        tvSale.timestamp = QDateTime::currentDateTime().addDays(-100);
        tvSale.items[0].productId = tv.id;
        tvSale.items[0].title = tv.title;
        QVERIFY(SaleRepository::create(tvSale));
        ReturnRecord byWarranty = r;
        byWarranty.saleId = tvSale.id;
        byWarranty.productId = tv.id;
        byWarranty.timestamp = QDateTime::currentDateTime();
        QVERIFY2(SaleRepository::createReturn(byWarranty, &error), qPrintable(error));
        tv.warrantyDays = 0;
        QVERIFY(ProductRepository::update(tv));
        QVERIFY(!SaleRepository::createReturn(byWarranty, &error));

        // Merma: no vuelve al inventario. Reembolso con tarjeta: no sale de la caja. El monto queda guardado.
        tv.warrantyDays = 120;
        QVERIFY(ProductRepository::update(tv));
        const double stockBefore = ProductRepository::findByBarcode("780003")->stock;
        const auto cashOut = [&] {
            double out = 0;
            for (const CashMovement &m : SaleRepository::cashMovementsSince(QDateTime(QDate::currentDate().addDays(-1), QTime()))) if (m.kind == "salida") out += m.amount;
            return out;
        };
        const double outBefore = cashOut();
        byWarranty.restock = false;
        byWarranty.refundMethod = "tarjeta";
        QVERIFY2(SaleRepository::createReturn(byWarranty, &error), qPrintable(error));
        QCOMPARE(ProductRepository::findByBarcode("780003")->stock, stockBefore);
        QCOMPARE(cashOut(), outBefore);
        bool found = false;
        for (const ReturnRecord &saved : SaleRepository::allReturns())
            if (saved.id == byWarranty.id) {
                found = true;
                QVERIFY(!saved.restock);
                QCOMPARE(saved.refund, 30.0);
            }
        QVERIFY(found);
        byWarranty.restock = true;
        byWarranty.refundMethod = "efectivo"; // en efectivo sale todo, aunque se haya pagado de otra forma
        QVERIFY2(SaleRepository::createReturn(byWarranty, &error), qPrintable(error));
        QCOMPARE(ProductRepository::findByBarcode("780003")->stock, stockBefore + 1);
        QCOMPARE(cashOut(), outBefore + 30.0);
        QVERIFY(SaleRepository::findSale(tvSale.id)->items.size() == 1);
        QVERIFY(!SaleRepository::findSale(999999));
        QCOMPARE(SaleRepository::returnedQuantities(tvSale.id).value(tv.id), 3.0); // garantía + merma + efectivo
        bool listed = false;
        for (const Sale &found : SaleRepository::salesSince(QDateTime(QDate::currentDate().addDays(-101), QTime())))
            if (found.id == tvSale.id) listed = found.items.size() == 1 && found.items[0].productId == tv.id;
        QVERIFY(listed);
        for (const Sale &found : SaleRepository::salesSince(QDateTime(QDate::currentDate().addDays(-99), QTime())))
            QVERIFY(found.id != tvSale.id); // fuera del periodo
        const QDateTime sold = SaleRepository::findSale(tvSale.id)->timestamp;
        const auto listedIn = [&](const QDate &from, const QDate &before) {
            for (const Sale &found : SaleRepository::salesSince(from.startOfDay(), before.startOfDay()))
                if (found.id == tvSale.id) return found.items.size() == 1;
            return false;
        };
        QVERIFY(listedIn(sold.date(), sold.date().addDays(1)));   // solo ese día, con sus renglones
        QVERIFY(!listedIn(sold.date().addDays(-5), sold.date())); // el día final no entra
        StoreConfig notify = StoreConfigRepository::load();
        QVERIFY(notify.notifyReturns); // por omisión, avisa
        notify.notifyReturns = false;
        QVERIFY(StoreConfigRepository::save(notify));
        QVERIFY(!StoreConfigRepository::load().notifyReturns);
        // Qué avisar: por omisión no cada venta; se puede apagar todo, y con Telegram apagado no sale nada.
        QVERIFY(!notify.telegramEvents.contains("ventas") && notify.telegramEvents.contains("corte"));
        QCOMPARE(notify.telegramEvents, StoreConfig().telegramEvents);
        notify.telegramEnabled = true;
        notify.telegramEvents = QStringList{"ventas"};
        QVERIFY(StoreConfigRepository::save(notify));
        QVERIFY(StoreConfigRepository::load().notifies("ventas"));
        QVERIFY(!StoreConfigRepository::load().notifies("admin")); // solo si se marca
        notify.telegramEvents << "admin";
        QVERIFY(StoreConfigRepository::save(notify));
        QVERIFY(StoreConfigRepository::load().notifies("admin"));
        QVERIFY(!StoreConfigRepository::load().notifies("corte") && !StoreConfigRepository::load().notifies("devoluciones"));
        notify.telegramEvents.clear();
        notify.telegramEnabled = false;
        QVERIFY(StoreConfigRepository::save(notify));
        QVERIFY(StoreConfigRepository::load().telegramEvents.isEmpty());
        notify.telegramEvents = StoreConfig().telegramEvents;
        notify.notifyReturns = true;
        QVERIFY(StoreConfigRepository::save(notify));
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

    // El de cada corte: deja los más recientes, sin tocar los de retención legal ni otros archivos.
    void backupToKeepsTheNewest() {
        QTemporaryDir dir;
        const QString kind = DatabaseManager::instance().isCentral() ? "central-" : "pos-";
        const auto file = [&](const QString &name) { return dir.filePath(name); };
        for (const QString &name : {kind + "2020-01-01-000000.db", kind + "2020-01-02-000000.db", kind + "2020-01-03-000000.db",
                                    kind + "2020-01-01-000000.db.hold", QString("fotos.db")})
            QVERIFY(QFile(file(name)).open(QIODevice::WriteOnly));
        QString path;
        QCOMPARE(DatabaseManager::backupTo(m_dir.filePath("pos.db"), dir.path(), 2, &path), QString());
        QVERIFY(QFileInfo(path).size() > 0);
        QVERIFY(QFile::exists(file(kind + "2020-01-01-000000.db")));  // .hold
        QVERIFY(!QFile::exists(file(kind + "2020-01-02-000000.db"))); // el más viejo de los demás
        QVERIFY(QFile::exists(file(kind + "2020-01-03-000000.db")));
        QVERIFY(QFile::exists(file("fotos.db")));

        QSettings().setValue("backup/dir", dir.filePath("usb-desconectada"));
        QVERIFY(DatabaseManager::backupAfterCut().contains("usb-desconectada"));
        QVERIFY(!QDir(dir.filePath("usb-desconectada")).exists()); // no la inventa en el disco
        QVERIFY(!DatabaseManager::missingBackupDir().isEmpty());

        // El automático, por partes: productos y clientes solo si cambiaron; el de ventas reemplaza al de su día, semana o mes.
        QSettings().setValue("backup/dir", dir.path());
        QVERIFY(DatabaseManager::missingBackupDir().isEmpty());
        const QString parts = DatabaseManager::autoBackupDir(), base = m_dir.filePath("pos.db");
        const auto files = [&parts](const QString &part) { return QDir(parts).entryList({part + "-*.db"}, QDir::Files, QDir::Name); };
        const auto touch = [&parts](const QString &part, const QDate &date) {
            return QFile(parts + "/" + part + "-" + date.toString("yyyy-MM-dd") + "-000000.db").open(QIODevice::WriteOnly);
        };
        QVERIFY(DatabaseManager::autoBackupDue());
        QCOMPARE(DatabaseManager::backupParts(base, parts), QString());
        QVERIFY(!DatabaseManager::autoBackupDue());
        const QStringList products = files("productos"), customers = files("clientes"), sales = files("ventas");
        QCOMPARE(products.size(), 1);
        QCOMPARE(customers.size(), 1);
        QCOMPARE(sales.size(), 1);
        QTest::qWait(1100); // el nombre lleva la hora al segundo
        QCOMPARE(DatabaseManager::backupParts(base, parts), QString()); // nada cambió
        QCOMPARE(files("productos"), products);
        QCOMPARE(files("clientes"), customers);
        QCOMPARE(files("ventas").size(), 1);
        QVERIFY(files("ventas") != sales);
        QVERIFY(QSqlQuery(DatabaseManager::instance().db()).exec("UPDATE products SET stock = stock + 1"));
        QTest::qWait(1100);
        QCOMPARE(DatabaseManager::backupParts(base, parts), QString());
        QCOMPARE(files("productos").size(), 2); // el nuevo y el anterior
        QCOMPARE(files("clientes"), customers);
        QVERIFY(QSqlQuery(DatabaseManager::instance().db()).exec("UPDATE products SET stock = stock - 1"));
        QVERIFY(QDir(parts).entryList({"*.parcial"}, QDir::Files).isEmpty() && !QFile::exists(base + ".foto"));

        const QDate thursday(2026, 12, 31);
        QCOMPARE(DatabaseManager::backupPeriodStart("day", thursday), thursday);
        QCOMPARE(DatabaseManager::backupPeriodStart("week", thursday), QDate(2026, 12, 28));
        QCOMPARE(DatabaseManager::backupPeriodStart("week", QDate(2027, 1, 3)), QDate(2026, 12, 28)); // domingo, y cambia el año
        QCOMPARE(DatabaseManager::backupPeriodStart("month", thursday), QDate(2026, 12, 1));
        for (const QString &every : {QString("day"), QString("week"), QString("month")}) {
            QSettings().setValue("backup/every", every);
            const QDate start = DatabaseManager::backupPeriodStart(every, QDate::currentDate());
            for (const QDate &date : {start.addDays(-1), start}) {
                for (const QString &old : files("ventas")) QFile::remove(parts + "/" + old);
                QVERIFY(touch("ventas", date));
                QTest::qWait(1100);
                QCOMPARE(DatabaseManager::backupParts(base, parts), QString());
                QCOMPARE(files("ventas").size(), date < start ? 2 : 1); // el del periodo anterior se queda
            }
        }
        for (const QString &old : files("ventas")) QFile::remove(parts + "/" + old);
        QVERIFY(touch("ventas", QDate::currentDate().addDays(-1)));
        QVERIFY(!DatabaseManager::autoBackupDue()); // el de ayer, al cerrar: lo normal
        for (const QString &old : files("ventas")) QFile::remove(parts + "/" + old);
        QVERIFY(touch("ventas", QDate::currentDate().addDays(-2)));
        QVERIFY(DatabaseManager::autoBackupDue());
        QSettings().setValue("backup/every", "otra cosa");
        QCOMPARE(DatabaseManager::backupEvery(), QString("day"));
        QSettings().remove("backup/every");
        QSettings().remove("backup/dir");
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
        Product p = product("750998", "Después del corte");
        QVERIFY(!ProductRepository::create(p));
        mgr.rollback();
        QTest::qWait(2100);
        QVERIFY(ProductRepository::create(p)); // ya fuera de la transacción, vuelve sola
    }

    // Un COMMIT que falla no deja la transacción abierta: lo que sigue se guarda de verdad.
    void failedCommitDoesNotBlockTheRegister() {
        auto &mgr = DatabaseManager::instance();
        if (mgr.isCentral()) QSKIP("Solo con SQLite");
        QVERIFY(QSqlQuery(mgr.db()).exec("PRAGMA busy_timeout = 100"));
        Product p = product("busy-1", "Con respaldo");
        const auto count = [](QSqlDatabase db) {
            QSqlQuery q("SELECT COUNT(*) FROM products WHERE barcode = 'busy-1'", db);
            return q.next() ? q.value(0).toInt() : -1;
        };
        {
            QSqlDatabase reader = QSqlDatabase::addDatabase("QSQLITE", "lector"); // como un respaldo a medias
            reader.setDatabaseName(mgr.db().databaseName());
            QVERIFY(reader.open());
            {
                QSqlQuery q(reader);
                QVERIFY(q.exec("BEGIN") && q.exec("SELECT id FROM users") && q.next());
                QVERIFY(mgr.begin());
                QVERIFY(ProductRepository::create(p));
                QVERIFY(!mgr.commit());
                q.finish();
                QVERIFY(q.exec("ROLLBACK"));
            }
            QCOMPARE(count(mgr.db()), 0);
            QVERIFY(mgr.begin());
            QVERIFY(ProductRepository::create(p));
            QVERIFY(mgr.commit());
            QCOMPARE(count(reader), 1); // en disco, no solo en esta conexión
        }
        QSqlDatabase::removeDatabase("lector");
        QVERIFY(QSqlQuery(mgr.db()).exec("PRAGMA busy_timeout = 5000"));
    }

    // Dos cajas devuelven la misma pieza a la vez: la segunda espera a la primera y ya no la encuentra.
    void twoRegistersCannotReturnTheSamePiece() {
        if (!DatabaseManager::instance().isCentral()) QSKIP("Solo con base central");
        const User admin = *UserRepository::findByUsername("admin");
        Product p = product("ret-2", "Una sola");
        QVERIFY(ProductRepository::create(p));
        Sale s;
        s.timestamp = QDateTime::currentDateTime();
        s.userId = admin.id;
        s.sellerName = admin.fullName;
        SaleItem it;
        it.productId = p.id;
        it.title = p.title;
        it.quantity = 1;
        it.unitPrice = 10;
        s.items = {it};
        QVERIFY(SaleRepository::create(s));

        const DbConnection c = DatabaseManager::central();
        QSemaphore returned;
        bool other = false;
        QThread *t = QThread::create([&] {
            {
                QSqlDatabase db = QSqlDatabase::addDatabase("QPSQL", "otra-caja");
                db.setHostName(c.host);
                db.setPort(c.port);
                db.setDatabaseName(c.name);
                db.setUserName(c.user);
                other = db.open() && db.transaction();
                QSqlQuery q(db);
                other = other && q.exec(QString("UPDATE sales SET total = total WHERE id = %1").arg(s.id))
                        && q.exec(QString("INSERT INTO returns (sale_id, product_id, product_title, quantity, reason, user_id, seller_name, timestamp, refund) "
                                          "VALUES (%1, %2, 'Una sola', 1, 'x', %3, 'Otra', '2026-01-01T10:00:00', 10)").arg(s.id).arg(p.id).arg(admin.id));
                returned.release();
                QThread::msleep(500); // esta caja llega antes de que la otra confirme
                other = other && db.commit();
            }
            QSqlDatabase::removeDatabase("otra-caja");
        });
        t->start();
        returned.acquire();
        ReturnRecord r;
        r.saleId = s.id;
        r.productId = p.id;
        r.productTitle = p.title;
        r.quantity = 1;
        r.userId = admin.id;
        r.sellerName = admin.fullName;
        r.timestamp = QDateTime::currentDateTime();
        const bool twice = SaleRepository::createReturn(r);
        t->wait();
        delete t;
        QVERIFY(other);
        QVERIFY(!twice);
    }

    // La conexión se corta justo al confirmar: la venta se repite sola con su mismo uuid y queda una.
    void saleSurvivesADropAtCommit() {
        auto &mgr = DatabaseManager::instance();
        if (!mgr.isCentral()) QSKIP("Solo con base central");
        const auto run = [&](const char *sql) { return QSqlQuery(mgr.db()).exec(sql); };
        QVERIFY(run("CREATE SEQUENCE corte_seq")); // no se deshace con la transacción: corta solo la primera vez
        QVERIFY(run("CREATE FUNCTION corta() RETURNS trigger AS $$ BEGIN IF nextval('corte_seq') = 1 THEN "
                    "PERFORM pg_terminate_backend(pg_backend_pid()); END IF; RETURN NULL; END $$ LANGUAGE plpgsql"));
        QVERIFY(run("CREATE CONSTRAINT TRIGGER corta AFTER INSERT ON sales DEFERRABLE INITIALLY DEFERRED FOR EACH ROW EXECUTE FUNCTION corta()"));
        const User admin = *UserRepository::findByUsername("admin");
        Sale s;
        s.timestamp = QDateTime::currentDateTime();
        s.userId = admin.id;
        s.sellerName = admin.fullName;
        SaleItem it;
        it.title = "Varios";
        it.quantity = 1;
        it.unitPrice = 10;
        s.items = {it};
        const bool saved = SaleRepository::create(s);
        QVERIFY(run("DROP TRIGGER corta ON sales") && run("DROP FUNCTION corta()"));
        QSqlQuery cuts("SELECT last_value FROM corte_seq", mgr.db());
        QVERIFY(cuts.next());
        QCOMPARE(cuts.value(0).toInt(), 2); // sí se cortó una vez
        cuts.finish();
        QVERIFY(run("DROP SEQUENCE corte_seq"));
        QVERIFY(saved && !s.pending);
        QSqlQuery q(QString("SELECT COUNT(*), MAX(id) FROM sales WHERE uuid = '%1'").arg(s.uuid), mgr.db());
        QVERIFY(q.next());
        QCOMPARE(q.value(0).toInt(), 1);
        QCOMPARE(q.value(1).toInt(), s.id);
    }

    // La venta, el pedido y la cuenta de la mesa se guardan juntos: si uno no se puede cerrar, no queda nada a medias.
    void saleClosesWhatItCharges() {
        const User admin = *UserRepository::findByUsername("admin");
        const auto countSales = [] {
            QSqlQuery q("SELECT COUNT(*) FROM sales", DatabaseManager::instance().db());
            return q.next() ? q.value(0).toInt() : -1;
        };
        const auto newSale = [&](const QVector<SaleItem> &items) {
            Sale s;
            s.timestamp = QDateTime::currentDateTime();
            s.userId = admin.id;
            s.sellerName = admin.fullName;
            s.items = items;
            return s;
        };
        // Pedido
        Order o;
        o.createdAt = QDateTime::currentDateTime();
        o.userId = admin.id;
        o.sellerName = admin.fullName;
        o.customerName = "Ana";
        OrderItem line;
        line.title = "Pastel";
        line.quantity = 1;
        line.unitPrice = 300;
        line.byWeight = ByVolume;
        o.items = {line};
        QVERIFY(OrderRepository::create(o));
        QCOMPARE(OrderRepository::find(o.id)->items[0].byWeight, ByVolume);
        Sale s = newSale({SaleItem{-1, "Pastel", 1, 300}});
        s.orderId = o.id;
        QVERIFY(SaleRepository::create(s));
        QCOMPARE(OrderRepository::find(o.id)->saleId, s.id);
        int before = countSales();
        Sale again = newSale(s.items); // otra caja con el mismo pedido abierto
        again.orderId = o.id;
        bool closeFailed = false;
        QVERIFY(!SaleRepository::create(again, &closeFailed));
        QVERIFY(closeFailed);
        QCOMPARE(countSales(), before);
        again.orderId = -1; // el cajero decide registrarla de todos modos
        QVERIFY(SaleRepository::create(again));

        // Mesa: una línea de la cuenta y algo agregado en caja, sin producto; queda otra por cobrar.
        QVERIFY(RestaurantRepository::addTable("Mesa cobro", 2));
        int table = -1;
        for (const DiningTable &t : RestaurantRepository::tables())
            if (t.name == "Mesa cobro") table = t.id;
        const int session = RestaurantRepository::open(table, admin, 1);
        QVERIFY(session >= 0);
        QCOMPARE(RestaurantRepository::orderCount(session), 0);
        QVERIFY(RestaurantRepository::addItems(session, {{-1, -1, "Sopa", 1, 50, QString()}, {-1, -1, "Agua", 1, 20, QString()}}));
        QCOMPARE(RestaurantRepository::orderCount(session), 1); // dos platillos, una sola comanda
        const QVector<TableItem> bill = RestaurantRepository::items(session);
        QCOMPARE(bill.size(), 2);
        const auto charge = [&](const TableItem &it) {
            SaleItem i{-1, it.title, it.quantity, it.unitPrice};
            i.tableItemId = it.id;
            return i;
        };
        Sale first = newSale({charge(bill[0]), SaleItem{-1, "Postre", 1, 30}});
        first.tableSession = session;
        QVERIFY(SaleRepository::create(first));
        QCOMPARE(RestaurantRepository::items(session).size(), 1); // el postre ya entró cobrado
        QCOMPARE(RestaurantRepository::kitchenItems(session).size(), 3);
        before = countSales();
        Sale twice = newSale({charge(bill[0])}); // esa línea ya se cobró, aunque la mesa siga abierta
        twice.tableSession = session;
        QVERIFY(!SaleRepository::create(twice, &closeFailed));
        QCOMPARE(countSales(), before);
        Sale last = newSale({charge(bill[1])});
        last.tableSession = session;
        QVERIFY(SaleRepository::create(last));
        QCOMPARE(RestaurantRepository::table(table)->status, QString("libre"));
        for (int id : {first.id, last.id}) { // también al reimprimir, con la mesa ya libre
            Sale ticket = *SaleRepository::findSale(id);
            RestaurantRepository::loadTable(ticket);
            QCOMPARE(ticket.tableName, QString("Mesa cobro"));
            QCOMPARE(ticket.waiterName, admin.fullName);
            QCOMPARE(ticket.guests, 1);
        }
        before = countSales();
        Sale late = newSale({charge(bill[1])}); // ya cobrada y cerrada
        late.tableSession = session;
        QVERIFY(!SaleRepository::create(late, &closeFailed));
        QCOMPARE(countSales(), before);
        QVERIFY(RestaurantRepository::removeTable(table));
    }

    // Una base de la primera versión se pone al día; si un paso falla, queda como estaba.
    void oldSchemaIsUpgradedOrLeftAlone() {
        const auto openOld = [&](const QString &name) {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", name);
            db.setDatabaseName(m_dir.filePath(name + ".db"));
            if (!db.open()) return db;
            for (const char *sql : {
                     "CREATE TABLE users (id INTEGER PRIMARY KEY AUTOINCREMENT, username TEXT UNIQUE NOT NULL, password_hash TEXT NOT NULL, "
                     "salt TEXT NOT NULL, full_name TEXT NOT NULL, role TEXT NOT NULL CHECK(role IN ('admin','gerente','vendedor')), "
                     "active BOOLEAN NOT NULL DEFAULT TRUE, created_at TEXT NOT NULL)",
                     "INSERT INTO users (username, password_hash, salt, full_name, role, created_at) VALUES ('ana', 'x', 'y', 'Ana', 'vendedor', 'hoy')",
                     "CREATE TABLE sales (id INTEGER PRIMARY KEY AUTOINCREMENT, timestamp TEXT NOT NULL, user_id INTEGER NOT NULL, "
                     "seller_name TEXT NOT NULL, store_description TEXT, total_discount REAL NOT NULL DEFAULT 0, total REAL NOT NULL, "
                     "uuid TEXT, payment_method TEXT NOT NULL DEFAULT 'efectivo')",
                     "INSERT INTO sales (timestamp, user_id, seller_name, total, uuid, payment_method) VALUES ('hoy', 1, 'Ana', 9, 'a', 'tarjeta')"})
                if (!QSqlQuery(db).exec(sql)) qWarning() << "base vieja:" << sql;
            return db;
        };
        const auto value = [](const QSqlDatabase &db, const QString &sql) {
            QSqlQuery q(db);
            return q.exec(sql) && q.next() ? q.value(0) : QVariant();
        };
        {
            QSqlDatabase db = openOld("vieja");
            QCOMPARE(DatabaseManager::createSchema(db), QString());
            QVERIFY(value(db, "SELECT version FROM schema_version").toInt() >= 1);
            QCOMPARE(value(db, "SELECT card_amount FROM sales").toDouble(), 9.0); // se llena una sola vez, al crear la columna
            QCOMPARE(value(db, "SELECT full_name FROM users").toString(), QString("Ana"));
            QVERIFY(QSqlQuery(db).exec("UPDATE users SET role = 'cocinero'"));
            QVERIFY(QSqlQuery(db).exec("UPDATE sales SET card_amount = 0"));
            QCOMPARE(DatabaseManager::createSchema(db), QString()); // al volver a abrir no repite nada
            QCOMPARE(value(db, "SELECT card_amount FROM sales").toDouble(), 0.0);
            // Al actualizar, lo que ya llevaba existencias se sigue contando; lo que no, queda sin inventario.
            QVERIFY(QSqlQuery(db).exec("INSERT INTO products (barcode, title, price, stock) VALUES ('a', 'Pan', 1, 5), ('b', 'Corte', 1, -3)"));
            QVERIFY(QSqlQuery(db).exec("UPDATE schema_version SET version = 11"));
            QCOMPARE(DatabaseManager::createSchema(db), QString());
            QVERIFY(value(db, "SELECT track_stock FROM products WHERE barcode = 'a'").toBool());
            QVERIFY(!value(db, "SELECT track_stock FROM products WHERE barcode = 'b'").toBool());
            QVERIFY(QSqlQuery(db).exec("DROP INDEX table_items_session"));
            QVERIFY(QSqlQuery(db).exec("UPDATE schema_version SET version = 16"));
            QCOMPARE(DatabaseManager::createSchema(db), QString());
            QCOMPARE(value(db, "SELECT COUNT(*) FROM sqlite_master WHERE name = 'table_items_session'").toInt(), 1);

            QSqlDatabase bad = openOld("mala"); // dos ventas con el mismo uuid: no se puede crear su índice único
            QVERIFY(QSqlQuery(bad).exec("INSERT INTO sales (timestamp, user_id, seller_name, total, uuid) VALUES ('hoy', 1, 'Ana', 1, 'a')"));
            QVERIFY(!DatabaseManager::createSchema(bad).isEmpty());
            QVERIFY(!bad.tables().contains("products") && !bad.tables().contains("schema_version"));
            QCOMPARE(value(bad, "SELECT COUNT(*) FROM sales").toInt(), 2);
        }
        QSqlDatabase::removeDatabase("vieja");
        QSqlDatabase::removeDatabase("mala");
    }

    void localCopyBringsOnlyWhatChanged() {
        auto &mgr = DatabaseManager::instance();
        if (!mgr.isCentral()) QSKIP("Solo con PostgreSQL");
        Product same = product("copia1", "Igual"), changed = product("copia2", "Cambia"), gone = product("copia3", "Se va");
        same.image = changed.image = "foto";
        for (Product *p : {&same, &changed, &gone}) QVERIFY(ProductRepository::create(*p));
        mgr.sync();
        const auto cached = [&](int id, const QString &column) {
            QSqlQuery q(mgr.cache());
            return q.exec(QString("SELECT %1 FROM products WHERE id = %2").arg(column).arg(id)) && q.next() ? q.value(0) : QVariant();
        };
        QCOMPARE(cached(changed.id, "image").toByteArray(), QByteArray("foto"));
        QVERIFY(QSqlQuery(mgr.cache()).exec("UPDATE products SET title = 'marca'")); // la pierde lo que se vuelva a copiar
        Product added = product("copia2", "Nuevo"); // con el código que tenía otro
        changed.barcode = "copia4";
        changed.image = "otra";
        QVERIFY(ProductRepository::update(changed) && ProductRepository::create(added));
        QVERIFY(QSqlQuery(mgr.db()).exec(QString("DELETE FROM products WHERE id = %1").arg(gone.id)));
        mgr.sync();
        QCOMPARE(cached(same.id, "title").toString(), QString("marca")); // no se trajo otra vez
        QCOMPARE(cached(changed.id, "title").toString(), QString("Cambia"));
        QCOMPARE(cached(changed.id, "image").toByteArray(), QByteArray("otra"));
        QCOMPARE(cached(added.id, "barcode").toString(), QString("copia2"));
        QVERIFY(!cached(gone.id, "id").isValid());
        for (const Product &p : {same, changed, added}) QVERIFY(QSqlQuery(mgr.db()).exec(QString("DELETE FROM products WHERE id = %1").arg(p.id)));
        // Una venta de la que no se pueden leer sus renglones no se sube a medias: se queda aquí y se avisa.
        QVERIFY(QSqlQuery(mgr.cache()).exec("INSERT INTO sales (timestamp, user_id, seller_name, total, uuid) VALUES ('2026-01-01T10:00:00', 1, 'Ana', 9, 'rota')"));
        QVERIFY(QSqlQuery(mgr.cache()).exec("ALTER TABLE sale_items RENAME TO oculta"));
        mgr.sync();
        QVERIFY(!mgr.syncError().isEmpty());
        QCOMPARE(mgr.pendingSales(), 1);
        QSqlQuery uploaded(mgr.db());
        QVERIFY(uploaded.exec("SELECT COUNT(*) FROM sales WHERE uuid = 'rota'") && uploaded.next());
        QCOMPARE(uploaded.value(0).toInt(), 0);
        QVERIFY(QSqlQuery(mgr.cache()).exec("ALTER TABLE oculta RENAME TO sale_items") && QSqlQuery(mgr.cache()).exec("DELETE FROM sales"));
        QVERIFY(QSqlQuery(mgr.db()).exec("UPDATE products SET title = title")); // la siguiente prueba los trae otra vez, sin la marca
    }

    void sellsOfflineAndUploadsOnReconnect() {
        auto &mgr = DatabaseManager::instance();
        if (!mgr.isCentral()) QSKIP("Solo con base central");
        Customer debtor;
        debtor.name = "Debe Sin Red";
        debtor.phone = "5550002222";
        QVERIFY(CustomerRepository::save(debtor));
        const User seller = *UserRepository::findByUsername("admin");
        Product labeled = product("lotered", "Yogur");
        labeled.expiryDays = 7;
        QVERIFY(ProductRepository::create(labeled));
        StockEntry sooner, later;
        sooner.productId = later.productId = labeled.id;
        sooner.productTitle = later.productTitle = labeled.title;
        sooner.quantity = later.quantity = 5;
        sooner.expires = QDate::currentDate().addDays(2);
        later.expires = QDate::currentDate().addDays(60);
        QVERIFY(ProductRepository::moveStock({sooner, later}, "", seller) > 0);
        int laterLot = -1;
        for (const ProductLot &l : LotRepository::all()) if (l.productId == labeled.id && l.expires == later.expires) laterLot = l.id;
        QVERIFY(laterLot > 0);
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
        // Antes que la buena: una que la central rechaza (su vale no existe) y una de un usuario que ya borraron.
        Sale stuck, orphan;
        stuck.timestamp = orphan.timestamp = QDateTime::currentDateTime();
        stuck.userId = admin.id;
        orphan.userId = 999999;
        stuck.sellerName = orphan.sellerName = "Cajero borrado";
        stuck.items << SaleItem{-1, "Suelto", 1, 5, 0, ByPiece};
        orphan.items = stuck.items;
        QVERIFY(SaleRepository::create(stuck));
        QVERIFY(QSqlQuery(mgr.cache()).exec("UPDATE sales SET voucher_code = 'NOEXISTE'"));
        QVERIFY(SaleRepository::create(orphan));
        Sale s;
        s.timestamp = QDateTime::currentDateTime();
        s.userId = admin.id;
        s.sellerName = admin.fullName;
        s.items << SaleItem{before.id, before.title, 10, 0.02, 0, ByWeight};
        s.items.last().unitCost = 0.015;
        const auto byLabel = ProductRepository::findByBarcode(LotRepository::labelCode(laterLot)); // la etiqueta también sirve sin conexión
        QVERIFY(byLabel && byLabel->scannedLot == laterLot);
        s.items.prepend(SaleItem{labeled.id, labeled.title, 2, 0, 0, ByPiece});
        s.items.first().lotId = laterLot;
        s.paymentMethod = "fiado";
        s.customerId = debtor.id;
        s.creditAmount = 0.2;
        QVERIFY(SaleRepository::create(s));
        QCOMPARE(CustomerRepository::find(debtor.id)->balance, 0.2); // en la copia local
        QVERIFY(s.pending && SaleRepository::findSale(s.id)->pending); // su número aún no es el definitivo
        QCOMPARE(SaleRepository::salesSince(QDate::currentDate().startOfDay()).size(), 3); // la lista para reimprimir
        QCOMPARE(mgr.pendingSales(), 3);
        QCOMPARE(ProductRepository::findByBarcode("750111")->stock, before.stock - 10); // en la copia local
        ReturnRecord r;
        r.productId = before.id;
        r.productTitle = before.title;
        r.quantity = 1;
        r.userId = admin.id;
        r.sellerName = admin.fullName;
        r.timestamp = QDateTime::currentDateTime();
        QVERIFY(!SaleRepository::createReturn(r)); // lo demás necesita la central

        // Vuelve el servidor: la sonda reconecta sola y sube las ventas, menos la que la central rechaza.
        QVERIFY(QSqlQuery(control).exec(QString("ALTER DATABASE %1 ALLOW_CONNECTIONS true").arg(c.name)));
        QTRY_VERIFY_WITH_TIMEOUT(!mgr.isOffline() && mgr.pendingSales() == 1, 20000);
        QVERIFY(!mgr.syncError().isEmpty()); // se ve en la barra de estado y al intentar el corte
        QCOMPARE(central("SELECT COUNT(*) FROM sales").toInt(), salesBefore + 2);
        QCOMPARE(central(QString("SELECT seller_name FROM sales WHERE uuid = '%1'").arg(orphan.uuid)).toString(), QString("Cajero borrado"));
        QCOMPARE(central(QString("SELECT unit_cost FROM sale_items WHERE product_id = %1 ORDER BY id DESC LIMIT 1").arg(before.id)).toDouble(), 0.015);
        QVERIFY(QSqlQuery(mgr.cache()).exec("DELETE FROM sale_items") && QSqlQuery(mgr.cache()).exec("DELETE FROM sales"));
        QCOMPARE(central(QString("SELECT stock FROM products WHERE id = %1").arg(before.id)).toDouble(), before.stock - 10);

        QCOMPARE(central(QString("SELECT quantity FROM product_lots WHERE id = %1").arg(laterLot)).toDouble(), 3.0); // de ese lote, no del que vence antes

        // Subirla de nuevo (la app se cerró antes de borrarla de la copia) no la duplica ni descuenta dos veces.
        QVERIFY(SaleRepository::create(s));
        QCOMPARE(central("SELECT COUNT(*) FROM sales").toInt(), salesBefore + 2);
        QCOMPARE(central(QString("SELECT stock FROM products WHERE id = %1").arg(before.id)).toDouble(), before.stock - 10);
        QCOMPARE(central(QString("SELECT balance FROM customers WHERE id = %1").arg(debtor.id)).toDouble(), 0.2);
        control.close();
    }

    // Va al final: si sale bien, la base queda cerrada hasta reiniciar.
    void replacesTheStore() {
        auto &mgr = DatabaseManager::instance();
        QString saved;
        if (mgr.isCentral()) {
            QVERIFY(!mgr.replaceStore({}, &saved).isEmpty()); // la central es de todas las cajas
            return;
        }
        const auto value = [](const QString &file, const QString &sql) {
            QVariant v;
            {
                QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "revisa-tienda");
                db.setDatabaseName(file);
                QSqlQuery q(db);
                if (db.open() && q.exec(sql) && q.next()) v = q.value(0);
            }
            QSqlDatabase::removeDatabase("revisa-tienda");
            return v;
        };
        const auto run = [](const QString &file, const QString &sql) {
            bool ok = false;
            {
                QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "cambia-tienda");
                db.setDatabaseName(file);
                ok = db.open() && QSqlQuery(db).exec(sql);
            }
            QSqlDatabase::removeDatabase("cambia-tienda");
            return ok;
        };
        const QString path = m_dir.filePath("pos.db"), other = m_dir.filePath("otra.db");
        const int products = value(path, "SELECT COUNT(*) FROM products").toInt();
        QVERIFY(products > 0);

        // Lo que no es una tienda, o es de una versión más nueva, no cambia nada y la caja sigue trabajando.
        const QString text = m_dir.filePath("texto.db"), foreign = m_dir.filePath("ajena.db"), newer = m_dir.filePath("nueva.db");
        {
            QFile f(text);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(QByteArray(4096, 'x'));
        }
        QVERIFY(run(foreign, "CREATE TABLE users (id INTEGER)"));
        QCOMPARE(DatabaseManager::backup(path, newer), QString());
        QVERIFY(run(newer, "UPDATE schema_version SET version = 9999"));
        for (const QString &bad : {text, foreign, newer, m_dir.filePath("no-existe.db")}) {
            QVERIFY2(!mgr.replaceStore(bad, &saved).isEmpty(), qPrintable(bad));
            QVERIFY(!QFile::exists(path + ".nuevo"));
        }
        QVERIFY(saved.isEmpty());
        QVERIFY(UserRepository::authenticate("admin", "admin123").has_value());

        // Importar: queda la otra tienda, y la que había en la copia.
        const QString logo = m_dir.filePath("mi logo.jpg");
        QImage picture(40, 20, QImage::Format_RGB32);
        picture.fill(Qt::black);
        QVERIFY(picture.save(logo));
        QVERIFY(QSqlQuery(mgr.db()).exec("UPDATE store_config SET logo_path = '" + logo + "'"));
        QCOMPARE(DatabaseManager::backup(path, other), QString());
        QVERIFY(QFile::remove(logo)); // en otra computadora no existe
        QVERIFY(run(other, "UPDATE store_config SET store_name = 'Importada'"));
        DatabaseManager::setSecret("mercadopago/token", "de-la-anterior");
        QCOMPARE(mgr.replaceStore(other, &saved), QString());
        QCOMPARE(value(path, "SELECT store_name FROM store_config").toString(), QString("Importada"));
        QCOMPARE(value(path, "SELECT COUNT(*) FROM products").toInt(), products);
        QVERIFY(value(saved, "SELECT store_name FROM store_config").toString() != "Importada");
        QVERIFY(QFile::exists(other));
        const QString imported = value(path, "SELECT logo_path FROM store_config").toString(); // el logo viaja en el archivo
        QCOMPARE(QFileInfo(imported).path(), QFileInfo(path).path());
        QCOMPARE(QImage(imported).size(), QSize(40, 20));
        QVERIFY(!value(path, "SELECT COUNT(*) FROM store_logo").isValid()); // solo en los respaldos
        QVERIFY(DatabaseManager::secret("mercadopago/token").isEmpty()); // no se cobra en la cuenta de la otra
        QVERIFY(!StoreConfigRepository::save(StoreConfig())); // cerrada: la sesión anterior ya no escribe

        // Desde las partes del respaldo automático: queda completa.
        QVERIFY(run(path, "INSERT INTO customers (name, phone) VALUES ('Ana', '5550000000')"));
        const QString parts = m_dir.filePath("partes");
        QCOMPARE(DatabaseManager::backupParts(path, parts), QString());
        const auto part = [&parts](const QString &kind) { return parts + "/" + QDir(parts).entryList({kind + "-*.db"}, QDir::Files).value(0); };
        const int customers = value(path, "SELECT COUNT(*) FROM customers").toInt(), sales = value(path, "SELECT COUNT(*) FROM sales").toInt();
        QVERIFY(customers > 0 && sales > 0);
        QCOMPARE(value(part("ventas"), "SELECT COUNT(*) FROM products").toInt(), 0); // sin repetir las fotos
        QTest::qWait(1100);
        QVERIFY(!mgr.replaceStore(part("productos"), &saved).isEmpty()); // hay que elegir el de ventas
        const QString alone = m_dir.filePath("ventas-sola.db");
        QVERIFY(QFile::copy(part("ventas"), alone));
        QVERIFY(!mgr.replaceStore(alone, &saved).isEmpty()); // sin las otras no se importa a medias
        QCOMPARE(mgr.replaceStore(part("ventas"), &saved), QString());
        QCOMPARE(value(path, "SELECT COUNT(*) FROM products").toInt(), products);
        QCOMPARE(value(path, "SELECT COUNT(*) FROM customers").toInt(), customers);
        QCOMPARE(value(path, "SELECT COUNT(*) FROM sales").toInt(), sales);
        QCOMPARE(value(path, "SELECT store_name FROM store_config").toString(), QString("Importada"));
        QVERIFY(QFile::exists(imported));
        QVERIFY(!value(path, "SELECT COUNT(*) FROM backup_part").isValid());

        // Eliminar: una base nueva, sin usuarios (al abrir se crea el administrador).
        QTest::qWait(1100); // el nombre de la copia lleva la hora al segundo
        QCOMPARE(mgr.replaceStore({}, &saved), QString());
        QCOMPARE(value(path, "SELECT COUNT(*) FROM users").toInt(), 0);
        QCOMPARE(value(path, "SELECT COUNT(*) FROM products").toInt(), 0);
        QCOMPARE(value(saved, "SELECT store_name FROM store_config").toString(), QString("Importada"));
        QCOMPARE(value(saved, "SELECT COUNT(*) FROM store_logo").toInt(), 1);
        QVERIFY(!QFile::exists(imported));

        // Con la casilla: se van su copia y los respaldos, menos los de retención legal y las copias de otras tiendas.
        QTemporaryDir usb;
        QSettings().setValue("backup/dir", usb.path());
        const QString cuts = DatabaseManager::cutBackupDir(), backups = QFileInfo(path).path() + "/backups";
        const QStringList gone = {backups + "/pos-1.db", backups + "/cortes/pos-1.db", backups + "/automaticos/pos-1.db", cuts + "/pos-1.db", cuts + "/automaticos/ventas-1.db",
                                  backups + "/automaticos-" + QFileInfo(saved).completeBaseName().mid(4) + "/clientes-1.db"};
        const QStringList stay = {backups + "/pos-2.db", backups + "/pos-2.db.hold", backups + "/central-1.db", backups + "/tiendas/pos-1.db"};
        for (const QString &file : gone + stay) {
            QVERIFY(QDir().mkpath(QFileInfo(file).path()));
            QVERIFY(QFile(file).open(QIODevice::WriteOnly));
        }
        QCOMPARE(mgr.removeBackups(saved), QStringList(backups + "/pos-2.db"));
        QVERIFY(!QFile::exists(saved));
        for (const QString &file : gone) QVERIFY2(!QFile::exists(file), qPrintable(file));
        for (const QString &file : stay) QVERIFY2(QFile::exists(file), qPrintable(file));
        QSettings().setValue("backup/dir", usb.filePath("desconectada"));
        QVERIFY(mgr.removeBackups(saved).contains(usb.filePath("desconectada"))); // avisa que ahí siguen
        QSettings().remove("backup/dir");
    }
};

QTEST_GUILESS_MAIN(DatabaseTest)
#include "DatabaseTest.moc"
