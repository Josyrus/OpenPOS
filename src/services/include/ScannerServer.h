#pragma once
#include <QSslServer>
#include <QUrlQuery>
#include <functional>
#include <optional>

class QTcpSocket;

// Recibe códigos de barras y acciones desde la app del teléfono en la misma red, por HTTPS con certificado propio
// (ver TlsIdentity): todo viaja cifrado, contraseñas incluidas, y el teléfono solo habla con este POS.
// Pide una clave (pairingKey(), guardada entre arranques) para que nadie más en el wifi agregue productos.
// La clave solo se muestra en Configuración de tienda (admin), nunca en la barra de estado.
//   GET https://<ip>:<puerto>/scan?k=<clave>&t=<sesión>&code=7501000000011   (también &content=)
//   Otras rutas (/login, /product, /stock, /return, /photo) las atiende el handler; ver PhoneApi.
// Antes de cualquier ruta, incluida /scan, el guard decide si la sesión del teléfono puede actuar.
class ScannerServer : public QSslServer {
    Q_OBJECT
public:
    static constexpr quint16 DefaultPort = 8765;
    static constexpr qsizetype MaxBody = 4 * 1024 * 1024; // una foto ya reducida por la app

    static constexpr int MaxConnections = 200, IdleMs = 60 * 1000; // por servidor

    struct Reply {
        int status;
        QByteArray body;
        QByteArray contentType = "text/plain; charset=utf-8";
        QByteArray headers; // más cabeceras, "Nombre: valor\r\n" cada una
    };
    // method "GET"/"POST", path sin query, query ya con la clave verificada.
    using Handler = std::function<Reply(const QString &method, const QString &path, const QUrlQuery &query, const QByteArray &body)>;

    // Respuesta para rechazar la petición, o nada para dejarla pasar.
    using Guard = std::function<std::optional<Reply>(const QString &path, const QUrlQuery &query)>;

    explicit ScannerServer(QObject *parent = nullptr);
    void setHandler(Handler handler) { m_handler = std::move(handler); }
    void setGuard(Guard guard) { m_guard = std::move(guard); }
    // Carga (o crea la primera vez) el certificado de dir. Sin esto no se debe llamar a listen().
    bool setupTls(const QString &dir, QString *error);
    QString fingerprint() const { return m_fingerprint; }

    static QString localIp();    // "192.168.x.x": la IP que se configura en el teléfono
    static QString pairingKey(); // clave guardada de 128 bits; se crea la primera vez
    static bool isValidCode(const QString &code);
    // Aviso para el teléfono. La app y la web lo traducen por `key` (cabecera "X-Msg: key=CLAVE&arg=dato…", cada dato
    // con %-encoding); el cuerpo lleva `spanish` con %1, %2… ya llenos, para quien no conoce la clave (curl, apps viejas).
    static Reply message(int status, const char *key, const QString &spanish, const QStringList &args = {});
    // Código de una línea "GET /scan?k=..&code=.. HTTP/1.1"; vacío si es inválido o la clave no coincide.
    static QString codeFromRequest(const QString &requestLine, const QString &key);
    // Query de la URL de una línea de petición; "+" cuenta como espacio, como lo manda un formulario.
    static QUrlQuery queryFromRequest(const QString &requestLine);
    // Respuesta a una petición HTTP completa (línea + cabeceras + cuerpo); la usa el servidor y las pruebas.
    Reply respond(const QString &requestLine, const QByteArray &body);
    // Lee una petición HTTP de sock y contesta con respond(línea, cuerpo); también lo usa el menú web (MenuServer).
    // extraHeaders: líneas "Nombre: valor\r\n" que van en toda respuesta.
    static void serve(QTcpSocket *sock, QObject *context, std::function<Reply(const QString &, const QByteArray &)> respond,
                      qsizetype maxBody, const QByteArray &extraHeaders = {});

signals:
    void barcodeReceived(const QString &code);

private:
    void onNewConnection();
    QString m_key;
    Handler m_handler;
    Guard m_guard;
    QString m_fingerprint;
};
