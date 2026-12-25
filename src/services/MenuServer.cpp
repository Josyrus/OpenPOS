#include "include/MenuServer.h"
#include "include/CustomerApi.h"
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QRegularExpression>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QUrl>
#include <QXmlStreamReader>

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

std::pair<QString, QStringList> MenuServer::firewallCommand() {
#ifdef Q_OS_WIN
    // Se borra antes de agregar: netsh repite la regla si ya existe. Si se cancela el permiso, Start-Process falla y sale 1.
    return {"powershell", {"-NoProfile", "-NonInteractive", "-Command",
        QString("$ErrorActionPreference = 'Stop'; $p = Start-Process cmd -Verb RunAs -Wait -PassThru -WindowStyle Hidden -ArgumentList "
                "'/c netsh advfirewall firewall delete rule name=OpenPOS & netsh advfirewall firewall add rule name=OpenPOS "
                "dir=in action=allow protocol=TCP localport=%1,%2 remoteip=localsubnet'; exit $p.ExitCode").arg(DefaultPort).arg(ScannerServer::DefaultPort)}};
#else
    // Ahora y permanente por separado, sin --reload: recargar borra las reglas de Docker.
    // shortcut: abre en la zona predeterminada de firewalld; si el wifi está en otra zona, hay que abrirlo ahí a mano.
    // Sin agente interno: si el escritorio no tiene ventana de contraseña, la pediría en una terminal que nadie ve.
    return {"pkexec", {"--disable-internal-agent", "/bin/sh", "-c",
        QString("if firewall-cmd --state >/dev/null 2>&1; then firewall-cmd --permanent --add-port=%1/tcp --add-port=%2/tcp "
                "&& firewall-cmd --add-port=%1/tcp --add-port=%2/tcp; "
                "elif command -v ufw >/dev/null; then ufw allow %1,%2/tcp; else exit %3; fi")
            .arg(DefaultPort).arg(ScannerServer::DefaultPort).arg(NoFirewall)}};
#endif
}

// Salida de un programa del sistema; vacía si falló. El límite da tiempo a contestar si el sistema pide permiso.
static QString output(const QString &program, const QStringList &args) {
    QProcess p;
    p.start(program, args);
    if (!p.waitForFinished(30000) || p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) return {};
    return QString::fromLocal8Bit(p.readAllStandardOutput());
}

MenuServer::Wifi MenuServer::currentWifi() {
#ifdef Q_OS_WIN
    // "SSID" se llama igual en todos los idiomas de Windows. El perfil se guarda con el nombre de la red.
    static const QRegularExpression re("^\\s*SSID\\s*:\\s(.+?)\\s*$", QRegularExpression::MultilineOption);
    const QString ssid = re.match(output("netsh", {"wlan", "show", "interfaces"})).captured(1);
    return {ssid, ssid};
#else
    for (const QString &line : output("nmcli", {"-t", "-f", "UUID,TYPE", "connection", "show", "--active"}).split('\n')) {
        if (line.section(':', 1) != "802-11-wireless") continue;
        const QString uuid = line.section(':', 0, 0);
        return {uuid, output("nmcli", {"-e", "no", "-g", "802-11-wireless.ssid", "connection", "show", "uuid", uuid}).section('\n', 0, 0)};
    }
    return {};
#endif
}

QString MenuServer::wifiPassword(const Wifi &wifi) {
#ifdef Q_OS_WIN
    // Al exportar, las etiquetas no se traducen (en pantalla sí). La carpeta temporal se borra al salir.
    QTemporaryDir dir;
    output("netsh", {"wlan", "export", "profile", "name=" + wifi.profile, "key=clear", "folder=" + QDir::toNativeSeparators(dir.path())});
    for (const QFileInfo &info : QDir(dir.path()).entryInfoList({"*.xml"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly)) continue;
        QXmlStreamReader xml(&file);
        bool hidden = false; // sin permiso, Windows la deja cifrada
        while (!xml.atEnd()) {
            if (xml.readNext() != QXmlStreamReader::StartElement) continue;
            if (xml.name() == QLatin1String("protected")) hidden = xml.readElementText() == "true";
            else if (xml.name() == QLatin1String("keyMaterial")) return hidden ? QString() : xml.readElementText();
        }
    }
    return {};
#else
    return output("nmcli", {"-s", "-e", "no", "-g", "802-11-wireless-security.psk", "connection", "show", "uuid", wifi.profile}).section('\n', 0, 0);
#endif
}
