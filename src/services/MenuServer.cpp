#include "include/MenuServer.h"
#include "include/CustomerApi.h"
#include <QFile>
#include <QTcpSocket>
#include <QUrl>

// El navegador del cliente no carga nada de fuera ni ejecuta scripts que no sean nuestros.
// blob:/data: e inline en estilos: el visor 3D arma texturas y su propio estilo así (no ejecuta nada).
// wasm-unsafe-eval: su decodificador de modelos comprimidos es WebAssembly; no habilita eval de JavaScript.
static const QByteArray SecurityHeaders =
    "X-Content-Type-Options: nosniff\r\n"
    "Content-Security-Policy: default-src 'self'; img-src 'self' blob: data:; connect-src 'self' blob: data:; "
    "style-src 'self' 'unsafe-inline'; script-src 'self' 'wasm-unsafe-eval'; frame-ancestors 'none'\r\n"
    "Referrer-Policy: no-referrer\r\n";

MenuServer::MenuServer(QObject *parent) : QTcpServer(parent) {
    connect(this, &QTcpServer::pendingConnectionAvailable, this, [this] {
        while (QTcpSocket *sock = nextPendingConnection())
            ScannerServer::serve(sock, this, [](const QString &line, const QByteArray &body) -> ScannerServer::Reply {
                const QString method = line.section(' ', 0, 0);
                const QString path = QUrl(line.section(' ', 1, 1)).path();
                static const QHash<QString, std::pair<QString, QByteArray>> files{
                    {"/", {":/web/index.html", "text/html; charset=utf-8"}},
                    {"/app.js", {":/web/app.js", "text/javascript; charset=utf-8"}},
                    {"/app.css", {":/web/app.css", "text/css; charset=utf-8"}},
                    {"/games.js", {":/web/games.js", "text/javascript; charset=utf-8"}},
                    {"/i18n.js", {":/web/i18n.js", "text/javascript; charset=utf-8"}},
                    {"/i18n/es.js", {":/web/i18n/es.js", "text/javascript; charset=utf-8"}},
                    {"/i18n/en.js", {":/web/i18n/en.js", "text/javascript; charset=utf-8"}},
                    {"/i18n/pt.js", {":/web/i18n/pt.js", "text/javascript; charset=utf-8"}},
                    {"/i18n/fr.js", {":/web/i18n/fr.js", "text/javascript; charset=utf-8"}},
                    {"/i18n/zh.js", {":/web/i18n/zh.js", "text/javascript; charset=utf-8"}},
                    {"/vendor/model-viewer.min.js", {":/web/vendor/model-viewer.min.js", "text/javascript; charset=utf-8"}}};
                if (files.contains(path)) {
                    QFile f(files[path].first);
                    if (!f.open(QIODevice::ReadOnly)) return {500, "Falta la página del menú\n"};
                    // El visor 3D pesa 1 MB: que el teléfono lo guarde. Lo nuestro cambia con cada versión.
                    return {200, f.readAll(), files[path].second,
                            path.startsWith("/vendor/") ? "Cache-Control: max-age=86400\r\n" : "Cache-Control: no-store\r\n"};
                }
                ScannerServer::Reply reply = CustomerApi::handle(method, path, ScannerServer::queryFromRequest(line), body);
                if (!reply.headers.contains("Cache-Control")) reply.headers += "Cache-Control: no-store\r\n";
                return reply;
            }, 64 * 1024, SecurityHeaders);
    });
}

QString MenuServer::counterUrl() { return QString("http://%1:%2/").arg(ScannerServer::localIp()).arg(DefaultPort); }

QString MenuServer::tableUrl(int tableId, const QString &key) {
    return QString("http://%1:%2/?mesa=%3&k=%4").arg(ScannerServer::localIp()).arg(DefaultPort).arg(tableId).arg(key);
}
