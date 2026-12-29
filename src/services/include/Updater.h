#pragma once
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>

class QNetworkReply;

// Instala la última versión publicada en GitHub Releases: el AppImage en Linux, OpenPOS-setup.exe en Windows.
// No compila nada. Antes de reemplazar el programa respalda la base en uso.
class Updater : public QObject {
    Q_OBJECT
public:
    struct Release {
        QString version; // "1.0.6"
        QUrl url;
        QByteArray sha256; // en hexadecimal
    };
    explicit Updater(QObject *parent = nullptr);
    static QString assetSuffix(); // cómo termina el archivo de este sistema; vacío = no se publica para él
    // La respuesta de GitHub -> la versión y su archivo; error no vacío si no sirve (sin archivo o sin huella).
    static Release parse(const QByteArray &json, const QString &suffix, QString *error);
    static bool isNewer(const QString &version, const QString &current);
    static QString appImagePath(); // Linux: el AppImage abierto; si OpenPOS se compiló, el que se instalará en ~/.local/bin

    // Automáticas (Configuración → Actualizar, por computadora): solo si OpenPOS se instaló; el compilado no se reemplaza solo.
    static bool canUpdateItself();
    static bool automatic(); // encendidas de fábrica
    static void setAutomatic(bool on);
    // Windows no deja reemplazar el programa abierto: el instalador se guarda y corre la próxima vez que se abra, sin interrumpir una venta.
    static void installLater(const QString &installer, const QString &current);
    static QString takePending(const QString &current); // una sola vez, para no repetirlo si falla; vacío si no hay o ya no sirve
    static QStringList installerArgs();

    void start(const QString &current);

signals:
    void message(const QString &text); // avance, un renglón
    void upToDate();
    void failed(const QString &error);
    // Listo para abrir la versión nueva con esto y cerrar esta. En Windows es el instalador, que la reabre al terminar.
    void ready(const QString &program, const QStringList &args);

private:
    QNetworkReply *get(const QUrl &url);
    void download(const Release &release);
    void install(const QByteArray &data);
    QNetworkAccessManager m_net;
    static QPointer<Updater> s_active; // una a la vez: el botón y la automática escriben el mismo archivo
};
