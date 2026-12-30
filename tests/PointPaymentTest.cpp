#include <QTest>
#include "SpanishTexts.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include "../src/services/include/PointPayment.h"

// Mercado Pago de mentira: una orden por clave de idempotencia, como el de verdad.
class FakeMercadoPago : public QTcpServer {
public:
    QHash<QString, QJsonObject> orders; // por clave
    QList<QByteArray> requests;         // "POST /v1/orders"
    QByteArray lastHeaders;
    QStringList next;                   // estados por los que va pasando la orden en cada consulta
    int dropReplies = 0;                // procesa la petición, pero la respuesta se pierde
    int rejectStatus = 0;               // rechaza las creaciones
    QByteArray rejectBody;
    int cancelStatus = 200;

    FakeMercadoPago() {
        connect(this, &QTcpServer::newConnection, this, [this] {
            QTcpSocket *s = nextPendingConnection();
            connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
            connect(s, &QTcpSocket::readyRead, this, [this, s] {
                QByteArray data = s->property("data").toByteArray() + s->readAll();
                s->setProperty("data", data);
                const int end = data.indexOf("\r\n\r\n");
                if (end < 0) return;
                const QByteArray head = data.left(end);
                if (data.size() - end - 4 < header(head, "content-length").toInt()) return;
                s->setProperty("data", QByteArray());
                answer(s, head, data.mid(end + 4));
            });
        });
    }
    static QByteArray header(const QByteArray &head, const QByteArray &name) {
        for (const QByteArray &line : head.split('\n'))
            if (line.toLower().startsWith(name + ":")) return line.mid(name.size() + 1).trimmed();
        return {};
    }
    int count(const QByteArray &request) const { return requests.count(request); }

private:
    void answer(QTcpSocket *s, const QByteArray &head, const QByteArray &body) {
        const QByteArray request = head.left(head.indexOf(" HTTP"));
        requests << request;
        lastHeaders = head;
        int status = 200;
        QByteArray reply;
        if (request == "POST /v1/orders" && rejectStatus) {
            status = rejectStatus;
            reply = rejectBody;
        } else if (request == "POST /v1/orders") {
            const QString key = header(head, "x-idempotency-key");
            if (!orders.contains(key)) {
                QJsonObject o = QJsonDocument::fromJson(body).object();
                o["id"] = QString("ORD%1").arg(orders.size() + 1);
                o["status"] = "created";
                orders[key] = o;
            }
            status = 201;
            reply = QJsonDocument(orders[key]).toJson();
        } else {
            QJsonObject *order = nullptr;
            for (QJsonObject &o : orders) if (request.contains(o["id"].toString().toUtf8())) order = &o;
            if (!order) status = 404;
            else if (request.endsWith("/cancel")) {
                status = cancelStatus;
                if (status == 200) (*order)["status"] = "canceled";
            } else if (!next.isEmpty()) {
                (*order)["status"] = next.takeFirst();
                if ((*order)["status"].toString() == "processed")
                    (*order)["transactions"] = QJsonObject{{"payments", QJsonArray{QJsonObject{{"reference_id", "987654"}}}}};
            }
            reply = order ? QJsonDocument(*order).toJson() : QByteArray("{}");
        }
        if (dropReplies > 0) {
            --dropReplies;
            return s->abort();
        }
        s->write("HTTP/1.1 " + QByteArray::number(status) + " X\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: "
                 + QByteArray::number(reply.size()) + "\r\n\r\n" + reply);
        s->disconnectFromHost();
    }
};

class PointPaymentTest : public QObject {
    Q_OBJECT
    std::unique_ptr<FakeMercadoPago> m_mp;

    // Espera a que termine y devuelve en qué quedó.
    static PointPayment::Outcome wait(PointPayment &p, const std::function<void()> &begin, QString *error = nullptr) {
        QSignalSpy spy(&p, &PointPayment::finished);
        begin();
        if (spy.isEmpty() && !spy.wait(8000)) qFatal("el cobro no terminó");
        if (error) *error = spy[0][1].toString();
        return spy[0][0].value<PointPayment::Outcome>();
    }

private slots:
    void initTestCase() {
        installSpanishTexts();
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName("OpenPOSTest");
        QCoreApplication::setApplicationName("PointPaymentTest");
        PointPayment::pollMs = 20;
    }
    void init() {
        PointPayment::clear();
        m_mp = std::make_unique<FakeMercadoPago>();
        QVERIFY(m_mp->listen(QHostAddress::LocalHost));
        PointApi::baseUrl = QString("http://127.0.0.1:%1").arg(m_mp->serverPort());
    }
    void cleanupTestCase() { PointPayment::clear(); }

    void approved() {
        m_mp->next = {"created", "at_terminal", "processed"};
        PointPayment p("secreto");
        QCOMPARE(wait(p, [&] {
            p.start("venta-1", 1250.5, "NEWLAND_N950__1");
            QCOMPARE(PointPayment::pending()->key, QString("venta-1")); // guardado antes de que salga la petición
        }), PointPayment::Approved);
        const QJsonObject sent = m_mp->orders["venta-1"];
        QCOMPARE(sent["external_reference"].toString(), QString("venta-1"));
        QCOMPARE(sent["config"].toObject()["point"].toObject()["terminal_id"].toString(), QString("NEWLAND_N950__1"));
        QCOMPARE(QJsonDocument::fromJson(PointPayment::pending()->body)["transactions"]["payments"][0]["amount"].toString(), QString("1250.50"));
        QCOMPARE(FakeMercadoPago::header(m_mp->lastHeaders, "authorization"), QByteArray("Bearer secreto"));
        QCOMPARE(m_mp->orders.size(), 1);
        // Sigue guardado hasta que se registre la venta.
        QCOMPARE(PointPayment::pending()->reference, QString("987654"));
        PointPayment::clear();
        QVERIFY(!PointPayment::pending());
    }

    // Mercado Pago no supo en qué terminó: ni se da por cobrada ni se espera para siempre.
    void checkOnTerminalIsUnknown() {
        m_mp->next = {"created", "action_required"};
        PointPayment p("secreto");
        QCOMPARE(wait(p, [&] { p.start("venta-1", 10, "NEWLAND_N950__1"); }), PointPayment::Unknown);
        QVERIFY(PointPayment::pending());
    }

    void declinedOrExpiredIsNotASale_data() {
        QTest::addColumn<QString>("status");
        for (const char *s : {"failed", "canceled", "expired", "refunded"}) QTest::newRow(s) << QString(s);
    }
    void declinedOrExpiredIsNotASale() {
        QFETCH(QString, status);
        m_mp->next = {"at_terminal", status};
        PointPayment p("t");
        QString error;
        QCOMPARE(wait(p, [&] { p.start("v", 10, "T"); }, &error), PointPayment::NotPaid);
        QVERIFY(!error.isEmpty() && !PointPayment::pending());
    }

    // La orden se creó pero la respuesta no llegó: se repite con la misma clave y no hay un segundo cobro.
    void lostReplyDoesNotChargeTwice() {
        m_mp->dropReplies = 2;
        m_mp->next = {"processed"};
        PointPayment p("t");
        QCOMPARE(wait(p, [&] { p.start("v", 10, "T"); }), PointPayment::Approved);
        QVERIFY(m_mp->count("POST /v1/orders") >= 3);
        QCOMPARE(m_mp->orders.size(), 1);
    }

    void rejectedRequest() {
        m_mp->rejectStatus = 409;
        m_mp->rejectBody = R"({"errors":[{"code":"already_queued_order_for_terminal","message":"x"}]})";
        PointPayment p("t");
        QString error;
        QCOMPARE(wait(p, [&] { p.start("v", 10, "T"); }, &error), PointPayment::NotPaid);
        QVERIFY(error.contains("terminal"));
        QVERIFY(!PointPayment::pending());
        QVERIFY(!PointApi::errorText(401, {}).isEmpty());
        QVERIFY(PointApi::errorText(400, {{"message", "monto"}}).contains("monto"));
    }

    // Rechazada después de un intento sin respuesta: aquel pudo cobrarse, no se afirma que no.
    void rejectedAfterLostReplyIsUnknown() {
        m_mp->dropReplies = 1000; // hasta que se entere: Qt 6.4 reenvía solo hasta 3 veces antes de avisar
        PointPayment p("t");
        connect(&p, &PointPayment::stateChanged, this, [this](PointPayment::State s) {
            if (s != PointPayment::Offline) return;
            m_mp->dropReplies = 0;
            m_mp->rejectStatus = 401;
        });
        QCOMPARE(wait(p, [&] { p.start("v", 10, "T"); }), PointPayment::Unknown);
        QVERIFY(PointPayment::pending().has_value());
    }

    void cancelWaitsForConfirmation() {
        PointPayment p("t");
        connect(&p, &PointPayment::stateChanged, &p, [&p](PointPayment::State s) { if (s == PointPayment::Waiting) p.cancel(); });
        QCOMPARE(wait(p, [&] { p.start("v", 10, "T"); }), PointPayment::NotPaid);
        QCOMPARE(m_mp->count("POST /v1/orders/ORD1/cancel"), 1);
    }

    // El cliente pagó mientras el cajero cancelaba: es una venta.
    void cancelTooLateIsApproved() {
        m_mp->cancelStatus = 409;
        PointPayment p("t");
        connect(&p, &PointPayment::stateChanged, &p, [&](PointPayment::State s) {
            if (s == PointPayment::Waiting) p.cancel();
            if (s == PointPayment::CancelOnTerminal) m_mp->next = {"at_terminal", "processed"};
        });
        QCOMPARE(wait(p, [&] { p.start("v", 10, "T"); }), PointPayment::Approved);
    }

    void resumeAfterCrash() {
        { // se cerró con el cobro en la terminal
            PointPayment p("t");
            QSignalSpy states(&p, &PointPayment::stateChanged);
            p.start("v", 10, "T");
            QTRY_VERIFY(!PointPayment::pending()->orderId.isEmpty());
        }
        m_mp->next = {"processed"};
        PointPayment paid("t");
        QCOMPARE(wait(paid, [&] { paid.resume(); }), PointPayment::Approved);
        QCOMPARE(m_mp->orders.size(), 1);
        PointPayment::clear();

        { PointPayment p("t"); p.start("w", 10, "T"); } // se cerró antes de saber si llegó
        QVERIFY(PointPayment::pending()->orderId.isEmpty());
        PointPayment unpaid("t");
        QCOMPARE(wait(unpaid, [&] { unpaid.resume(); }), PointPayment::NotPaid); // nadie lo pagó: se cancela
        QCOMPARE(m_mp->orders["w"]["status"].toString(), QString("canceled"));
        QVERIFY(!PointPayment::pending());
    }

    // Sin número de orden y con la clave vencida, repetir crearía un cobro nuevo.
    void oldAttemptIsNotRepeated() {
        QSettings().setValue("mercadopago/pending", QJsonDocument(QJsonObject{{"key", "v"}, {"body", "{}"}, {"amount", 10},
            {"started", QDateTime::currentDateTime().addDays(-2).toString(Qt::ISODate)}}).toJson());
        PointPayment p("t");
        QCOMPARE(wait(p, [&] { p.resume(); }), PointPayment::Unknown);
        QVERIFY(m_mp->requests.isEmpty() && PointPayment::pending());
    }

    void leaveWithoutNetworkKeepsTheAttempt() {
        m_mp->close();
        PointPayment p("t");
        connect(&p, &PointPayment::stateChanged, &p, [&p](PointPayment::State s) { if (s == PointPayment::Offline) p.leave(); });
        QCOMPARE(wait(p, [&] { p.start("v", 10, "T"); }), PointPayment::Unknown);
        QCOMPARE(PointPayment::pending()->amount, 10.0);
    }
};

QTEST_GUILESS_MAIN(PointPaymentTest)
#include "PointPaymentTest.moc"
