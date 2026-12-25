#include "ui/include/Theme.h"
#include <QApplication>
#include <QFile>
#include <QStyleFactory>
#include <QStandardPaths>
#include <QSettings>
#include <QTranslator>
#include <QLibraryInfo>
#include "database/include/DatabaseManager.h"
#include "ui/include/LoginWindow.h"
#include "ui/include/MainWindow.h"
#include "ui/include/WhatsNew.h"
#include "database/include/UserRepository.h"
#include <QTimer>
#include "services/include/SessionManager.h"
#include "ui/include/DatabaseDialog.h"
#include <QMessageBox>
#include <QDir>
#include <QFileInfo>
#include <cstdio>
#include <QAbstractButton>

// Manita en todos los botones, incluidos los de QMessageBox y QDialogButtonBox. Respeta un cursor puesto a mano.
class ButtonCursor : public QObject {
protected:
    bool eventFilter(QObject *obj, QEvent *event) override {
        if (event->type() == QEvent::Polish)
            if (auto *b = qobject_cast<QAbstractButton *>(obj); b && !b->testAttribute(Qt::WA_SetCursor))
                b->setCursor(Qt::PointingHandCursor);
        return false;
    }
};

// Idioma (Configuración → Idioma, por computadora). En el código cada texto es una clave (common_cancel).
// El español va siempre debajo: si a otro idioma le falta una clave, se ve en español y no la clave.
static void installTexts() {
    const QString language = QSettings().value("ui/language", "es").toString();
    static QTranslator spanish, appTranslator, qtTranslator;
    if (spanish.load(":/i18n/openpos_es")) QCoreApplication::installTranslator(&spanish);
    if (language != "es" && appTranslator.load(":/i18n/openpos_" + language)) QCoreApplication::installTranslator(&appTranslator);
    if (qtTranslator.load("qtbase_" + language, QLibraryInfo::path(QLibraryInfo::TranslationsPath))) // botones Sí/No de Qt
        QCoreApplication::installTranslator(&qtTranslator);
}

// OpenPOS --backup <carpeta>: respalda la base en uso sin abrir ventanas y escribe la ruta del respaldo.
// Lo usan el botón Actualizar, el instalador de Windows y scripts/update.cmake antes de actualizar.
static int backup(int argc, char *argv[]) {
    QCoreApplication app(argc, argv);
    app.setApplicationName("OpenPOS");
    app.setOrganizationName("OpenPOS");
    installTexts();
    if (argc < 3) {
        fprintf(stderr, "Uso: OpenPOS --backup <carpeta>\n");
        return 2;
    }
    const bool central = !DatabaseManager::central().host.isEmpty();
    const QString local = DatabaseManager::localPath();
    if (!central && !QFile::exists(local)) return 0; // aún no hay datos
    const QString dir = QString::fromLocal8Bit(argv[2]);
    // En la carpeta de la app se quedan los 10 más recientes de cada tipo; en otra no se borra nada.
    const int keep = QDir(dir) == QDir(QFileInfo(local).path() + "/backups") ? 10 : 0;
    QString dest;
    const QString error = DatabaseManager::backupTo(local, dir, keep, &dest);
    if (!error.isEmpty()) {
        fprintf(stderr, "No se pudo respaldar la base: %s\n", qPrintable(error));
        return 1;
    }
    printf("Respaldo: %s\n", qPrintable(dest));
    return 0;
}

int main(int argc, char *argv[]) {
    if (argc > 1 && QByteArray(argv[1]) == "--backup") return backup(argc, argv);
    QApplication app(argc, argv);
    app.setApplicationName("OpenPOS");
    app.setOrganizationName("OpenPOS");
    app.setDesktopFileName("OpenPOS"); // Wayland: el ícono de la ventana es el de OpenPOS.desktop
    static ButtonCursor buttonCursor;
    app.installEventFilter(&buttonCursor);

    installTexts();

    // Fusion + paleta propia: el tema oscuro/claro del sistema no altera la UI; el tema lo elige el admin.
    app.setStyle(QStyleFactory::create("Fusion"));
    QFont font = app.font();
    font.setPointSizeF(10.5);
    app.setFont(font);
    Theme::apply(Theme::current());

    QString dataRoot = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    QString dbPath = DatabaseManager::localPath();
    // Versiones viejas: la app se llamaba QtPOS, y antes aún usaba pos.db en la carpeta de trabajo.
    // Se copia una vez (el original no se toca).
    for (const QString &old : {dataRoot + "/QtPOS/pos.db", QString("pos.db")})
        if (!QFile::exists(dbPath) && QFile::exists(old)) QFile::copy(old, dbPath);
    // Igual con la clave del escáner, para que el teléfono siga conectando.
    QSettings settings;
    if (!settings.contains("scanner/key")) {
        QString oldKey = QSettings("QtPOS", "QtPOS").value("scanner/key").toString();
        if (!oldKey.isEmpty()) settings.setValue("scanner/key", oldKey);
    }
    // Sin base (p. ej. el servidor central apagado): ofrecer corregir la conexión en vez de cerrar sin decir nada.
    while (!DatabaseManager::instance().open(dbPath)) {
        const auto answer = QMessageBox::critical(nullptr, "OpenPOS",
            QObject::tr("app_could_not_open_database") + DatabaseManager::instance().lastError()
                + QObject::tr("app_check_connection"), QMessageBox::Retry | QMessageBox::Open | QMessageBox::Close);
        if (answer == QMessageBox::Close) return 1;
        if (answer == QMessageBox::Open) editDatabaseConnection(nullptr);
    }

    const bool firstRun = !UserRepository::hasAdmin(); // antes de entrar: ahí se crea
    LoginWindow login;
    if (login.exec() != QDialog::Accepted) {
        return 0; // usuario canceló el inicio de sesión
    }

    auto *mainWindow = new MainWindow(); // se reemplaza al cambiar de usuario
    mainWindow->setAttribute(Qt::WA_DeleteOnClose);
    mainWindow->showFullScreen(); // sin barra de título: se sale con ✕, arriba a la derecha

    QTimer::singleShot(0, mainWindow, [mainWindow, firstRun] { WhatsNew::showIfUpdated(mainWindow, firstRun); }); // con la ventana ya a la vista

    return app.exec();
}
