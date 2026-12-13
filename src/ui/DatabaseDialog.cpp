#include "include/DatabaseDialog.h"
#include "../database/include/DatabaseManager.h"
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QVBoxLayout>
#include <QComboBox>
#include <QLineEdit>
#include <QSpinBox>
#include <QPushButton>
#include <QLabel>
#include <QMessageBox>
#include <QApplication>
#include "../services/include/ServerEncryption.h"
#include "../services/include/ScannerServer.h"
#include <QSslCertificate>

bool editDatabaseConnection(QWidget *parent) {
    const DbConnection current = DatabaseManager::central();
    QDialog dlg(parent);
    dlg.setWindowTitle("Base de datos");
    auto *lay = new QVBoxLayout(&dlg);

    auto *mode = new QComboBox();
    mode->addItem("Solo esta computadora");
    mode->addItem("Base central (varias cajas)");
    auto *host = new QLineEdit(current.host);
    host->setPlaceholderText("IP del servidor, ej. 192.168.1.10");
    auto *port = new QSpinBox();
    port->setRange(1, 65535);
    port->setValue(current.port);
    auto *name = new QLineEdit(current.name);
    auto *user = new QLineEdit(current.user);
    auto *password = new QLineEdit(current.password);
    password->setEchoMode(QLineEdit::Password);

    auto *form = new QFormLayout();
    form->addRow("Datos en:", mode);
    form->addRow("Servidor:", host);
    form->addRow("Puerto:", port);
    form->addRow("Base de datos:", name);
    form->addRow("Usuario:", user);
    form->addRow("Contraseña:", password);
    lay->addLayout(form);
    auto *hint = new QLabel("Todas las cajas con la misma base central comparten productos, existencias, "
                            "usuarios, ventas y cortes. Los datos de \"solo esta computadora\" no se copian.");
    hint->setWordWrap(true);
    lay->addWidget(hint);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    auto *testBtn = buttons->addButton("Probar conexión", QDialogButtonBox::ActionRole);
    auto *migrateBtn = buttons->addButton("Migrar datos de esta computadora", QDialogButtonBox::ActionRole);
    migrateBtn->setToolTip("Copia el pos.db de esta computadora a una base central vacía");
    auto *prepareBtn = buttons->addButton("Preparar servidor…", QDialogButtonBox::ActionRole);
    prepareBtn->setToolTip("En la computadora donde está PostgreSQL: activa el cifrado y deja entrar a las cajas de la red");
    lay->addWidget(buttons);

    // Certificado del servidor en el que el usuario confió al ver su huella; cambia si cambia el servidor.
    QByteArray trustedCert = current.serverCert;
    auto read = [&] {
        DbConnection c;
        c.serverCert = trustedCert;
        if (mode->currentIndex() == 0) return c; // host vacío = esta computadora
        c.host = host->text().trimmed();
        c.port = port->value();
        c.name = name->text().trimmed();
        c.user = user->text().trimmed();
        c.password = password->text();
        return c;
    };
    auto setCentral = [&](int i) {
        for (QWidget *w : {static_cast<QWidget *>(host), static_cast<QWidget *>(port), static_cast<QWidget *>(name),
                           static_cast<QWidget *>(user), static_cast<QWidget *>(password), static_cast<QWidget *>(testBtn),
                           static_cast<QWidget *>(migrateBtn), static_cast<QWidget *>(prepareBtn)})
            w->setEnabled(i == 1);
    };
    QObject::connect(mode, &QComboBox::currentIndexChanged, &dlg, setCentral);
    mode->setCurrentIndex(current.host.isEmpty() ? 0 : 1);
    setCentral(mode->currentIndex());

    // Como la primera conexión SSH: se muestra la huella del servidor para compararla con la que dio el servidor
    // (ver README). Si coincide con la ya confirmada no se pregunta otra vez.
    auto confirmServer = [&]() -> bool {
        QString error;
        const QSslCertificate cert = DatabaseManager::fetchServerCertificate(host->text().trimmed(), port->value(), &error);
        if (cert.isNull()) {
            QMessageBox::warning(&dlg, "Conexión", "No se pudo conectar:\n" + error);
            return false;
        }
        const QByteArray pem = cert.toPem();
        if (pem == trustedCert) return true;
        const QString question = QString(trustedCert.isEmpty()
            ? "Huella del certificado del servidor:\n\n%1\n\nCompárala con la que muestra el servidor "
              "(comando en el README). ¿Coinciden?"
            : "¡El certificado del servidor CAMBIÓ!\n\nHuella nueva:\n%1\n\nSi nadie lo cambió a propósito, alguien "
              "podría estar haciéndose pasar por el servidor. ¿Confiar en el nuevo?").arg(DatabaseManager::fingerprint(cert));
        if (QMessageBox::question(&dlg, "Certificado del servidor", question) != QMessageBox::Yes) return false;
        trustedCert = pem;
        return true;
    };

    QObject::connect(testBtn, &QPushButton::clicked, &dlg, [&] {
        if (!confirmServer()) return;
        const QString error = DatabaseManager::testConnection(read());
        if (error.isEmpty()) QMessageBox::information(&dlg, "Conexión", "Conexión correcta.");
        else QMessageBox::warning(&dlg, "Conexión", "No se pudo conectar:\n" + error);
    });
    QObject::connect(migrateBtn, &QPushButton::clicked, &dlg, [&] {
        if (!confirmServer()) return;
        const DbConnection c = read();
        if (QMessageBox::question(&dlg, "Migrar datos",
                QString("Se copiarán usuarios, productos con fotos, ventas, devoluciones, cortes, entradas de inventario "
                        "y la configuración de la tienda de esta computadora a la base central en %1.\n\n"
                        "La base central debe estar vacía. El pos.db de esta computadora no se modifica.\n\n¿Continuar?")
                    .arg(c.host)) != QMessageBox::Yes)
            return;
        QApplication::setOverrideCursor(Qt::WaitCursor);
        int rows = 0;
        const QString error = DatabaseManager::migrateToCentral(DatabaseManager::localPath(), c, &rows);
        QApplication::restoreOverrideCursor();
        if (!error.isEmpty()) {
            QMessageBox::warning(&dlg, "Migrar datos", "No se migró nada:\n" + error);
            return;
        }
        QMessageBox::information(&dlg, "Migrar datos",
            QString("Listo: se copiaron %1 registros.\nToca Guardar para que esta caja use la base central.").arg(rows));
    });
    // Una sola vez, en la computadora del servidor: lo deja cifrado sin consola (Windows o Linux).
    QObject::connect(prepareBtn, &QPushButton::clicked, &dlg, [&] {
        const DbConnection c = read();
        if (c.name.isEmpty() || c.user.isEmpty()) {
            QMessageBox::warning(&dlg, "Preparar servidor", "Escribe primero la base de datos y el usuario de las cajas.");
            return;
        }
        QDialog ask(&dlg);
        ask.setWindowTitle("Preparar servidor");
        auto *askLay = new QVBoxLayout(&ask);
        auto *info = new QLabel("Hazlo en la computadora donde está instalado PostgreSQL, con Servidor = localhost. "
                                "Crea un certificado propio (gratis), activa el cifrado y deja entrar a las cajas de tu red "
                                "solo con conexión cifrada.");
        info->setWordWrap(true);
        askLay->addWidget(info);
        auto *superUser = new QLineEdit("postgres");
        auto *superPass = new QLineEdit();
        superPass->setEchoMode(QLineEdit::Password);
        QString ip = ScannerServer::localIp();
        auto *network = new QLineEdit(ip.section('.', 0, 2) + ".0/24");
        auto *askForm = new QFormLayout();
        askForm->addRow("Administrador de PostgreSQL:", superUser);
        askForm->addRow("Su contraseña:", superPass);
        askForm->addRow("Red de las cajas:", network);
        askLay->addLayout(askForm);
        auto *askButtons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        askButtons->button(QDialogButtonBox::Ok)->setText("Preparar");
        QObject::connect(askButtons, &QDialogButtonBox::accepted, &ask, &QDialog::accept);
        QObject::connect(askButtons, &QDialogButtonBox::rejected, &ask, &QDialog::reject);
        askLay->addWidget(askButtons);
        if (ask.exec() != QDialog::Accepted) return;

        ServerEncryption::Request req;
        req.host = c.host.isEmpty() ? "localhost" : c.host;
        req.port = c.port;
        req.superUser = superUser->text().trimmed();
        req.password = superPass->text();
        req.network = network->text().trimmed();
        req.database = c.name;
        req.dbUser = c.user;
        QApplication::setOverrideCursor(Qt::WaitCursor);
        const ServerEncryption::Result res = ServerEncryption::setup(req);
        QApplication::restoreOverrideCursor();
        if (!res.error.isEmpty()) {
            QMessageBox::warning(&dlg, "Preparar servidor", "No se terminó:\n" + res.error);
            return;
        }
        trustedCert = res.serverCert; // lo acabamos de crear: esta caja no necesita confirmarlo
        QMessageBox::information(&dlg, "Preparar servidor", QString(
            "Listo: el servidor solo acepta conexiones cifradas desde %1.\n\n"
            "%2"
            "Huella del certificado (confírmala en cada caja al tocar Probar conexión; anótala o toma foto):\n%3\n\n"
            "Permite el puerto %4 en el firewall de esta computadora solo para la red local.\n"
            "Copia de la configuración anterior: %5")
            .arg(req.network,
                 res.needsRestart ? "FALTA UN PASO: reinicia el servicio de PostgreSQL para que escuche en la red "
                                    "(Windows: Servicios → postgresql → Reiniciar; Linux: sudo systemctl restart postgresql).\n\n"
                                  : QString(),
                 res.fingerprint, QString::number(req.port), res.hbaBackup));
    });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, [&] {
        const DbConnection c = read();
        if (mode->currentIndex() == 1 && (c.host.isEmpty() || c.name.isEmpty() || c.user.isEmpty())) {
            QMessageBox::warning(&dlg, "Faltan datos", "Escribe el servidor, la base de datos y el usuario.");
            return;
        }
        if (mode->currentIndex() == 1 && !confirmServer()) return;
        dlg.accept();
    });

    if (dlg.exec() != QDialog::Accepted) return false;
    DatabaseManager::saveCentral(read());
    return true;
}
