#include <QTest>
#include <QTemporaryDir>
#include <QSettings>
#include <QStandardPaths>
#include "../src/services/include/Launcher.h"
#include "../src/services/include/Updater.h"

class UpdaterTest : public QObject {
    Q_OBJECT
private slots:
    void picksTheFileForThisSystem() {
        const QByteArray sha(64, 'a');
        const QByteArray json = "{\"tag_name\":\"v1.0.10\",\"assets\":["
            "{\"name\":\"OpenPOS-1.0.10-x86_64.AppImage\",\"browser_download_url\":\"https://x/a.AppImage\",\"digest\":\"sha256:" + sha + "\"},"
            "{\"name\":\"OpenPOS-setup.exe\",\"browser_download_url\":\"https://x/setup.exe\"}]}";
        QString error;
        const auto r = Updater::parse(json, "-x86_64.AppImage", &error);
        QVERIFY(error.isEmpty());
        QCOMPARE(r.version, "1.0.10");
        QCOMPARE(r.url, QUrl("https://x/a.AppImage"));
        QCOMPARE(r.sha256, sha);
        Updater::parse(json, "-setup.exe", &error);
        QVERIFY(!error.isEmpty()); // sin huella no se puede comprobar: no se instala
        error.clear();
        Updater::parse("{\"tag_name\":\"v1.0.10\",\"assets\":[]}", "-setup.exe", &error);
        QVERIFY(!error.isEmpty()); // aún se está armando
        error.clear();
        Updater::parse("<html>", "-setup.exe", &error);
        QVERIFY(!error.isEmpty());
    }
    void comparesVersionsAsNumbers() {
        QVERIFY(Updater::isNewer("1.0.10", "1.0.9"));
        QVERIFY(!Updater::isNewer("1.0.9", "1.0.9"));
        QVERIFY(!Updater::isNewer("1.0.5", "1.0.6")); // nunca baja de versión
    }
    void pendingInstallerRunsOnce() {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName("OpenPOSTest");
        QCoreApplication::setApplicationName("UpdaterTest");
        QSettings().clear();
        QTemporaryDir dir;
        const QString file = dir.filePath("setup.exe");
        const auto write = [&file](const QByteArray &data) {
            QFile f(file);
            return f.open(QIODevice::WriteOnly) && f.write(data) == data.size();
        };
        QVERIFY(Updater::takePending("1.0.0").isEmpty());
        QVERIFY(write("instalador"));
        Updater::installLater(file, "1.0.0");
        QCOMPARE(Updater::takePending("1.0.0"), file);
        QVERIFY(Updater::takePending("1.0.0").isEmpty()); // si falló, no se repite cada vez que se abre
        Updater::installLater(file, "1.0.0");
        QVERIFY(Updater::takePending("1.0.1").isEmpty()); // ya se actualizó con el botón
        Updater::installLater(file, "1.0.0");
        QVERIFY(write("otro programa"));
        QVERIFY(Updater::takePending("1.0.0").isEmpty()); // cambiado: no se corre
        QVERIFY(!Updater::automatic()); // sin instalar no se actualiza solo
        QSettings().clear();
        QStandardPaths::setTestModeEnabled(false);
    }
#ifdef Q_OS_LINUX
    void onlyReplacesItsOwnAppImage() {
        qputenv("APPIMAGE", "/opt/otro.AppImage"); // heredadas de otro programa: ese archivo no se toca
        qputenv("APPDIR", "/tmp/.mount_otro");
        QCOMPARE(Updater::appImagePath(), QDir::homePath() + "/.local/bin/OpenPOS.AppImage");
        qputenv("APPDIR", QCoreApplication::applicationDirPath().toLocal8Bit());
        QCOMPARE(Updater::appImagePath(), "/opt/otro.AppImage");
        QCOMPARE(Updater::automatic(), !Updater::assetSuffix().isEmpty()); // encendidas de fábrica
        Updater::setAutomatic(false);
        QVERIFY(!Updater::automatic());
        QSettings().clear();
        qunsetenv("APPIMAGE");
        qunsetenv("APPDIR");
    }
    void autostartTurnsOnAndOff() {
        QTemporaryDir dir;
        qputenv("XDG_CONFIG_HOME", dir.path().toLocal8Bit()); // no tocar el inicio automático de quien corre la prueba
        QVERIFY(!Launcher::autostart());
        QVERIFY(Launcher::setAutostart(true, "/home/ana/100% \"$tienda/OpenPOS"));
        QFile f(dir.path() + "/autostart/OpenPOS.desktop");
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray exec = "Exec=\"/home/ana/100%% \\\\\"\\\\$tienda/OpenPOS\"\n";
        QVERIFY(f.readAll().contains(exec));
        QVERIFY(!Launcher::autostart()); // abre otro programa: se muestra apagado
        QVERIFY(Launcher::setAutostart(true, Launcher::program()));
        QVERIFY(Launcher::autostart());
        QVERIFY(Launcher::setAutostart(false, Launcher::program()));
        QVERIFY(!Launcher::autostart());
        QVERIFY(!f.exists());
    }
#endif
};

QTEST_GUILESS_MAIN(UpdaterTest)
#include "UpdaterTest.moc"
