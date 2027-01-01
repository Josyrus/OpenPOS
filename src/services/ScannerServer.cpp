#include "include/ScannerServer.h"
#include "include/TlsIdentity.h"
#include <QSslConfiguration>
#include <QSslSocket>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>
#include <QNetworkInterface>
#include <QRegularExpression>
#include <QRandomGenerator>
#include <QSettings>
#include <memory>

static constexpr qsizetype MaxHeader = 8192; // nadie manda tanto en cabeceras

ScannerServer::ScannerServer(QObject *parent) : QSslServer(parent), m_key(pairingKey()) {
    // QSslServer entrega la conexión ya cifrada; la que no termina el saludo TLS en 5 s se descarta sola.
    connect(this, &QTcpServer::pendingConnectionAvailable, this, &ScannerServer::onNewConnection);
}

bool ScannerServer::setupTls(const QString &dir, QString *error) {
    QSslCertificate cert;
    QSslKey key;
    if (!TlsIdentity::load(dir, &cert, &key, error)) return false;
    QSslConfiguration config = QSslConfiguration::defaultConfiguration();
    config.setLocalCertificate(cert);
    config.setPrivateKey(key);
    config.setProtocol(QSsl::TlsV1_2OrLater);
    config.setPeerVerifyMode(QSslSocket::VerifyNone); // el teléfono no lleva certificado: se identifica con clave y sesión
    setSslConfiguration(config);
    m_fingerprint = TlsIdentity::fingerprint(cert);
    return true;
}

bool ScannerServer::isValidCode(const QString &code) {
    // Entrada de red no confiable: solo códigos razonables (EAN, UPC, Code128 simples).
    static const QRegularExpression re("^[A-Za-z0-9._-]{1,64}$");
    return re.match(code).hasMatch();
}

ScannerServer::Reply ScannerServer::message(int status, const char *key, const QString &spanish, const QStringList &args) {
    QString text; // en un solo recorrido: un "%2" dentro de un nombre no se vuelve a reemplazar
    for (qsizetype i = 0; i < spanish.size(); ++i) {
        const int n = spanish[i] == '%' && i + 1 < spanish.size() ? spanish[i + 1].digitValue() : -1;
        if (n >= 1 && n <= args.size()) {
            text += args[n - 1];
            ++i;
        } else {
            text += spanish[i];
        }
    }
    QByteArray header = QByteArray("X-Msg: key=") + key;
    for (const QString &a : args) header += "&arg=" + QUrl::toPercentEncoding(a);
    return {status, text.toUtf8(), "text/plain; charset=utf-8", header + "\r\n"};
}

QUrlQuery ScannerServer::queryFromRequest(const QString &requestLine) {
    QUrl url(requestLine.section(' ', 1, 1));
    return QUrlQuery(url.query(QUrl::FullyEncoded).replace('+', "%20"));
}

QString ScannerServer::codeFromRequest(const QString &requestLine, const QString &key) {
    QUrlQuery q = queryFromRequest(requestLine);
    if (q.queryItemValue("k") != key) return {};
    QString code = q.hasQueryItem("code") ? q.queryItemValue("code") : q.queryItemValue("content");
    return isValidCode(code) ? code : QString();
}

QString ScannerServer::pairingKey() {
    // Se guarda (~/.config/OpenPOS/OpenPOS.conf) para no reconfigurar el teléfono en cada arranque.
    // Para cambiarla: borra "scanner/key" de ese archivo y reabre la app.
    // 128 bits: con la clave corta de antes (32 bits) se podía adivinar probando todas.
    QSettings settings;
    QString key = settings.value("scanner/key").toString();
    if (key.size() < 32) {
        quint32 bytes[4];
        QRandomGenerator::system()->fillRange(bytes);
        key = QByteArray(reinterpret_cast<const char *>(bytes), sizeof bytes).toHex();
        settings.setValue("scanner/key", key);
    }
    return key;
}

QString ScannerServer::localIp() {
    // shortcut: prefiere 192.168.x / 10.x (wifi/LAN típicos) sobre Docker (172.x) o VPN; si tu red usa otro rango, mira `ip addr`.
    QString fallback = "localhost";
    for (const QHostAddress &a : QNetworkInterface::allAddresses()) {
        if (a.protocol() != QAbstractSocket::IPv4Protocol || a.isLoopback()) continue;
        QString ip = a.toString();
        if (ip.startsWith("192.168.") || ip.startsWith("10.")) return ip;
        if (fallback == "localhost") fallback = ip;
    }
    return fallback;
}

ScannerServer::Reply ScannerServer::respond(const QString &requestLine, const QByteArray &body) {
    const QString method = requestLine.section(' ', 0, 0);
    const QString path = QUrl(requestLine.section(' ', 1, 1)).path();
    const QUrlQuery query = queryFromRequest(requestLine);
    if (query.queryItemValue("k") != m_key) return message(403, "WRONG_PAIRING_KEY", "Código de conexión incorrecto");
    if (m_guard)
        if (auto rejected = m_guard(path, query)) return *rejected;

    if (path == "/scan") {
        const QString code = codeFromRequest(requestLine, m_key);
        if (code.isEmpty()) return message(400, "INVALID_BARCODE", "Código de barras no válido. Usa /scan?k=CLAVE&code=XXXX");
        // Con handler, él revisa que el producto exista: el teléfono no debe decir "agregado" si no se agregó.
        const Reply reply = m_handler ? m_handler(method, path, query, body) : Reply{200, "OK\n"};
        if (reply.status == 200) emit barcodeReceived(code);
        return reply;
    }
    if (m_handler) return m_handler(method, path, query, body);
    return message(404, "UNKNOWN_ROUTE", "Ruta desconocida");
}

void ScannerServer::onNewConnection() {
    while (QTcpSocket *sock = nextPendingConnection())
        serve(sock, this, [this](const QString &line, const QByteArray &body) { return respond(line, body); }, MaxBody);
}

void ScannerServer::serve(QTcpSocket *sock, QObject *context, std::function<Reply(const QString &, const QByteArray &)> respond,
                          qsizetype maxBody, const QByteArray &extraHeaders) {
    connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
    // Las conexiones son hijas del servidor. Sin estos topes, un teléfono que abre miles y no pide nada acaba con los archivos
    // que el sistema deja abrir, y ya no se puede guardar una venta.
    if (context->findChildren<QTcpSocket *>(Qt::FindDirectChildrenOnly).size() > MaxConnections) return sock->abort();
    auto *idle = new QTimer(sock); // un minuto para mandar la petición completa y, al contestar, uno sin que avance el envío
    idle->setSingleShot(true);
    connect(idle, &QTimer::timeout, sock, [sock] {
        sock->abort();
        sock->deleteLater(); // si se cortó antes de llegar aquí, ya no avisa con disconnected
    });
    connect(sock, &QTcpSocket::bytesWritten, idle, qOverload<>(&QTimer::start));
    if (auto *tls = qobject_cast<QSslSocket *>(sock)) connect(tls, &QSslSocket::encryptedBytesWritten, idle, qOverload<>(&QTimer::start));
    idle->start(IdleMs);
    auto buf = std::make_shared<QByteArray>();
    connect(sock, &QTcpSocket::readyRead, context, [sock, buf, respond, maxBody, extraHeaders] {
        *buf += sock->readAll();

        // HTTP: espera cabeceras completas y el cuerpo que anuncia Content-Length.
        const qsizetype headerEnd = buf->indexOf("\r\n\r\n");
        if (headerEnd < 0) {
            if (buf->size() > MaxHeader) sock->abort();
            return;
        }
        const QString head = QString::fromUtf8(buf->left(headerEnd));
        static const QRegularExpression lengthRe("^content-length:\\s*(\\d+)\\s*$",
                                                 QRegularExpression::CaseInsensitiveOption | QRegularExpression::MultilineOption);
        const qsizetype length = lengthRe.match(head).captured(1).toLongLong();
        Reply reply = message(413, "REQUEST_TOO_LARGE", "Lo enviado es demasiado grande");
        if (length <= maxBody) {
            if (buf->size() < headerEnd + 4 + length) return; // falta cuerpo
            reply = respond(head.section("\r\n", 0, 0), buf->mid(headerEnd + 4, length));
        }
        static const QHash<int, QByteArray> reasons{{200, "OK"}, {400, "Bad Request"}, {401, "Unauthorized"}, {403, "Forbidden"},
                                                    {404, "Not Found"}, {405, "Method Not Allowed"},
                                                    {409, "Conflict"}, {413, "Payload Too Large"}, {429, "Too Many Requests"}, {500, "Internal Server Error"}};
        sock->write("HTTP/1.1 " + QByteArray::number(reply.status) + " " + reasons.value(reply.status, "Error")
                    + "\r\nContent-Type: " + reply.contentType + "\r\nContent-Length: " + QByteArray::number(reply.body.size())
                    + "\r\n" + extraHeaders + reply.headers + "Connection: close\r\n\r\n" + reply.body);
        sock->disconnectFromHost();
        buf->clear();
    });
}
