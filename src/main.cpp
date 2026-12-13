#include <QApplication>
#include <QFile>
#include <QStyleFactory>
#include <QStandardPaths>
#include <QSettings>
#include "database/include/DatabaseManager.h"
#include "ui/include/LoginWindow.h"
#include "ui/include/MainWindow.h"
#include "services/include/SessionManager.h"
#include "ui/include/DatabaseDialog.h"
#include <QMessageBox>

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName("OpenPOS");
    app.setOrganizationName("OpenPOS");

    // Fusion + paleta clara fija: el tema oscuro/claro del sistema no altera la UI.
    app.setStyle(QStyleFactory::create("Fusion"));
    QPalette pal;
    pal.setColor(QPalette::Window, QColor("#f4f6f5"));
    pal.setColor(QPalette::WindowText, QColor("#1f2a24"));
    pal.setColor(QPalette::Base, Qt::white);
    pal.setColor(QPalette::AlternateBase, QColor("#fafcfb"));
    pal.setColor(QPalette::Text, QColor("#1f2a24"));
    pal.setColor(QPalette::Button, Qt::white);
    pal.setColor(QPalette::ButtonText, QColor("#1f2a24"));
    pal.setColor(QPalette::Highlight, QColor("#43a047"));
    pal.setColor(QPalette::HighlightedText, Qt::white);
    pal.setColor(QPalette::ToolTipBase, Qt::white);
    pal.setColor(QPalette::ToolTipText, QColor("#1f2a24"));
    pal.setColor(QPalette::PlaceholderText, QColor("#8a968f"));
    app.setPalette(pal);
    QFont font = app.font();
    font.setPointSizeF(10.5);
    app.setFont(font);
    QFile qss(":/style.qss");
    if (qss.open(QFile::ReadOnly)) app.setStyleSheet(QString::fromUtf8(qss.readAll()));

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
            "No se pudo abrir la base de datos:\n" + DatabaseManager::instance().lastError()
                + "\n\n¿Revisar la conexión?", QMessageBox::Retry | QMessageBox::Open | QMessageBox::Close);
        if (answer == QMessageBox::Close) return 1;
        if (answer == QMessageBox::Open) editDatabaseConnection(nullptr);
    }

    LoginWindow login;
    if (login.exec() != QDialog::Accepted) {
        return 0; // usuario canceló el inicio de sesión
    }

    auto *mainWindow = new MainWindow(); // se reemplaza al cambiar de usuario
    mainWindow->setAttribute(Qt::WA_DeleteOnClose);
    mainWindow->show();

    return app.exec();
}
