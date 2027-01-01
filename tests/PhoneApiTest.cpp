#include <QTest>
#include "SpanishTexts.h"
#include <QTemporaryDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QImage>
#include <QSqlQuery>
#include "../src/services/include/PhoneApi.h"
#include "../src/services/include/CustomerApi.h"
#include "../src/services/include/SessionManager.h"
#include "../src/services/include/TelegramService.h"
#include "../src/database/include/DatabaseManager.h"
#include "../src/database/include/UserRepository.h"
#include "../src/database/include/ProductRepository.h"
#include "../src/database/include/RestaurantRepository.h"
#include "../src/database/include/StoreConfigRepository.h"
#include "../src/database/include/SaleRepository.h"
#include "../src/database/include/CustomerRepository.h"

// Seguridad del teléfono: nadie actúa a nombre de otro.
class PhoneApiTest : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;

    static ScannerServer::Reply call(const QString &method, const QString &path, const QString &query, const QByteArray &body = {}) {
        const QUrlQuery q(query);
        if (auto rejected = PhoneApi::guard(path, q)) return *rejected;
        return PhoneApi::handle(method, path, q, body);
    }
    static QString login(const QString &user, const QString &pass, int *status = nullptr) {
        const auto r = call("POST", "/login", "", "user=" + QUrl::toPercentEncoding(user) + "&pass=" + QUrl::toPercentEncoding(pass));
        if (status) *status = r.status;
        return QJsonDocument::fromJson(r.body).object().value("token").toString();
    }

private slots:
    // Nombres con _ * < & no deben romper el aviso (con Markdown, Telegram lo rechazaba).
    void telegramText() {
        QCOMPARE(TelegramService::toHtml("*Corte de caja*\nVendedor: ana_g <A&B>\nNotas: *x*"),
                 QString("<b>Corte de caja</b>\nVendedor: ana_g &lt;A&amp;B&gt;\nNotas: *x*"));
        QCOMPARE(TelegramService::toHtml("Prueba"), QString("Prueba"));
        QString error;
        TelegramService().sendMessage("", "1", "x", [&](const QString &e) { error = e; });
        QVERIFY(!error.isEmpty());
        QVERIFY(TelegramService::errorText(200, "{}").isEmpty());
        QVERIFY(TelegramService::errorText(400, R"({"description":"Bad Request: chat not found"})").contains("(-)"));
        // Un grupo que pasó a supergrupo: se dice el ID nuevo.
        QVERIFY(TelegramService::errorText(400, R"({"description":"Bad Request: group chat was upgraded to a supergroup chat",
                                                   "parameters":{"migrate_to_chat_id":-1001234567890}})").contains("-1001234567890"));
    }

    void initTestCase() {
        installSpanishTexts();
        QCoreApplication::setOrganizationName("OpenPOSTest");
        QCoreApplication::setApplicationName("PhoneApiTest");
        DatabaseManager::saveCentral({});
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
        User ana;
        ana.username = "ana";
        ana.fullName = "Ana";
        QVERIFY(UserRepository::create(ana, "clave+ 1"));
        Product p;
        p.barcode = "750111";
        p.trackStock = true;
        p.title = "Pan";
        p.price = 2;
        QVERIFY(ProductRepository::create(p));
        SessionManager::instance().login(*UserRepository::findByUsername("admin")); // en la computadora está el admin
    }

    void onlyTheSamePersonAsThePc() {
        QCOMPARE(call("GET", "/product", "code=750111").status, 401); // sin sesión
        QCOMPARE(call("GET", "/product", "t=inventado&code=750111").status, 401);

        const QString ana = login("ana", "clave+ 1"); // "+" y espacio en la contraseña
        QVERIFY(!ana.isEmpty());
        const auto other = call("POST", "/stock", "t=" + ana + "&code=750111&qty=5");
        QCOMPARE(other.status, 409);
        QCOMPARE(other.body.trimmed(), QByteArray("No has iniciado sesión en tu lugar de trabajo"));
        QCOMPARE(ProductRepository::stockEntries().size(), 0); // no se registró nada a nombre de nadie

        const QString admin = login("admin", "admin123");
        QCOMPARE(call("GET", "/session", "t=" + admin).status, 200);
        QCOMPARE(call("POST", "/stock", "t=" + admin + "&code=750111&qty=5").status, 200);
        QCOMPARE(ProductRepository::stockEntries().first().userName, QString("Administrador"));
        Product service = *ProductRepository::findByBarcode("750111"); // sin inventario no hay entrada que registrar
        service.trackStock = false;
        QVERIFY(ProductRepository::update(service));
        QCOMPARE(call("POST", "/stock", "t=" + admin + "&code=750111&qty=5").status, 400);
        service.trackStock = true;
        QVERIFY(ProductRepository::update(service));

        // La computadora cambia a Ana: ahora el teléfono de Ana sí, el del admin no.
        SessionManager::instance().login(*UserRepository::findByUsername("ana"));
        QCOMPARE(call("GET", "/session", "t=" + ana).status, 200);
        QCOMPARE(call("GET", "/session", "t=" + admin).status, 409);

        // Ana es vendedora: vende y devuelve, pero no suma inventario (como en la PC, donde no ve Productos).
        const auto session = call("GET", "/session", "t=" + ana);
        QCOMPARE(QJsonDocument::fromJson(session.body).object().value("canManageProducts").toBool(true), false);
        QCOMPARE(call("POST", "/stock", "t=" + ana + "&code=750111&qty=5").status, 403);
        QCOMPARE(ProductRepository::stockEntries().size(), 1);

        // Un código que no existe no se reporta como agregado.
        QCOMPARE(call("GET", "/scan", "t=" + ana + "&code=999999").status, 404);
        QCOMPARE(call("GET", "/scan", "t=" + ana + "&code=750111").status, 200);

        QCOMPARE(call("POST", "/logout", "t=" + ana).status, 200);
        QCOMPARE(call("GET", "/session", "t=" + ana).status, 401);
    }

    void messagesCarryKeyAndData() {
        // La app y la web traducen por la clave; un "%2", "&" o "+" dentro de un nombre no rompe el texto ni la cabecera.
        const auto r = ScannerServer::message(409, "TABLE_TAKEN", "%1 ya está ocupada (la atiende %2)", {"Mesa %2 & 1+1", "Luis"});
        QCOMPARE(QString::fromUtf8(r.body), QString("Mesa %2 & 1+1 ya está ocupada (la atiende Luis)"));
        QCOMPARE(r.headers, QByteArray("X-Msg: key=TABLE_TAKEN&arg=Mesa%20%252%20%26%201%2B1&arg=Luis\r\n"));
    }

    void searchSuggestsWhileTyping() {
        QCOMPARE(call("GET", "/search", "q=pa").status, 401); // sin sesión, nada
        const QString t = login("ana", "clave+ 1"); // la prueba anterior dejó a Ana en la computadora
        QVERIFY(!t.isEmpty());
        QCOMPARE(call("GET", "/search", "t=" + t + "&q=pa").status, 200);
        auto found = QJsonDocument::fromJson(call("GET", "/search", "t=" + t + "&q=pa").body).array();
        QCOMPARE(found.size(), 1);
        QCOMPARE(found[0].toObject().value("code").toString(), QString("750111"));
        QCOMPARE(found[0].toObject().value("price").toDouble(), 2.0);
        QVERIFY(QJsonDocument::fromJson(call("GET", "/search", "t=" + t + "&q=p").body).array().isEmpty()); // 1 letra: nada
        QCOMPARE(QJsonDocument::fromJson(call("GET", "/search", "t=" + t + "&q=7501").body).array().size(), 1); // por código
    }

    void editFromPhoneOnlyWithPermission() {
        const QString ana = login("ana", "clave+ 1"); // vendedora, sigue en la computadora
        QCOMPARE(call("POST", "/edit", "t=" + ana + "&code=750111", "title=Pan+dulce&price=3").status, 403);
        SessionManager::instance().login(*UserRepository::findByUsername("admin"));
        const QString admin = login("admin", "admin123");
        QCOMPARE(call("POST", "/edit", "t=" + admin + "&code=750111", "title=&price=3").status, 400);
        QCOMPARE(call("POST", "/edit", "t=" + admin + "&code=750111", "title=Pan&price=-1").status, 400);
        QCOMPARE(call("POST", "/edit", "t=" + admin + "&code=750111", "title=Pan+dulce&price=3.5&category=Panader%C3%ADa").status, 200);
        const auto p = ProductRepository::findByBarcode("750111");
        QCOMPARE(p->title, QString("Pan dulce"));
        QCOMPARE(p->category, QString("Panadería"));
        QCOMPARE(p->price, 3.5);
        QVERIFY(p->active);
        auto stale = *p; // lo que leyó el teléfono; mientras, se vende una pieza
        QVERIFY(QSqlQuery(DatabaseManager::instance().db()).exec("UPDATE products SET stock = stock - 1 WHERE barcode = '750111'"));
        stale.price = 4;
        QVERIFY(ProductRepository::updateBasics(stale) && ProductRepository::setImage(stale.id, "foto"));
        QCOMPARE(ProductRepository::findById(stale.id)->stock, p->stock - 1);
        QCOMPARE(ProductRepository::findById(stale.id)->price, 4.0);
        QCOMPARE(ProductRepository::findById(stale.id)->image, QByteArray("foto"));
        QVERIFY(ProductRepository::update(*p)); // como estaba
        const auto info = QJsonDocument::fromJson(call("GET", "/product", "t=" + admin + "&code=750111").body).object();
        QCOMPARE(info.value("category").toString(), QString("Panadería"));
        // Buscar por categoría, como en el teléfono sin PC.
        QCOMPARE(QJsonDocument::fromJson(call("GET", "/search", "t=" + admin + "&q=panader").body).array().size(), 1);
        SessionManager::instance().login(*UserRepository::findByUsername("ana")); // como la dejó la prueba anterior
    }

    // Restaurante: cada mesero desde su teléfono, aunque en la PC esté otra persona; solo pide en sus mesas.
    void waitersWorkFromTheirOwnPhones() {
        StoreConfig cfg = StoreConfigRepository::load();
        cfg.restaurant = true;
        QVERIFY(StoreConfigRepository::save(cfg));
        SessionManager::instance().login(*UserRepository::findByUsername("admin"));
        User beto;
        beto.username = "beto";
        beto.fullName = "Beto";
        QVERIFY(UserRepository::create(beto, "clave 2"));
        Product taco;
        taco.barcode = "750222";
        taco.title = "Taco";
        taco.price = 25;
        QVERIFY(ProductRepository::create(taco));
        QVERIFY(RestaurantRepository::addTable("Mesa 1", 4));
        const int id = RestaurantRepository::tables().first().id;
        const QString ana = login("ana", "clave+ 1"), betoT = login("beto", "clave 2");
        const QString mesa = QString("&id=%1").arg(id);
        const QByteArray two = R"([{"code":"750222","qty":2,"note":"sin cebolla"}])";

        QCOMPARE(call("GET", "/session", "t=" + ana).status, 200);
        QVERIFY(QJsonDocument::fromJson(call("GET", "/session", "t=" + ana).body).object().value("restaurant").toBool());
        { // Foto con transparencia (PNG): en la miniatura de la app lo transparente sale blanco, no negro.
            QImage clear(40, 40, QImage::Format_ARGB32);
            clear.fill(Qt::transparent);
            Product taco = *ProductRepository::findByBarcode("750222");
            taco.image = ProductRepository::encodeImage(clear);
            QVERIFY(ProductRepository::update(taco));
            QImage thumb;
            for (const QJsonValue &v : QJsonDocument::fromJson(call("GET", "/menu", "t=" + ana).body).array())
                if (v.toObject().value("code").toString() == "750222")
                    thumb.loadFromData(QByteArray::fromBase64(v.toObject().value("thumb").toString().toLatin1()));
            QVERIFY(!thumb.isNull());
            QVERIFY(QColor(thumb.pixel(0, 0)).lightness() > 240);
        }
        QCOMPARE(call("POST", "/stock", "t=" + ana + "&code=750111&qty=1").status, 409); // lo demás sigue atado a la PC
        QCOMPARE(call("POST", "/mesa/pedido", "t=" + ana + mesa, two).status, 409); // libre: primero se abre
        QCOMPARE(call("POST", "/mesa/abrir", "t=" + ana + mesa + "&guests=5").status, 400); // más que sillas
        QCOMPARE(call("POST", "/mesa/abrir", "t=" + ana + mesa + "&guests=3").status, 200);
        QCOMPARE(call("POST", "/mesa/abrir", "t=" + betoT + mesa + "&guests=1").status, 409);
        QCOMPARE(call("POST", "/mesa/pedido", "t=" + betoT + mesa, two).status, 403); // no es su mesa
        QCOMPARE(call("POST", "/mesa/pedido", "t=" + ana + mesa, R"([{"code":"750222","qty":0}])").status, 400);
        QCOMPARE(call("POST", "/mesa/pedido", "t=" + ana + mesa, two).status, 200);

        const auto t = RestaurantRepository::table(id);
        QCOMPARE(t->waiterName, QString("Ana"));
        QCOMPARE(t->guests, 3);
        QCOMPARE(t->total, 50.0);
        QCOMPARE(RestaurantRepository::items(t->sessionId).first().note, QString("sin cebolla"));
        QCOMPARE(call("POST", "/mesa/cuenta", "t=" + ana + mesa).status, 200);
        QCOMPARE(RestaurantRepository::table(id)->status, QString("cuenta"));
        QVERIFY(!RestaurantRepository::removeTable(id)); // ocupada
        QVERIFY(RestaurantRepository::close(t->sessionId, -1));
        QCOMPARE(RestaurantRepository::table(id)->status, QString("libre"));
        QCOMPARE(call("POST", "/mesa/pedido", "t=" + ana + mesa, two).status, 409); // ya cerrada

        // Juntar mesas: la cuenta de Mesa 2 (de Beto) y la Mesa 3 libre pasan a Mesa 1.
        QVERIFY(RestaurantRepository::addTable("Mesa 2", 2));
        QVERIFY(RestaurantRepository::addTable("Mesa 3", 2));
        int m2 = -1, m3 = -1;
        for (const DiningTable &x : RestaurantRepository::tables()) {
            if (x.name == "Mesa 2") m2 = x.id;
            if (x.name == "Mesa 3") m3 = x.id;
        }
        const QByteArray one = R"([{"code":"750222","qty":1}])";
        QCOMPARE(call("POST", "/mesa/abrir", "t=" + ana + mesa + "&guests=2").status, 200);
        QCOMPARE(call("POST", "/mesa/abrir", QString("t=%1&id=%2&guests=2").arg(betoT).arg(m2)).status, 200);
        QCOMPARE(call("POST", "/mesa/pedido", QString("t=%1&id=%2").arg(betoT).arg(m2), two).status, 200);
        QCOMPARE(call("POST", "/mesa/pedido", "t=" + ana + mesa, one).status, 200);
        QVERIFY(!RestaurantRepository::join(m3, id)); // la libre no lleva cuenta
        QVERIFY(RestaurantRepository::join(id, m2));
        QVERIFY(RestaurantRepository::join(id, m3));
        QCOMPARE(RestaurantRepository::table(id)->total, 75.0);
        QCOMPARE(RestaurantRepository::table(id)->guests, 4);
        QCOMPARE(RestaurantRepository::table(m3)->joinedToName, QString("Mesa 1"));
        QCOMPARE(call("POST", "/mesa/pedido", QString("t=%1&id=%2").arg(ana).arg(m3), one).status, 200); // va a Mesa 1
        QCOMPARE(RestaurantRepository::table(id)->total, 100.0);
        QVERIFY(RestaurantRepository::unjoin(m3)); // se separa: libre, y lo que pidió sigue en la cuenta de Mesa 1
        QCOMPARE(RestaurantRepository::table(m3)->status, QString("libre"));
        QCOMPARE(RestaurantRepository::table(id)->total, 100.0);
        QVERIFY(!RestaurantRepository::unjoin(m3));
        QVERIFY(RestaurantRepository::join(id, m3)); // y se puede volver a juntar
        QVERIFY(RestaurantRepository::unjoin(m3));

        // Cuentas separadas: se cobra una línea y la mesa sigue abierta; al cobrar lo demás se liberan las tres.
        Sale sale;
        sale.timestamp = QDateTime::currentDateTime();
        sale.userId = UserRepository::findByUsername("admin")->id;
        sale.sellerName = "Administrador";
        sale.items = {SaleItem{-1, "Taco", 1, 25}};
        QVERIFY(SaleRepository::create(sale));
        const int session = RestaurantRepository::table(id)->sessionId;
        const QVector<TableItem> items = RestaurantRepository::items(session);
        QCOMPARE(items.size(), 3);
        QVERIFY(RestaurantRepository::pay(session, {items[0].id}, sale.id));
        QCOMPARE(RestaurantRepository::table(id)->total, 50.0);
        QVERIFY(RestaurantRepository::pay(session, {items[1].id, items[2].id}, sale.id));
        for (const int t : {id, m2, m3}) QCOMPARE(RestaurantRepository::table(t)->status, QString("libre"));

        cfg.restaurant = false; // comercio: el teléfono vuelve a necesitar la sesión de la PC
        QVERIFY(StoreConfigRepository::save(cfg));
        QCOMPARE(call("GET", "/mesas", "t=" + ana).status, 409);
    }

    // Menú web: el cliente solo con la clave de su mesa; lo que pide espera al mesero; una calificación por visita.
    void customersOrderThroughTheirWaiter() {
        StoreConfig cfg = StoreConfigRepository::load();
        cfg.restaurant = true;
        QVERIFY(StoreConfigRepository::save(cfg));
        QVERIFY(RestaurantRepository::addTable("Mesa 9", 4));
        int id = -1;
        for (const DiningTable &x : RestaurantRepository::tables())
            if (x.name == "Mesa 9") id = x.id;
        const QString key = RestaurantRepository::qrKey(id);
        QCOMPARE(RestaurantRepository::qrKey(id), key); // no cambia: el QR impreso sigue sirviendo
        QVERIFY(RestaurantRepository::checkKey(id, key));
        QVERIFY(RestaurantRepository::renewQrKeys());
        QVERIFY(!RestaurantRepository::checkKey(id, key)); // el QR de antes ya no sirve
        const QString renewed = RestaurantRepository::qrKey(id);
        QVERIFY(renewed != key && RestaurantRepository::checkKey(id, renewed));
        const QString auth = QString("mesa=%1&k=%2").arg(id).arg(renewed);
        auto client = [&](const QString &method, const QString &path, const QString &extra = {}, const QByteArray &body = {}) {
            return CustomerApi::handle(method, path, QUrlQuery(auth + extra), body);
        };
        const QByteArray two = R"([{"code":"750222","qty":2,"note":"sin cebolla"}])";

        QCOMPARE(CustomerApi::handle("GET", "/api/mesa", QUrlQuery(QString("mesa=%1&k=%2").arg(id).arg(QString(key).replace(0, 1, key[0] == 'a' ? "b" : "a"))), {}).status, 403);
        QVERIFY(client("GET", "/api/menu").body.contains("Taco"));
        // Sin mesero: el pedido se guarda en la mesa (azul) aunque el cliente cierre la pestaña.
        QCOMPARE(client("POST", "/api/preorden", {}, two).status, 200);
        QVERIFY(RestaurantRepository::table(id)->waiting);
        QCOMPARE(QJsonDocument::fromJson(client("GET", "/api/mesa").body).object().value("waitingItems").toInt(), 2);
        QCOMPARE(RestaurantRepository::table(id)->pendingTotal, 50.0); // 2 tacos de $25: se ve, aún no se cobra
        QCOMPARE(client("POST", "/api/servicio", "&tipo=cuenta").status, 409);
        // El cliente quita un platillo del pedido en espera, por posición.
        QCOMPARE(client("POST", "/api/preorden", {}, R"([{"code":"750222","qty":1}])").status, 200);
        QCOMPARE(client("POST", "/api/cancelar", "&id=0&linea=7").status, 400);
        QCOMPARE(client("POST", "/api/cancelar", "&id=0&linea=1").status, 200);
        QCOMPARE(QJsonDocument::fromJson(client("GET", "/api/mesa").body).object().value("waitingItems").toInt(), 2);

        const QString ana = login("ana", "clave+ 1");
        const QString mesa = QString("&id=%1").arg(id);
        QCOMPARE(call("POST", "/mesa/abrir", "t=" + ana + mesa + "&guests=2").status, 200);
        QVERIFY(!RestaurantRepository::table(id)->waiting); // ya tiene mesero
        QCOMPARE(RestaurantRepository::table(id)->pendingRequests, 1); // el pedido en espera llegó como preorden
        QCOMPARE(RestaurantRepository::table(id)->pendingTotal, 50.0); // la preorden suma aparte...
        QCOMPARE(RestaurantRepository::table(id)->total, 0.0);         // ...y a la cuenta hasta confirmarla
        QVERIFY(RestaurantRepository::waitingOrder(id).isEmpty());
        QCOMPARE(QJsonDocument::fromJson(client("GET", "/api/mesa").body).object().value("waiter").toString(), QString("Ana"));

        QCOMPARE(client("POST", "/api/preorden", {}, R"([{"code":"750222","qty":0}])").status, 400);
        for (int i = 0; i < 2; ++i) QCOMPARE(client("POST", "/api/preorden", {}, two).status, 200);
        QCOMPARE(client("POST", "/api/preorden", {}, two).status, 429); // no llenan la pantalla del mesero
        QCOMPARE(client("POST", "/api/servicio", "&tipo=complementos&nota=salsa").status, 200);
        QCOMPARE(client("POST", "/api/servicio", "&tipo=complementos&nota=salsa").status, 200); // repetido: un solo aviso
        QCOMPARE(RestaurantRepository::table(id)->pendingRequests, 4);
        QCOMPARE(RestaurantRepository::table(id)->total, 0.0); // nada llega a cocina sin el mesero

        const QJsonArray requests = QJsonDocument::fromJson(call("GET", "/mesa", "t=" + ana + mesa).body).object().value("requests").toArray();
        QCOMPARE(requests.size(), 4);
        const QString first = QString("&req=%1").arg(requests[0].toObject().value("id").toInt());
        // El mesero quita un platillo de una preorden de 1 renglón: queda descartada; luego se repone para seguir.
        const QString second = QString("&req=%1").arg(requests[1].toObject().value("id").toInt());
        QCOMPARE(call("POST", "/mesa/quitar", "t=" + ana + mesa + second + "&linea=0&de=2").status, 409); // veía otra cosa
        QCOMPARE(call("POST", "/mesa/nota", "t=" + ana + mesa + second + "&linea=0&de=1&nota=" + QString(101, 'a')).status, 400);
        QCOMPARE(call("POST", "/mesa/nota", "t=" + ana + mesa + second + "&linea=0&de=1&nota=bien%20dorado").status, 200);
        QCOMPARE(RestaurantRepository::request(RestaurantRepository::table(id)->sessionId, requests[1].toObject().value("id").toInt())->lines[0].note,
                 QString("bien dorado"));
        QCOMPARE(call("POST", "/mesa/quitar", "t=" + ana + mesa + second + "&linea=0&de=1").status, 200);
        QCOMPARE(call("POST", "/mesa/quitar", "t=" + ana + mesa + second + "&linea=0&de=1").status, 404);
        QCOMPARE(RestaurantRepository::table(id)->pendingRequests, 3);
        QCOMPARE(client("POST", "/api/preorden", {}, two).status, 200);
        const QJsonArray again = QJsonDocument::fromJson(call("GET", "/mesa", "t=" + ana + mesa).body).object().value("requests").toArray();
        QCOMPARE(again.size(), 4);
        QCOMPARE(call("POST", "/mesa/atender", "t=" + ana + mesa + first + "&ok=1").status, 200);
        QCOMPARE(call("POST", "/mesa/atender", "t=" + ana + mesa + first + "&ok=1").status, 404); // no se manda dos veces
        { // otra caja la confirmó justo antes, o falla el guardado: todo o nada
            const int session = RestaurantRepository::table(id)->sessionId, handled = requests[0].toObject().value("id").toInt();
            const int waiting = again[1].toObject().value("id").toInt();
            QVector<TableItem> lines = RestaurantRepository::request(session, waiting)->lines;
            QVERIFY(!RestaurantRepository::addItems(session, lines, handled, 1));
            lines.last().productId = 999999;
            QVERIFY(!RestaurantRepository::addItems(session, lines, waiting, 1));
            QVERIFY(RestaurantRepository::request(session, waiting).has_value()); // sigue por atender
        }
        QCOMPARE(RestaurantRepository::table(id)->total, 50.0);
        QCOMPARE(RestaurantRepository::items(RestaurantRepository::table(id)->sessionId).first().note, QString("sin cebolla"));
        { // se dejó de vender uno de la preorden: no se confirma a medias
            Product off;
            off.barcode = "750333";
            off.title = "Pozole";
            off.price = 80;
            QVERIFY(ProductRepository::create(off));
            const int session = RestaurantRepository::table(id)->sessionId;
            const double before = RestaurantRepository::table(id)->total;
            const QString req = QString("&req=%1").arg(again[1].toObject().value("id").toInt());
            QVERIFY(RestaurantRepository::setPreorder(session, again[1].toObject().value("id").toInt(),
                                                      QJsonDocument::fromJson(R"([{"code":"750222","qty":1},{"code":"750333","qty":1}])").array()));
            auto sold = ProductRepository::findByBarcode("750333");
            sold->active = false;
            QVERIFY(ProductRepository::update(*sold));
            QCOMPARE(call("POST", "/mesa/atender", "t=" + ana + mesa + req + "&ok=1").status, 409);
            QCOMPARE(RestaurantRepository::table(id)->total, before);
            QVERIFY(RestaurantRepository::setPreorder(session, again[1].toObject().value("id").toInt(), QJsonDocument::fromJson(two).array()));
        }
        { // cuentas separadas por teléfono: el nombre viaja con cada platillo hasta la cuenta
            QVector<TableItem> mine;
            QVERIFY(RestaurantRepository::parseOrder(QJsonDocument::fromJson(R"([{"code":"750222","qty":1,"diner":")" + QByteArray(21, 'a') + R"("}])").array(), &mine).has_value());
            QVERIFY(!RestaurantRepository::parseOrder(QJsonDocument::fromJson(R"([{"code":"750222","qty":1,"diner":"  Luis  "}])").array(), &mine).has_value());
            const int session = RestaurantRepository::table(id)->sessionId;
            QVERIFY(RestaurantRepository::addItems(session, mine));
            QVector<TableItem> all = RestaurantRepository::items(session);
            QCOMPARE(all.last().diner, QString("Luis"));
            QVERIFY(all.first().diner.isEmpty()); // sin nombre: lo pidió el mesero o un teléfono viejo
            QVERIFY(!RestaurantRepository::anyPaid(session)); // aún se puede pagar todo junto
            QVERIFY(RestaurantRepository::setCustomer(session, 7, "Luis"));
            QCOMPARE(RestaurantRepository::table(id)->customerDiner, QString("Luis"));
            QCOMPARE(client("POST", "/api/nombre", "&de=Luis&a=" + QString(21, 'b')).status, 400);
            QCOMPARE(client("POST", "/api/nombre", "&de=Luis&a=Luis%20M").status, 200); // cambió su nombre: lo anterior lo sigue
            QCOMPARE(RestaurantRepository::items(session).last().diner, QString("Luis M"));
            QVERIFY(RestaurantRepository::items(session).first().diner.isEmpty()); // lo de otros no se toca
            QCOMPARE(RestaurantRepository::table(id)->customerDiner, QString("Luis M"));
            all = RestaurantRepository::items(session);
            QVERIFY(RestaurantRepository::setCustomer(session, -1)); // deja la mesa como estaba para lo que sigue
            QVERIFY(RestaurantRepository::pay(session, {all.last().id}, -1)); // se cobra aparte
            QVERIFY(RestaurantRepository::anyPaid(session)); // ya es cuenta separada
        }
        for (int i = 1; i < 4; ++i)
            QCOMPARE(call("POST", "/mesa/atender", QString("t=%1%2&req=%3&ok=0").arg(ana, mesa).arg(again[i].toObject().value("id").toInt())).status, 200);
        QCOMPARE(RestaurantRepository::table(id)->pendingRequests, 0);
        QCOMPARE(RestaurantRepository::table(id)->total, 50.0);

        // Preorden con mesero: el cliente quita un renglón y luego la cancela completa.
        QCOMPARE(client("POST", "/api/preorden", {}, R"([{"code":"750222","qty":1},{"code":"750222","qty":3,"note":"para llevar"}])").status, 200);
        auto preorders = [&] { return QJsonDocument::fromJson(client("GET", "/api/mesa").body).object().value("preorders").toArray(); };
        const QString req = QString("&id=%1").arg(preorders()[0].toObject().value("id").toInt());
        QCOMPARE(client("POST", "/api/cancelar", req + "&linea=0&de=3").status, 409); // lo vio con otros renglones
        const int before = RestaurantRepository::table(id)->requestsVersion;
        QCOMPARE(client("POST", "/api/cancelar", req + "&linea=0&de=2").status, 200);
        QVERIFY(RestaurantRepository::table(id)->requestsVersion != before); // la app del mesero se entera
        QCOMPARE(preorders()[0].toObject().value("lines").toArray().size(), 1);
        QCOMPARE(preorders()[0].toObject().value("lines").toArray()[0].toObject().value("note").toString(), QString("para llevar"));
        QCOMPARE(client("POST", "/api/cancelar", req).status, 200);
        QCOMPARE(RestaurantRepository::table(id)->pendingRequests, 0);
        QCOMPARE(client("POST", "/api/cancelar", req).status, 409); // ya no está
        QCOMPARE(RestaurantRepository::table(id)->total, 50.0);   // nada llegó a cocina

        QCOMPARE(client("POST", "/api/servicio", "&tipo=cuenta").status, 200);
        QCOMPARE(RestaurantRepository::table(id)->status, QString("cuenta"));
        QCOMPARE(client("POST", "/api/calificar", {}, R"({"stars":6})").status, 400);
        QCOMPARE(client("POST", "/api/calificar", {}, QJsonDocument(QJsonObject{{"stars", 5}, {"comment", QString(255, 'a')}}).toJson()).status, 400);
        // Ya cobrada: solo el navegador que guardó el código de la visita puede calificar, durante el tiempo de gracia.
        const int session = RestaurantRepository::table(id)->sessionId;
        const QString visit = QJsonDocument::fromJson(client("GET", "/api/mesa").body).object().value("visitKey").toString();
        QCOMPARE(visit.size(), 24);
        QVERIFY(RestaurantRepository::close(session, -1));
        const QString v = "&v=" + visit;
        auto mesaJson = [&](const QString &extra) { return QJsonDocument::fromJson(client("GET", "/api/mesa", extra).body).object(); };
        QVERIFY(mesaJson({}).value("visitKey").toString().isEmpty()); // cerrada: no se reparte a quien llega
        QVERIFY(mesaJson({}).value("rateWaiter").toString().isEmpty()); // sin código: el siguiente en la mesa no la ve
        QCOMPARE(client("POST", "/api/calificar", "&v=" + QString(24, '0'), R"({"stars":1})").status, 409);
        QCOMPARE(mesaJson(v).value("rateWaiter").toString(), QString("Ana"));
        QCOMPARE(client("POST", "/api/calificar", v, R"({"stars":5,"comment":"Muy amable"})").status, 200);
        QCOMPARE(client("POST", "/api/calificar", v, R"({"stars":1})").status, 409);
        QVERIFY(mesaJson(v).value("rated").toBool());
        QSqlQuery old(DatabaseManager::instance().db()); // la cuenta se pidió hace más de 15 min: ya no
        QVERIFY(old.exec(QString("UPDATE table_sessions SET bill_at = '2000-01-01T00:00:00' WHERE id = %1").arg(session)));
        QVERIFY(mesaJson(v).value("rateWaiter").toString().isEmpty());
        QCOMPARE(client("POST", "/api/calificar", v, R"({"stars":4})").status, 409);

        // 3D y juegos: solo si el admin los activa.
        const int taco = ProductRepository::findByBarcode("750222")->id;
        QVERIFY(ProductRepository::setModel(taco, "glTF-modelo-de-prueba"));
        auto tacoHasModel = [&] {
            for (const QJsonValue &v : QJsonDocument::fromJson(client("GET", "/api/menu").body).array())
                if (v.toObject().value("code").toString() == "750222") return v.toObject().value("model").toBool();
            return false;
        };
        QVERIFY(!tacoHasModel());
        QCOMPARE(CustomerApi::handle("GET", "/modelo", QUrlQuery("code=750222"), {}).status, 404);
        cfg.menu3d = true;
        cfg.gameGuess = true;
        QVERIFY(StoreConfigRepository::save(cfg));
        QVERIFY(tacoHasModel());
        const auto glb = CustomerApi::handle("GET", "/modelo", QUrlQuery("code=750222"), {});
        QCOMPARE(glb.status, 200);
        QCOMPARE(glb.body, QByteArray("glTF-modelo-de-prueba"));
        const QJsonObject games = QJsonDocument::fromJson(client("GET", "/api/mesa").body).object().value("games").toObject();
        QVERIFY(games.value("guess").toBool() && !games.value("truth").toBool());
        QVERIFY(ProductRepository::setModel(taco, {}));
        QVERIFY(!tacoHasModel());

        // Verdad o reto: frases del dueño o gerente; vacío = las de fábrica; solo con el juego activado.
        cfg.gameTruth = true;
        QVERIFY(StoreConfigRepository::save(cfg));
        QVERIFY(!RestaurantRepository::savePrompt(-1, "otro", "x").isEmpty());
        QVERIFY(!RestaurantRepository::savePrompt(-1, "verdad", "   ").isEmpty());
        QVERIFY(!RestaurantRepository::savePrompt(-1, "verdad", QString(201, 'a')).isEmpty());
        QVERIFY(RestaurantRepository::savePrompt(-1, "verdad", "  ¿Tu   comida favorita? ").isEmpty());
        QVERIFY(RestaurantRepository::savePrompt(-1, "reto", "Canta").isEmpty());
        auto retos = [&] { return QJsonDocument::fromJson(client("GET", "/api/retos").body).object(); };
        QCOMPARE(retos().value("verdad").toArray(), QJsonArray({"¿Tu comida favorita?"}));
        QCOMPARE(retos().value("reto").toArray(), QJsonArray({"Canta"}));
        const int canta = RestaurantRepository::prompts().first().id; // por tipo: "reto" va antes que "verdad"
        QVERIFY(RestaurantRepository::savePrompt(canta, "reto", "Canta el coro").isEmpty());
        QCOMPARE(retos().value("reto").toArray(), QJsonArray({"Canta el coro"}));
        for (int i = 1; i < RestaurantRepository::MaxPrompts; ++i) QVERIFY(RestaurantRepository::savePrompt(-1, "reto", "r").isEmpty());
        QVERIFY(!RestaurantRepository::savePrompt(-1, "reto", "uno de más").isEmpty());
        QVERIFY(RestaurantRepository::savePrompt(-1, "verdad", "otra").isEmpty()); // el máximo es por tipo
        cfg.gameTruth = false;
        QVERIFY(StoreConfigRepository::save(cfg));
        QCOMPARE(retos().value("verdad").toArray().size(), 0); // juego apagado: no se entregan
        for (const GamePrompt &p : RestaurantRepository::prompts()) QVERIFY(RestaurantRepository::removePrompt(p.id, SessionManager::instance().currentUser()));

        // Diseño del menú: llega a la página; uno desconocido se guarda como el predeterminado.
        QCOMPARE(QJsonDocument::fromJson(client("GET", "/api/mesa").body).object().value("design").toString(), QString("clasico"));
        cfg.menuDesign = "barra";
        QVERIFY(StoreConfigRepository::save(cfg));
        QCOMPARE(QJsonDocument::fromJson(client("GET", "/api/mesa").body).object().value("design").toString(), QString("barra"));
        cfg.menuDesign = "<script>";
        QVERIFY(StoreConfigRepository::save(cfg));
        QCOMPARE(StoreConfigRepository::load().menuDesign, QString("clasico"));

        // El restaurante puede apagar el menú: ni un QR ya impreso contesta. Viene encendido.
        QVERIFY(StoreConfigRepository::load().tableMenu);
        cfg.tableMenu = false;
        QVERIFY(StoreConfigRepository::save(cfg));
        QCOMPARE(client("GET", "/api/mesa").status, 404);
        QCOMPARE(client("GET", "/api/menu").status, 404);
        cfg.tableMenu = true;
        QVERIFY(StoreConfigRepository::save(cfg));
        QCOMPARE(client("GET", "/api/mesa").status, 200);

        // Personajes con foto del juego: nombre de 1 a 30 letras, foto al crearlo, máximo del tablero.
        QVERIFY(!RestaurantRepository::saveCharacter(-1, "  ", "foto").isEmpty());
        QVERIFY(!RestaurantRepository::saveCharacter(-1, QString(31, 'a'), "foto").isEmpty());
        QVERIFY(!RestaurantRepository::saveCharacter(-1, "Sin foto", {}).isEmpty());
        QVERIFY(RestaurantRepository::saveCharacter(-1, "  Don   Chema ", "foto-1").isEmpty());
        const int chema = RestaurantRepository::characters().first().id;
        QCOMPARE(RestaurantRepository::characters().first().name, QString("Don Chema"));
        QVERIFY(RestaurantRepository::saveCharacter(chema, "Chema", {}).isEmpty()); // editar el nombre deja la foto
        QCOMPARE(RestaurantRepository::characterPhoto(chema), QByteArray("foto-1"));
        const QJsonArray cast = QJsonDocument::fromJson(client("GET", "/api/personajes").body).array();
        QCOMPARE(cast.size(), 1);
        QCOMPARE(cast[0].toObject().value("name").toString(), QString("Chema"));
        QCOMPARE(CustomerApi::handle("GET", "/personaje-foto", QUrlQuery(QString("id=%1").arg(chema)), {}).body, QByteArray("foto-1"));
        for (int i = 1; i < RestaurantRepository::MaxCharacters; ++i)
            QVERIFY(RestaurantRepository::saveCharacter(-1, QString("P%1").arg(i), "f").isEmpty());
        QVERIFY(!RestaurantRepository::saveCharacter(-1, "Uno de más", "f").isEmpty());
        for (const GameCharacter &g : RestaurantRepository::characters()) QVERIFY(RestaurantRepository::removeCharacter(g.id, SessionManager::instance().currentUser()));
        QVERIFY(RestaurantRepository::characters().isEmpty()); // sin ninguno: vuelven los dibujados
        cfg.gameGuess = false;
        QVERIFY(StoreConfigRepository::save(cfg));
        QVERIFY(RestaurantRepository::saveCharacter(-1, "Oculto", "f").isEmpty());
        QCOMPARE(QJsonDocument::fromJson(client("GET", "/api/personajes").body).array().size(), 0); // juego apagado
        QVERIFY(RestaurantRepository::removeCharacter(RestaurantRepository::characters().first().id, SessionManager::instance().currentUser()));

        cfg.restaurant = false;
        QVERIFY(StoreConfigRepository::save(cfg));
        QCOMPARE(client("GET", "/api/menu").status, 404); // comercio: no hay menú web

        // Comercio con menú digital: sin mesa, solo consulta y solo las categorías elegidas.
        const auto browse = [](const QString &path, const QString &query = {}) { return CustomerApi::handle("GET", path, QUrlQuery(query), {}); };
        QCOMPARE(browse("/api/menu").status, 404); // apagado
        Product latte, bag, cookies;
        latte.barcode = "750901"; latte.title = "Latte"; latte.category = "Café, té"; latte.price = 45; latte.image = "foto-latte";
        bag.barcode = "750902"; bag.title = "Bolsa"; bag.category = "Varios"; bag.price = 2; bag.image = "foto-bolsa";
        cookies.barcode = "750903"; cookies.title = "Galletas"; cookies.category = "Café, té"; cookies.price = 0.12; cookies.soldByWeight = ByWeight;
        QVERIFY(ProductRepository::create(latte) && ProductRepository::create(bag) && ProductRepository::create(cookies));
        cfg.menuCategories = cfg.prepCategories = QStringList{"Café, té"}; // con coma: no debe partirse
        QVERIFY(StoreConfigRepository::save(cfg));
        QCOMPARE(StoreConfigRepository::load().menuCategories, cfg.menuCategories);
        const QJsonArray menu = QJsonDocument::fromJson(browse("/api/menu").body).array();
        QCOMPARE(menu.size(), 2); // sin la bolsa
        for (const QJsonValue &v : menu)
            if (v.toObject().value("title") == "Galletas") QCOMPARE(v.toObject().value("price").toDouble(), 120.0); // por kilo
        QCOMPARE(browse("/api/local").status, 200);
        QCOMPARE(browse("/img", "code=750901").status, 200);
        QCOMPARE(browse("/img", "code=750902").status, 404); // fuera del menú: tampoco su foto
        QCOMPARE(CustomerApi::handle("POST", "/api/preorden", QUrlQuery(), two).status, 404); // no se pide desde el teléfono
        QCOMPARE(client("GET", "/api/menu").status, 404); // el QR de una mesa ya no sirve
        // Lo que hace falta para reimprimir la comanda de barra se guarda con la venta.
        Sale coffee;
        coffee.timestamp = QDateTime::currentDateTime();
        coffee.userId = UserRepository::findByUsername("admin")->id;
        coffee.sellerName = "Administrador";
        coffee.orderName = "Ana";
        coffee.takeaway = true;
        coffee.delivery = {"Av. Hidalgo 123", "55 1234 5678", "19.4326,-99.1332"};
        coffee.items = {SaleItem{latte.id, "Latte", 1, 45}, SaleItem{bag.id, "Bolsa", 1, 2}};
        coffee.items[0].note = "leche de almendra";
        QVERIFY(SaleRepository::create(coffee));
        const auto found = SaleRepository::findSale(coffee.id);
        QCOMPARE(found->orderName, QString("Ana"));
        QVERIFY(found->takeaway);
        QCOMPARE(found->delivery.address, coffee.delivery.address);
        QCOMPARE(found->delivery.phone, coffee.delivery.phone);
        QCOMPARE(found->delivery.coords, coffee.delivery.coords);
        QCOMPARE(found->items[0].note, QString("leche de almendra"));
        QCOMPARE(found->items[0].category, QString("Café, té"));
        QVERIFY(found->items[1].note.isEmpty());
        for (const Sale &s : SaleRepository::salesSince(coffee.timestamp.addSecs(-60)))
            if (s.id == coffee.id) QCOMPARE(s.items[0].note, QString("leche de almendra")); // de aquí la toma la ventana F9

        QVERIFY(ProductRepository::renameCategory("Café, té", "Cafetería")); // el menú sigue a la categoría renombrada
        QCOMPARE(StoreConfigRepository::load().menuCategories, QStringList{"Cafetería"});
        QCOMPARE(StoreConfigRepository::load().prepCategories, QStringList{"Cafetería"}); // y la comanda de barra
        QVERIFY(ProductRepository::renameCategory("Cafetería", QString()));
        QVERIFY(StoreConfigRepository::load().menuCategories.isEmpty());
    }

    // Una sola calificación de 5 no le gana a muchas de 4.8 con el mismo trabajo.
    // Cliente frecuente sin mesero: solo llega a la cuenta si ese teléfono dejó pedido y el mesero lo confirma.
    void customerRegistersBeforeWaiter() {
        StoreConfig cfg = StoreConfigRepository::load();
        cfg.restaurant = true;
        QVERIFY(StoreConfigRepository::save(cfg));
        QVERIFY(RestaurantRepository::addTable("Mesa 11", 4));
        int id = -1;
        for (const DiningTable &x : RestaurantRepository::tables())
            if (x.name == "Mesa 11") id = x.id;
        const QString auth = QString("mesa=%1&k=%2").arg(id).arg(RestaurantRepository::qrKey(id));
        auto client = [&](const QString &method, const QString &path, const QString &extra = {}, const QByteArray &body = {}) {
            return CustomerApi::handle(method, path, QUrlQuery(auth + extra), body);
        };
        auto mesa = [&] { return QJsonDocument::fromJson(client("GET", "/api/mesa").body).object(); };
        Customer luis;
        luis.number = "9001";
        luis.name = "Luis Pérez";
        luis.phone = "5512345678";
        QVERIFY(CustomerRepository::save(luis));
        const QString ana = login("ana", "clave+ 1");
        const QString waiter = QString("t=%1&id=%2").arg(ana).arg(id);

        QCOMPARE(client("POST", "/api/cliente", "&numero=9001&tel=0000&diner=Lu").status, 404);
        QVERIFY(client("POST", "/api/cliente", "&numero=9001&tel=5678&diner=Lu").headers.contains("CUSTOMER_REGISTERED_PENDING"));
        QCOMPARE(mesa().value("customer").toString(), QString()); // aún no está en ninguna cuenta
        QCOMPARE(mesa().value("customerPending").toString(), QString("Luis"));
        QCOMPARE(client("POST", "/api/nombre", "&de=Lu&a=Luis").status, 200); // cambia su nombre: el registro lo sigue
        QCOMPARE(RestaurantRepository::table(id)->customerDiner, QString("Luis"));

        // Registro suelto (sin pedido de ese teléfono): no pasa a la visita del siguiente grupo.
        QCOMPARE(call("POST", "/mesa/abrir", waiter + "&guests=2").status, 200);
        QCOMPARE(RestaurantRepository::table(id)->customerId, -1);
        QCOMPARE(RestaurantRepository::table(id)->pendingRequests, 0);
        QVERIFY(RestaurantRepository::close(RestaurantRepository::table(id)->sessionId, -1));
        QCOMPARE(mesa().value("customerPending").toString(), QString()); // se borró al abrir la mesa

        // Con pedido suyo: le llega al mesero, que lo confirma; hasta entonces no hay descuento.
        QCOMPARE(client("POST", "/api/cliente", "&numero=9001&tel=5678&diner=Luis").status, 200);
        QCOMPARE(client("POST", "/api/preorden", {}, R"([{"code":"750222","qty":1,"diner":"Luis"}])").status, 200);
        QCOMPARE(call("POST", "/mesa/abrir", waiter + "&guests=2").status, 200);
        QCOMPARE(RestaurantRepository::table(id)->customerId, -1);
        QCOMPARE(mesa().value("customerPending").toString(), QString("Luis"));
        int request = -1;
        for (const QJsonValue &r : QJsonDocument::fromJson(call("GET", "/mesa", waiter).body).object().value("requests").toArray())
            if (r.toObject().value("kind") == "cliente") {
                request = r.toObject().value("id").toInt();
                QCOMPARE(r.toObject().value("note").toString(), QString("Luis Pérez (9001)"));
            }
        QCOMPARE(request, 0); // el cliente por confirmar no es un renglón de table_requests: id 0
        QCOMPARE(client("POST", "/api/nombre", "&de=Luis&a=Luis%20P").status, 200);
        QVERIFY(call("POST", "/mesa/atender", waiter + QString("&req=%1&ok=1").arg(request)).headers.contains("CUSTOMER_CONFIRMED"));
        QCOMPARE(RestaurantRepository::table(id)->customerId, luis.id);
        QCOMPARE(RestaurantRepository::table(id)->customerDiner, QString("Luis P"));
        QCOMPARE(mesa().value("customer").toString(), QString("Luis"));
        QCOMPARE(mesa().value("customerPending").toString(), QString());

        // Adivinar el teléfono: al quinto fallo ni el correcto entra, aunque haya acertado en medio; otra mesa sigue igual.
        QVERIFY(RestaurantRepository::addTable("Mesa 12", 4));
        auto identify = [](const QString &name, const QString &tel) {
            for (const DiningTable &x : RestaurantRepository::tables())
                if (x.name == name)
                    return CustomerApi::handle("POST", "/api/cliente", QUrlQuery(QString("mesa=%1&k=%2&numero=9001&tel=%3&diner=Lu")
                                               .arg(x.id).arg(RestaurantRepository::qrKey(x.id), tel)), {}).status;
            return -1;
        };
        for (int i = 0; i < 4; ++i) QCOMPARE(identify("Mesa 12", "0000"), 404);
        QCOMPARE(identify("Mesa 12", "5678"), 200);
        QCOMPARE(identify("Mesa 12", "0000"), 404);
        QCOMPARE(identify("Mesa 12", "5678"), 429);
        QCOMPARE(identify("Mesa 11", "5678"), 200);
    }

    void waiterScoreIsFair() {
        WaiterStat one, many, idle;
        one.name = "Una";
        one.tables = 10, one.guests = 30, one.ratings = 1, one.avgStars = 5;
        many.name = "Muchas";
        many.tables = 10, many.guests = 30, many.ratings = 50, many.avgStars = 4.8;
        idle.name = "Nada";
        QVector<WaiterStat> ws{one, idle, many};
        RestaurantRepository::scoreWaiters(ws);
        QCOMPARE(ws[0].name, QString("Muchas"));
        QCOMPARE(ws[2].name, QString("Nada"));
        QVERIFY(ws[0].score <= 100 && ws[2].score >= 0);
        QVector<WaiterStat> none{idle}; // nadie atendió: no divide entre cero
        RestaurantRepository::scoreWaiters(none);
        QCOMPARE(none[0].score, 100 * 0.5 * 3 / 5);
    }

    // Lo que dejaron las pruebas de arriba, hoy: Ana atendió más y tiene la única calificación.
    void restaurantStats() {
        const QDate today = QDate::currentDate();
        QCOMPARE(RestaurantRepository::topDishes(today, today).first().title, QString("Taco"));
        const QVector<WaiterStat> waiters = RestaurantRepository::waiterStats(today, today);
        QCOMPARE(waiters.first().name, QString("Ana"));
        QCOMPARE(waiters.first().ratings, 1);
        QCOMPARE(waiters.first().avgStars, 5.0);
        QCOMPARE(RestaurantRepository::ratings(today, today).first().comment, QString("Muy amable"));
        int mesa1 = 0;
        for (const TableUsage &u : RestaurantRepository::tableUsage(today, today))
            if (u.name == "Mesa 1") mesa1 = u.visits;
        QCOMPARE(mesa1, 2); // la primera visita, y la segunda en la que se le juntaron Mesa 2 y Mesa 3
        QVERIFY(RestaurantRepository::topDishes(today.addDays(-10), today.addDays(-1)).isEmpty()); // otro periodo: nada
    }

    void cookSeesOrdersAndMarksThemDone() {
        StoreConfig cfg = StoreConfigRepository::load();
        cfg.restaurant = false;
        QVERIFY(StoreConfigRepository::save(cfg));
        User chef;
        chef.username = "chef";
        chef.fullName = "Chef";
        chef.role = Role::Cocinero;
        QVERIFY(UserRepository::create(chef, "cocina 1"));
        int status = 0;
        login("chef", "cocina 1", &status);
        QCOMPARE(status, 403); // en un comercio no hay cocina
        cfg.restaurant = true;
        QVERIFY(StoreConfigRepository::save(cfg));
        const QString cook = login("chef", "cocina 1"), ana = login("ana", "clave+ 1");
        QVERIFY(QJsonDocument::fromJson(call("GET", "/session", "t=" + cook).body).object().value("cook").toBool());

        QVERIFY(RestaurantRepository::addTable("Cocina 1", 4));
        int id = -1;
        for (const DiningTable &t : RestaurantRepository::tables()) if (t.name == "Cocina 1") id = t.id;
        const QString mesa = QString("&id=%1").arg(id);
        QCOMPARE(call("GET", "/cocina", "t=" + cook + mesa).status, 409); // libre: nada que cocinar
        QCOMPARE(call("POST", "/mesa/abrir", "t=" + cook + mesa + "&guests=2").status, 403); // el cocinero no atiende mesas
        QCOMPARE(call("POST", "/mesa/abrir", "t=" + ana + mesa + "&guests=2").status, 200);
        QCOMPARE(call("POST", "/mesa/pedido", "t=" + ana + mesa, R"([{"code":"750111","qty":2,"note":"tostado"},{"code":"750111","qty":1}])").status, 200);
        QCOMPARE(RestaurantRepository::table(id)->kitchenPending, 2);

        const QJsonArray items = QJsonDocument::fromJson(call("GET", "/cocina", "t=" + cook + mesa).body).object().value("items").toArray();
        QCOMPARE(items.size(), 2);
        QCOMPARE(items[0].toObject().value("note").toString(), QString("tostado"));
        const QString first = QString("&item=%1").arg(items[0].toObject().value("id").toInt());
        QCOMPARE(call("POST", "/cocina/listo", "t=" + ana + mesa + first).status, 403); // el mesero no marca cocina
        QCOMPARE(call("POST", "/cocina/listo", "t=" + cook + mesa + first).status, 200);
        QCOMPARE(call("POST", "/cocina/listo", "t=" + cook + mesa + first).status, 409); // ya estaba listo
        QCOMPARE(call("POST", "/cocina/listo", "t=" + cook + mesa + "&item=999999").status, 409);
        QCOMPARE(RestaurantRepository::table(id)->kitchenPending, 1);
        // Lo listo se queda en el ticket del cocinero, marcado.
        QVERIFY(QJsonDocument::fromJson(call("GET", "/cocina", "t=" + cook + mesa).body).object().value("items").toArray()[0].toObject().value("done").toBool());
    }

    // Sin ventas, mesas ni cocina no entra a las mesas; y al cambiar su contraseña, su teléfono sale.
    void tablesNeedPermissionAndPasswordChangeLogsOut() {
        QSqlQuery q(DatabaseManager::instance().db());
        QVERIFY(q.exec("INSERT INTO roles (name, permissions) VALUES ('Almacén', 'cliente.editar') RETURNING id") && q.next());
        User luz;
        luz.username = "luz";
        luz.fullName = "Luz";
        luz.roleId = q.value(0).toInt();
        q.finish();
        QVERIFY(UserRepository::create(luz, "clave 3"));
        const QString t = login("luz", "clave 3");
        QCOMPARE(call("GET", "/session", "t=" + t).status, 200);
        for (const char *path : {"/mesas", "/menu", "/mesa", "/cocina"}) QCOMPARE(call("GET", path, "t=" + t).status, 403);
        QCOMPARE(call("POST", "/mesa/abrir", "t=" + t + "&id=1&guests=1").status, 403);

        QVERIFY(UserRepository::changePassword(UserRepository::findByUsername("luz")->id, "clave 4"));
        QCOMPARE(call("GET", "/session", "t=" + t).status, 401);
        QCOMPARE(call("GET", "/session", "t=" + login("luz", "clave 4")).status, 200);
    }

    void locksAfterFiveWrongPasswords() {
        int status = 0;
        for (int i = 0; i < 5; ++i) {
            if (i == 4) QVERIFY(!login("ana", "clave+ 1").isEmpty()); // entrar con la propia no borra los fallos
            login("admin", "mala", &status);
            QCOMPARE(status, 401);
        }
        QVERIFY(login("admin", "admin123", &status).isEmpty()); // aun con la buena: bloqueado 30 s
        QCOMPARE(status, 429);
    }

    void cleanupTestCase() { DatabaseManager::saveCentral({}); }
};

QTEST_GUILESS_MAIN(PhoneApiTest)
#include "PhoneApiTest.moc"
