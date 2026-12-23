#include "include/Launcher.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>

QString Launcher::runningAppImage() {
    // APPIMAGE se hereda: si otro AppImage (una terminal, un editor) abrió OpenPOS, apunta a ese programa y no a este.
    const QString mount = qEnvironmentVariable("APPDIR"), file = qEnvironmentVariable("APPIMAGE");
    return !mount.isEmpty() && QCoreApplication::applicationFilePath().startsWith(mount + "/") ? file : QString();
}

QString Launcher::program() {
    const QString appImage = runningAppImage();
    return appImage.isEmpty() ? QCoreApplication::applicationFilePath() : appImage;
}

#ifdef Q_OS_WIN
static const char *RunKey = "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static QString command(const QString &program) { return "\"" + QDir::toNativeSeparators(program) + "\""; }

bool Launcher::createShortcut(const QString &program) {
    const QString link = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation) + "/OpenPOS.lnk";
    QFile::remove(link); // el de una instalación anterior
    return QFile::link(program, link);
}

bool Launcher::autostart() { return QSettings(RunKey, QSettings::NativeFormat).value("OpenPOS").toString() == command(program()); }

bool Launcher::setAutostart(bool on, const QString &program) {
    QSettings run(RunKey, QSettings::NativeFormat);
    if (on) run.setValue("OpenPOS", command(program));
    else run.remove("OpenPOS");
    run.sync();
    return run.status() == QSettings::NoError;
}
#else
static QByteArray desktopEntry(QString program) {
    // Reglas de Exec= en .desktop: %% es un % y, entre comillas, " ` $ llevan diagonal (doble dentro del archivo).
    program.replace("%", "%%").replace(QRegularExpression("([\"`$])"), "\\\\\\1");
    return QString("[Desktop Entry]\nType=Application\nName=OpenPOS\nComment=Punto de venta\nExec=\"" + program
                   + "\"\nIcon=OpenPOS\nCategories=Office;Finance;\nTerminal=false\n").toUtf8();
}

static bool writeEntry(const QString &dir, const QString &program) {
    QDir().mkpath(dir);
    QFile f(dir + "/OpenPOS.desktop");
    const QByteArray data = desktopEntry(program);
    return f.open(QIODevice::WriteOnly) && f.write(data) == data.size() && f.flush();
}

static QString autostartDir() { return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/autostart"; }

bool Launcher::createShortcut(const QString &program) {
    const QString share = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    const QString icons = share + "/icons/hicolor/scalable/apps";
    QDir().mkpath(icons);
    QFile::copy(":/icon.svg", icons + "/OpenPOS.svg"); // si ya está, se queda
    return writeEntry(share + "/applications", program);
}

bool Launcher::autostart() {
    QFile f(autostartDir() + "/OpenPOS.desktop");
    return f.open(QIODevice::ReadOnly) && f.readAll() == desktopEntry(program());
}

bool Launcher::setAutostart(bool on, const QString &program) {
    if (on) return writeEntry(autostartDir(), program);
    const QString file = autostartDir() + "/OpenPOS.desktop";
    return !QFile::exists(file) || QFile::remove(file);
}
#endif
