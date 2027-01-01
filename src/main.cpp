#include "ui/include/Theme.h"
#include "ui/include/Motion.h"
#include <QAbstractItemView>
#include <QApplication>
#include <QAction>
#include <QCalendarWidget>
#include <QComboBox>
#include <QDialog>
#include <QListWidget>
#include <QTextCharFormat>
#include <QStyledItemDelegate>
#include <QFile>
#include <QStandardPaths>
#include <QSettings>
#include <QTranslator>
#include <QLibraryInfo>
#include "database/include/DatabaseManager.h"
#include "ui/include/LoginWindow.h"
#include "ui/include/MainWindow.h"
#include "ui/include/SetupWizard.h"
#include "ui/include/WhatsNew.h"
#include "ui/include/ExpiryDialog.h"
#include "database/include/UserRepository.h"
#include <QTimer>
#include "services/include/SessionManager.h"
#include "services/include/ErrorLog.h"
#include "services/include/Updater.h"
#include "services/include/Launcher.h"
#include <QEventLoop>
#include <QLabel>
#include <QProcess>
#include <QStatusBar>
#include <QDebug>
#include "ui/include/DatabaseDialog.h"
#include <QDialogButtonBox>
#include <QMessageBox>
#include <QPushButton>
#include <QStyle>
#include <QDir>
#include <QFileInfo>
#include <cstdio>
#include <QAbstractButton>

// Manita en todos los botones, incluidos los de QMessageBox y QDialogButtonBox. Respeta un cursor puesto a mano.
class WidgetPolish : public QObject {
protected:
    bool eventFilter(QObject *obj, QEvent *event) override {
        if (event->type() == QEvent::Polish)
            if (auto *b = qobject_cast<QAbstractButton *>(obj); b && !b->testAttribute(Qt::WA_SetCursor))
                b->setCursor(Qt::PointingHandCursor);
        if (event->type() == QEvent::Paint || event->type() == QEvent::Show)
            if (auto *w = qobject_cast<QWidget *>(obj); w && w->isWindow() && (w->windowType() == Qt::Popup || qobject_cast<QDialog *>(w))) {
                if (event->type() == QEvent::Paint) Theme::paintFrost(w);
                else if (!event->spontaneous()) Theme::frost(w); // antes que Motion::appear, que le toma una foto
            }
        // spontaneous: al restaurarla el sistema, no al abrirla.
        if (event->type() == QEvent::Show && !event->spontaneous())
            if (auto *dialog = qobject_cast<QDialog *>(obj); dialog && dialog->isWindow()) {
                highlightAccept(dialog);
                widenShortButtons(dialog);
                Motion::appear(dialog);
            }
        // Menú de clic derecho de los campos: sin los íconos del escritorio, que no son los de la app.
        if (event->type() == QEvent::Polish && obj->objectName() == "qt_edit_menu")
            for (QAction *action : static_cast<QWidget *>(obj)->actions()) action->setIconVisibleInMenu(false);
        // El delegado de fábrica de las listas desplegables no hace caso a su ::item. Por view() y no por setItemDelegate(), que borra el anterior.
        if (event->type() == QEvent::Polish)
            if (auto *combo = qobject_cast<QComboBox *>(obj)) combo->view()->setItemDelegate(new QStyledItemDelegate(combo));
        // Una lista llenada antes de mostrarse, o al cambiar de diseño, midió sus filas con el estilo anterior: saldrían encimadas.
        if (event->type() == QEvent::Show || event->type() == QEvent::StyleChange)
            if (auto *list = qobject_cast<QListWidget *>(obj)) {
                if (event->type() == QEvent::Show) list->doItemsLayout();
                else QTimer::singleShot(0, list, &QListWidget::doItemsLayout); // durante el evento Qt aún mide con el anterior
            }
        // Calendario sin el número de semana ni los fines de semana en rojo de Qt.
        if (event->type() == QEvent::Polish)
            if (auto *calendar = qobject_cast<QCalendarWidget *>(obj)) {
                calendar->setVerticalHeaderFormat(QCalendarWidget::NoVerticalHeader);
                calendar->setAutoFillBackground(false); // en Glassmorfismo taparía el vidrio; en los demás ya tiene fondo su contenido
                for (const Qt::DayOfWeek day : {Qt::Saturday, Qt::Sunday}) calendar->setWeekdayTextFormat(day, {});
            }
        return false;
    }

private:
    // "Sí" y "No" no quedan angostos. A los de texto largo no se les pone mínimo: con uno, Qt podría encogerlos y cortarlo.
    static void widenShortButtons(QDialog *dialog) {
        constexpr int Width = 100;
        for (auto *box : dialog->findChildren<QDialogButtonBox *>())
            for (QAbstractButton *b : box->buttons())
                if (b->sizeHint().width() < Width) b->setMinimumWidth(Width);
    }
    // De color, el botón que acepta de avisos y diálogos. Si la pregunta propone No, ninguno: no hay que animar a decir que sí.
    static void highlightAccept(QDialog *dialog) {
        const auto *message = qobject_cast<QMessageBox *>(dialog);
        for (auto *box : dialog->findChildren<QDialogButtonBox *>())
            for (QAbstractButton *b : box->buttons()) {
                const auto role = box->buttonRole(b);
                if (role != QDialogButtonBox::AcceptRole && role != QDialogButtonBox::YesRole) continue;
                if (message && message->defaultButton() && message->defaultButton() != b) break;
                if (b->objectName().isEmpty() && !b->property("kind").isValid()) {
                    b->setObjectName("primary");
                    b->style()->unpolish(b); // la hoja de estilo no nota sola el cambio de nombre
                    b->style()->polish(b);
                }
                break; // uno por diálogo
            }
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
// En la carpeta de los automáticos, por partes (DatabaseManager::backupParts).
// Lo usan el respaldo automático, el botón Actualizar, el instalador de Windows y scripts/update.cmake antes de actualizar.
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
    const QString dir = app.arguments().at(2); // no argv: en Windows pierde los acentos de la ruta
    QString dest = dir, error;
    if (QDir(dir) == QDir(DatabaseManager::autoBackupDir())) error = DatabaseManager::backupParts(local, dir);
    // En la carpeta de la app se quedan los 10 más recientes de cada tipo; en otra no se borra nada.
    else error = DatabaseManager::backupTo(local, dir, QDir(dir) == QDir(QFileInfo(local).path() + "/backups") ? 10 : 0, &dest);
    if (!error.isEmpty()) {
        fprintf(stderr, "No se pudo respaldar la base: %s\n", qPrintable(error));
        return 1;
    }
    printf("Respaldo: %s\n", qPrintable(dest));
    return 0;
}

// Actualizaciones automáticas: al rato de abrir y cada 12 horas. La versión nueva se usa la próxima vez que se abra OpenPOS.
static void keepUpdated() {
    auto *updater = new Updater(qApp);
    auto *timer = new QTimer(qApp);
    const auto check = [updater] { if (Updater::automatic()) updater->start(OPENPOS_VERSION); };
    QObject::connect(updater, &Updater::failed, [](const QString &error) { qWarning() << "Actualización automática:" << error; });
    QObject::connect(updater, &Updater::ready, [timer](const QString &program) {
        timer->stop(); // ya está: buscar otra vez la bajaría de nuevo
#ifdef Q_OS_WIN
        Updater::installLater(program, OPENPOS_VERSION);
#else
        Q_UNUSED(program) // el AppImage ya se reemplazó
#endif
    });
    QObject::connect(timer, &QTimer::timeout, updater, check);
    timer->start(12 * 60 * 60 * 1000);
    QTimer::singleShot(60 * 1000, updater, check); // que no estorbe al abrir la caja
}

// El respaldo automático se hace al cerrar (backUpOnClose). Este es por si no se pudo: se apagó la computadora sin cerrar OpenPOS, o nunca se
// cierra. En otro proceso: puede tardar y la caja sigue vendiendo.
static void backUpIfMissed() {
    auto *process = new QProcess(qApp);
    process->setProcessChannelMode(QProcess::MergedChannels);
    const auto failed = [](const QString &error) {
        qWarning() << "Respaldo automático:" << error;
        for (QWidget *w : QApplication::topLevelWidgets())
            if (auto *window = qobject_cast<QMainWindow *>(w); window && window->isVisible())
                window->statusBar()->showMessage(QObject::tr("backup_auto_failed").arg(error.simplified()), 20000);
    };
    QObject::connect(process, &QProcess::errorOccurred, qApp, [process, failed](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) failed(process->errorString());
    });
    QObject::connect(process, &QProcess::finished, qApp, [process, failed](int code, QProcess::ExitStatus status) {
        const QString output = QString::fromLocal8Bit(process->readAll());
        if (status != QProcess::NormalExit || code != 0) failed(output);
    });
    const auto check = [process, failed] {
        if (process->state() != QProcess::NotRunning || !DatabaseManager::autoBackupDue()) return;
        if (const QString missing = DatabaseManager::missingBackupDir(); !missing.isEmpty()) return failed(missing);
        process->start(QCoreApplication::applicationFilePath(), {"--backup", DatabaseManager::autoBackupDir()});
    };
    auto *timer = new QTimer(qApp);
    QObject::connect(timer, &QTimer::timeout, qApp, check); // cada hora: si falló se reintenta, y si no se apaga nunca, ve que empezó otro día
    timer->start(60 * 60 * 1000);
    QTimer::singleShot(2 * 60 * 1000, qApp, check);
}

// Con la ventana ya cerrada; un letrero dice que falta poco, para que no se desconecte la USB.
static void backUpOnClose() {
    if (DatabaseManager::instance().isOffline()) return; // sin la central no hay qué copiar: se hará al volver a abrir
    QString error = DatabaseManager::missingBackupDir();
    if (error.isEmpty()) {
        QApplication::setQuitOnLastWindowClosed(false); // cerrar el letrero no corta el respaldo
        QLabel note(QObject::tr("backup_closing"));
        note.setWindowTitle("OpenPOS");
        note.setMargin(28);
        note.show();
        QProcess process;
        process.setProcessChannelMode(QProcess::MergedChannels);
        QEventLoop loop;
        QObject::connect(&process, &QProcess::finished, &loop, &QEventLoop::quit);
        QObject::connect(&process, &QProcess::errorOccurred, &loop, &QEventLoop::quit);
        process.start(QCoreApplication::applicationFilePath(), {"--backup", DatabaseManager::autoBackupDir()});
        if (process.state() != QProcess::NotRunning) loop.exec();
        if (process.error() == QProcess::FailedToStart) error = process.errorString();
        else if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) error = QString::fromLocal8Bit(process.readAll()).trimmed();
        else return;
    }
    qWarning() << "Respaldo automático:" << error;
    QMessageBox::warning(nullptr, "OpenPOS", QObject::tr("backup_auto_failed").arg(error));
}

// true si se abrió el instalador que quedó pendiente: él reabre OpenPOS al terminar.
static bool installPendingUpdate(const QString &dbPath) {
    const QString installer = Updater::takePending(OPENPOS_VERSION);
    if (installer.isEmpty() || !Updater::automatic()) return false;
    // El de cuando se descargó no lleva lo vendido después.
    if (QFile::exists(dbPath) || !DatabaseManager::central().host.isEmpty())
        if (const QString error = DatabaseManager::backupTo(dbPath, QFileInfo(dbPath).path() + "/backups", 10); !error.isEmpty()) {
            qWarning() << "No se actualizó, no se pudo respaldar:" << error;
            return false;
        }
    return QProcess::startDetached(installer, Updater::installerArgs());
}

// Los datos (base, respaldos) y la configuración (clave del escáner) solo los abre quien usa OpenPOS, no otras cuentas de la
// computadora. En la carpeta: cubre también los archivos que se creen después. En Windows ya están en la carpeta de cada usuario.
static void keepPrivate() {
#ifndef Q_OS_WIN
    for (const QString &file : {DatabaseManager::localPath(), QSettings().fileName()}) {
        const QString dir = QFileInfo(file).path();
        if (!QDir().mkpath(dir) || !QFile::setPermissions(dir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner))
            qWarning() << "No se pudo hacer privada la carpeta" << dir;
    }
#endif
}

int main(int argc, char *argv[]) {
    if (argc > 1 && QByteArray(argv[1]) == "--backup") return backup(argc, argv);
    QApplication app(argc, argv);
    app.setApplicationName("OpenPOS");
    app.setOrganizationName("OpenPOS");
    app.setDesktopFileName("OpenPOS"); // Wayland: el ícono de la ventana es el de OpenPOS.desktop
    ErrorLog::install(QFileInfo(DatabaseManager::localPath()).path() + "/errores.log", OPENPOS_VERSION);
    keepPrivate();
    static WidgetPolish widgetPolish;
    app.installEventFilter(&widgetPolish);

    installTexts();

    // Fusion + paleta propia: el tema oscuro/claro del sistema no altera la UI; el tema lo elige el admin.
    app.setStyle(Theme::createStyle());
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
    if (installPendingUpdate(dbPath)) return 0;
    // Sin base (p. ej. el servidor central apagado): ofrecer corregir la conexión en vez de cerrar sin decir nada.
    while (!DatabaseManager::instance().open(dbPath)) {
        const auto answer = QMessageBox::critical(nullptr, "OpenPOS",
            QObject::tr("app_could_not_open_database") + DatabaseManager::instance().lastError()
                + QObject::tr("app_check_connection"), QMessageBox::Retry | QMessageBox::Open | QMessageBox::Close);
        if (answer == QMessageBox::Close) return 1;
        if (answer == QMessageBox::Open) editDatabaseConnection(nullptr);
    }

    const bool firstRun = !UserRepository::hasAdmin(); // antes de entrar: ahí se crea
    QString productsCsv; // elegido en la bienvenida
    if (firstRun) {
        const SetupWizard::Result result = SetupWizard::run(&productsCsv);
        if (result == SetupWizard::Result::Restart) QProcess::startDetached(Launcher::program(), {});
        if (result != SetupWizard::Result::Ready) return 0;
    } else if (LoginWindow login; login.exec() != QDialog::Accepted) {
        return 0; // usuario canceló el inicio de sesión
    }

    auto *mainWindow = new MainWindow(); // se reemplaza al cambiar de usuario
    mainWindow->setAttribute(Qt::WA_DeleteOnClose);
    mainWindow->showFullScreen(); // sin barra de título: se sale con ✕, arriba a la derecha

    QTimer::singleShot(0, mainWindow, [mainWindow, firstRun] { WhatsNew::showIfUpdated(mainWindow, firstRun); }); // con la ventana ya a la vista
    if (!productsCsv.isEmpty()) QTimer::singleShot(0, mainWindow, [mainWindow, productsCsv] { mainWindow->importProducts(productsCsv); });

    keepUpdated();
    backUpIfMissed();
    QTimer expiry; // seguido: si había una ventana abierta se reintenta, y si no se apaga nunca, ve que empezó otro día
    QObject::connect(&expiry, &QTimer::timeout, qApp, checkExpirations);
    expiry.start(5 * 60 * 1000);
    QTimer::singleShot(20 * 1000, qApp, checkExpirations);
    const int code = app.exec();
    if (code == Launcher::Restarting) return 0;
    backUpOnClose();
    return code;
}
