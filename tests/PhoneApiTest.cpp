#include <QTest>
#include <QTemporaryDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include "../src/services/include/PhoneApi.h"
#include "../src/services/include/SessionManager.h"
#include "../src/database/include/DatabaseManager.h"
#include "../src/database/include/UserRepository.h"
#include "../src/database/include/ProductRepository.h"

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
    void initTestCase() {
        QCoreApplication::setOrganizationName("OpenPOSTest");
        QCoreApplication::setApplicationName("PhoneApiTest");
        DatabaseManager::saveCentral({});
        QVERIFY(DatabaseManager::instance().open(m_dir.filePath("pos.db")));
        User ana;
        ana.username = "ana";
        ana.fullName = "Ana";
        QVERIFY(UserRepository::create(ana, "clave+ 1"));
        Product p;
        p.barcode = "750111";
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
        const auto info = QJsonDocument::fromJson(call("GET", "/product", "t=" + admin + "&code=750111").body).object();
        QCOMPARE(info.value("category").toString(), QString("Panadería"));
        // Buscar por categoría, como en el teléfono sin PC.
        QCOMPARE(QJsonDocument::fromJson(call("GET", "/search", "t=" + admin + "&q=panader").body).array().size(), 1);
        SessionManager::instance().login(*UserRepository::findByUsername("ana")); // como la dejó la prueba anterior
    }

    void locksAfterFiveWrongPasswords() {
        int status = 0;
        for (int i = 0; i < 5; ++i) {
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
