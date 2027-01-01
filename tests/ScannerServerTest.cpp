#include <QTest>
#include "../src/services/include/ScannerServer.h"
#include <QSslSocket>
#include <QTcpServer>
#include <QTimer>
#include <memory>
#include <QTemporaryDir>
#include <QFile>
#include "../src/services/include/TlsIdentity.h"
#include <QSignalSpy>

// Entrada de red no confiable: lo que pasa y lo que no.
class ScannerServerTest : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;

    // El servidor corre en este mismo hilo: esperar sin bloquear para que pueda contestar el saludo TLS.
    static bool waitEncrypted(QSslSocket &client) {
        for (int i = 0; i < 150 && !client.isEncrypted() && client.state() != QAbstractSocket::UnconnectedState; ++i)
            QTest::qWait(20);
        return client.isEncrypted();
    }

    // Cliente como la app: acepta el certificado autofirmado solo si su huella es la del POS.
    static bool connectPinned(QSslSocket &client, const ScannerServer &server) {
        QObject::connect(&client, &QSslSocket::sslErrors, &client, [&client, &server](const QList<QSslError> &) {
            if (TlsIdentity::fingerprint(client.peerCertificate()) == server.fingerprint()) client.ignoreSslErrors();
        });
        client.connectToHostEncrypted("127.0.0.1", server.serverPort());
        return waitEncrypted(client);
    }

private slots:
    void codeFromRequest_data() {
        QTest::addColumn<QString>("line");
        QTest::addColumn<QString>("expected");
        QTest::newRow("valido") << "GET /scan?k=abc&code=7501000000011 HTTP/1.1" << "7501000000011";
        QTest::newRow("content") << "GET /scan?k=abc&content=ABC-1 HTTP/1.1" << "ABC-1";
        QTest::newRow("sin clave") << "GET /scan?code=7501000000011 HTTP/1.1" << "";
        QTest::newRow("clave mala") << "GET /scan?k=abd&code=7501000000011 HTTP/1.1" << "";
        QTest::newRow("codigo raro") << "GET /scan?k=abc&code=1%27%3B HTTP/1.1" << "";
        QTest::newRow("vacio") << "GET /favicon.ico HTTP/1.1" << "";
    }
    void codeFromRequest() {
        QFETCH(QString, line);
        QFETCH(QString, expected);
        QCOMPARE(ScannerServer::codeFromRequest(line, "abc"), expected);
    }
    void isValidCode() {
        QVERIFY(ScannerServer::isValidCode("7501000000011"));
        QVERIFY(!ScannerServer::isValidCode("Host: x"));
        QVERIFY(!ScannerServer::isValidCode(""));
        QVERIFY(!ScannerServer::isValidCode(QString(65, 'a')));
    }

    void respondChecksKeyAndRoutes() {
        ScannerServer server;
        const QString k = ScannerServer::pairingKey();
        QString gotPath, gotReason;
        server.setHandler([&](const QString &, const QString &path, const QUrlQuery &q, const QByteArray &) {
            gotPath = path;
            gotReason = q.queryItemValue("reason", QUrl::FullyDecoded);
            return ScannerServer::Reply{200, "ok"};
        });
        QSignalSpy scanned(&server, &ScannerServer::barcodeReceived);

        QCOMPARE(server.respond("POST /stock?k=otra&code=1 HTTP/1.1", {}).status, 403);
        QVERIFY(gotPath.isEmpty()); // sin clave no llega al handler
        QCOMPARE(server.respond("GET /scan?k=" + k + "&code=750 HTTP/1.1", {}).status, 200);
        QCOMPARE(scanned.count(), 1);
        QCOMPARE(server.respond("GET /scan?k=" + k + "&code=1%27 HTTP/1.1", {}).status, 400);
        QCOMPARE(server.respond("POST /return?k=" + k + "&code=1&reason=caja+rota%20y%20%C3%B1 HTTP/1.1", {}).status, 200);
        QCOMPARE(gotPath, QString("/return"));
        QCOMPARE(gotReason, QString("caja rota y ñ")); // "+" del teléfono = espacio
    }

    void guardBlocksEverythingIncludingScan() {
        ScannerServer server;
        const QString k = ScannerServer::pairingKey();
        bool handled = false;
        server.setHandler([&](const QString &, const QString &, const QUrlQuery &q, const QByteArray &) {
            handled = true;
            if (q.queryItemValue("code") == "999") return ScannerServer::Reply{404, "No existe\n"}; // producto no registrado
            return ScannerServer::Reply{200, "ok"};
        });
        server.setGuard([](const QString &, const QUrlQuery &q) -> std::optional<ScannerServer::Reply> {
            if (q.queryItemValue("t") == "bueno") return std::nullopt;
            return ScannerServer::Reply{409, "No has iniciado sesión en tu lugar de trabajo\n"};
        });
        QSignalSpy scanned(&server, &ScannerServer::barcodeReceived);
        QCOMPARE(server.respond("GET /scan?k=" + k + "&t=malo&code=750 HTTP/1.1", {}).status, 409);
        QCOMPARE(server.respond("POST /stock?k=" + k + "&t=malo&code=750 HTTP/1.1", {}).status, 409);
        QCOMPARE(scanned.count(), 0);
        QVERIFY(!handled);
        QCOMPARE(server.respond("GET /scan?k=" + k + "&t=bueno&code=750 HTTP/1.1", {}).status, 200);
        QCOMPARE(scanned.count(), 1);
        QCOMPARE(server.respond("GET /scan?k=" + k + "&t=bueno&code=999 HTTP/1.1", {}).status, 404);
        QCOMPARE(scanned.count(), 1); // no llegó al ticket
    }

    void tlsIdentityIsCreatedOnceAndPrivate() {
        QSslCertificate cert1, cert2;
        QSslKey key1, key2;
        QString error;
        QVERIFY2(TlsIdentity::load(m_dir.path(), &cert1, &key1, &error), qPrintable(error));
        QVERIFY(TlsIdentity::load(m_dir.path(), &cert2, &key2, &error)); // la segunda vez la lee, no la cambia
        QCOMPARE(TlsIdentity::fingerprint(cert1), TlsIdentity::fingerprint(cert2));
        QCOMPARE(TlsIdentity::fingerprint(cert1).size(), 64);
        QCOMPARE(QFile::permissions(m_dir.filePath("scanner-key.pem")) & (QFile::ReadGroup | QFile::ReadOther), QFile::Permissions());
        QVERIFY(ScannerServer::pairingKey().size() >= 32); // 128 bits
    }

    void clientSeesThePinnedCertificate() {
        ScannerServer server;
        QString error;
        QVERIFY(server.setupTls(m_dir.path(), &error));
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        QSslSocket client;
        QVERIFY(connectPinned(client, server));
        QCOMPARE(TlsIdentity::fingerprint(client.peerCertificate()), server.fingerprint());

        // Otro "POS" con otro certificado: la huella no coincide y el cliente no se conecta.
        QTemporaryDir otherDir;
        ScannerServer impostor;
        QVERIFY(impostor.setupTls(otherDir.path(), &error));
        QVERIFY(impostor.listen(QHostAddress::LocalHost, 0));
        QSslSocket fooled;
        QObject::connect(&fooled, &QSslSocket::sslErrors, &fooled, [&](const QList<QSslError> &) {
            if (TlsIdentity::fingerprint(fooled.peerCertificate()) == server.fingerprint()) fooled.ignoreSslErrors();
        });
        fooled.connectToHostEncrypted("127.0.0.1", impostor.serverPort());
        QVERIFY(!waitEncrypted(fooled));
    }

    void httpBodyArrivesInPieces() {
        ScannerServer server;
        QString error;
        QVERIFY(server.setupTls(m_dir.path(), &error));
        QByteArray received;
        server.setHandler([&](const QString &method, const QString &, const QUrlQuery &, const QByteArray &body) {
            received = body;
            return ScannerServer::Reply{method == "POST" ? 200 : 405, "listo"};
        });
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));

        const QByteArray photo(100000, 'x');
        QSslSocket client;
        QVERIFY(connectPinned(client, server));
        client.write("POST /photo?k=" + ScannerServer::pairingKey().toUtf8() + "&code=1 HTTP/1.1\r\nHost: x\r\n"
                     "content-length: " + QByteArray::number(photo.size()) + "\r\n\r\n" + photo.left(500));
        client.flush();
        QTest::qWait(50);
        client.write(photo.mid(500));
        QByteArray got;
        QTRY_VERIFY_WITH_TIMEOUT((got += client.readAll()).contains("200 OK"), 3000);
        QCOMPARE(received, photo);
    }

    void rejectsHugeBody() {
        ScannerServer server;
        QString error;
        QVERIFY(server.setupTls(m_dir.path(), &error));
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        QSslSocket client;
        QVERIFY(connectPinned(client, server));
        client.write("POST /photo?k=x HTTP/1.1\r\nContent-Length: 999999999\r\n\r\n");
        QByteArray got;
        QTRY_VERIFY_WITH_TIMEOUT((got += client.readAll()).contains("413"), 3000);
    }

    void idleConnectionsAreClosedAndLimited() {
        QTcpServer server;
        connect(&server, &QTcpServer::pendingConnectionAvailable, &server, [&server] {
            while (QTcpSocket *sock = server.nextPendingConnection())
                ScannerServer::serve(sock, &server, [](const QString &, const QByteArray &) { return ScannerServer::Reply{200, "listo"}; }, 100);
        });
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        const auto open = [&server] { return server.findChildren<QTcpSocket *>(Qt::FindDirectChildrenOnly).size(); };
        std::vector<std::unique_ptr<QTcpSocket>> clients;
        for (int i = 0; i < ScannerServer::MaxConnections + 20; ++i) {
            clients.push_back(std::make_unique<QTcpSocket>());
            clients.back()->connectToHost(QHostAddress::LocalHost, server.serverPort());
            // Las de más se cortan al llegar: puede que nunca se alcancen a ver conectadas.
            QTRY_COMPARE(clients.back()->state(), i < ScannerServer::MaxConnections ? QAbstractSocket::ConnectedState
                                                                                   : QAbstractSocket::UnconnectedState);
        }
        QTRY_COMPARE(open(), ScannerServer::MaxConnections); // las de más se cortan
        clients.front()->write("GET / HTTP/1.1\r\n"); // media petición no alarga su minuto
        QTest::qWait(50);
        const auto timers = server.findChildren<QTimer *>();
        QCOMPARE(timers.size(), ScannerServer::MaxConnections);
        for (QTimer *t : timers) {
            QCOMPARE(t->interval(), 60000);
            QVERIFY(t->isActive());
            t->start(1); // sin esperar el minuto
        }
        QTRY_COMPARE(open(), 0);
        QTcpSocket client; // y se vuelve a atender
        client.connectToHost(QHostAddress::LocalHost, server.serverPort());
        client.write("GET / HTTP/1.1\r\n\r\n");
        QByteArray got;
        QTRY_VERIFY((got += client.readAll()).contains("listo"));
    }
};

QTEST_GUILESS_MAIN(ScannerServerTest)
#include "ScannerServerTest.moc"
