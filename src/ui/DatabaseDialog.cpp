#include "include/Theme.h"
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
    dlg.setWindowTitle(QObject::tr("common_database"));
    auto *lay = new QVBoxLayout(&dlg);

    auto *mode = new QComboBox();
    mode->setCursor(Qt::PointingHandCursor);
    mode->addItem(QObject::tr("database_computer"));
    mode->addItem(QObject::tr("database_central_database_several_registers"));
    auto *host = new QLineEdit(current.host);
    host->setPlaceholderText(QObject::tr("database_server_ip_hint"));
    auto *port = new QSpinBox();
    port->setCursor(Qt::PointingHandCursor);
    port->setRange(1, 65535);
    port->setValue(current.port);
    auto *name = new QLineEdit(current.name);
    auto *user = new QLineEdit(current.user);
    auto *password = new QLineEdit(current.password);
    password->setEchoMode(QLineEdit::Password);

    auto *form = new QFormLayout();
    form->addRow(QObject::tr("database_data"), mode);
    form->addRow(QObject::tr("database_server"), host);
    form->addRow(QObject::tr("common_port"), port);
    form->addRow(QObject::tr("database_database"), name);
    form->addRow(QObject::tr("common_user"), user);
    form->addRow(QObject::tr("common_password"), password);
    lay->addLayout(form);
    auto *hint = Theme::help(QObject::tr("database_brief"), QObject::tr("database_all_registers_same_central_database"));
    lay->addWidget(hint);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    auto *testBtn = buttons->addButton(QObject::tr("database_test_connection"), QDialogButtonBox::ActionRole);
    auto *migrateBtn = buttons->addButton(QObject::tr("database_migrate_data_computer"), QDialogButtonBox::ActionRole);
    migrateBtn->setToolTip(QObject::tr("database_copies_computer_pos_db_empty"));
    auto *prepareBtn = buttons->addButton(QObject::tr("database_prepare_server_more"), QDialogButtonBox::ActionRole);
    prepareBtn->setToolTip(QObject::tr("database_computer_where_postgresql_runs_enables"));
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
            QMessageBox::warning(&dlg, QObject::tr("database_connection"), QObject::tr("database_could_not_connect") + error);
            return false;
        }
        const QByteArray pem = cert.toPem();
        if (pem == trustedCert) return true;
        const QString question = QString(trustedCert.isEmpty()
            ? QObject::tr("database_server_certificate_fingerprint_compare_one")
            : QObject::tr("database_server_certificate_changed_new_fingerprint")).arg(DatabaseManager::fingerprint(cert));
        if (QMessageBox::question(&dlg, QObject::tr("database_server_certificate"), question) != QMessageBox::Yes) return false;
        trustedCert = pem;
        return true;
    };

    QObject::connect(testBtn, &QPushButton::clicked, &dlg, [&] {
        if (!confirmServer()) return;
        const QString error = DatabaseManager::testConnection(read());
        if (error.isEmpty()) QMessageBox::information(&dlg, QObject::tr("database_connection"), QObject::tr("database_connection_ok"));
        else QMessageBox::warning(&dlg, QObject::tr("database_connection"), QObject::tr("database_could_not_connect") + error);
    });
    QObject::connect(migrateBtn, &QPushButton::clicked, &dlg, [&] {
        if (!confirmServer()) return;
        const DbConnection c = read();
        if (QMessageBox::question(&dlg, QObject::tr("database_migrate_data"),
                QObject::tr("database_users_products_photos_sales_returns")
                    .arg(c.host)) != QMessageBox::Yes)
            return;
        QApplication::setOverrideCursor(Qt::WaitCursor);
        int rows = 0;
        const QString error = DatabaseManager::migrateToCentral(DatabaseManager::localPath(), c, &rows);
        QApplication::restoreOverrideCursor();
        if (!error.isEmpty()) {
            QMessageBox::warning(&dlg, QObject::tr("database_migrate_data"), QObject::tr("database_nothing_migrated") + error);
            return;
        }
        QMessageBox::information(&dlg, QObject::tr("database_migrate_data"),
            QObject::tr("database_done_records_copied_press_save").arg(rows));
    });
    // Una sola vez, en la computadora del servidor: lo deja cifrado sin consola (Windows o Linux).
    QObject::connect(prepareBtn, &QPushButton::clicked, &dlg, [&] {
        const DbConnection c = read();
        if (c.name.isEmpty() || c.user.isEmpty()) {
            QMessageBox::warning(&dlg, QObject::tr("database_prepare_server"), QObject::tr("database_first_enter_database_registers_user"));
            return;
        }
        QDialog ask(&dlg);
        ask.setWindowTitle(QObject::tr("database_prepare_server"));
        auto *askLay = new QVBoxLayout(&ask);
        auto *info = new QLabel(QObject::tr("database_computer_where_postgresql_installed_server"));
        info->setWordWrap(true);
        askLay->addWidget(info);
        auto *superUser = new QLineEdit("postgres");
        auto *superPass = new QLineEdit();
        superPass->setEchoMode(QLineEdit::Password);
        QString ip = ScannerServer::localIp();
        auto *network = new QLineEdit(ip.section('.', 0, 2) + ".0/24");
        auto *askForm = new QFormLayout();
        askForm->addRow(QObject::tr("database_postgresql_administrator"), superUser);
        askForm->addRow(QObject::tr("database_password"), superPass);
        askForm->addRow(QObject::tr("database_registers_network"), network);
        askLay->addLayout(askForm);
        auto *askButtons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        askButtons->button(QDialogButtonBox::Ok)->setText(QObject::tr("database_prepare"));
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
            QMessageBox::warning(&dlg, QObject::tr("database_prepare_server"), QObject::tr("database_not_finished") + res.error);
            return;
        }
        trustedCert = res.serverCert; // lo acabamos de crear: esta caja no necesita confirmarlo
        QMessageBox::information(&dlg, QObject::tr("database_prepare_server"), QObject::tr("database_done_server_accepts_encrypted_connections")
            .arg(req.network,
                 res.needsRestart ? QObject::tr("database_one_step_left_restart_postgresql")
                                  : QString(),
                 res.fingerprint, QString::number(req.port), res.hbaBackup));
    });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, [&] {
        const DbConnection c = read();
        if (mode->currentIndex() == 1 && (c.host.isEmpty() || c.name.isEmpty() || c.user.isEmpty())) {
            QMessageBox::warning(&dlg, QObject::tr("database_missing_data"), QObject::tr("database_enter_server_database_user"));
            return;
        }
        if (mode->currentIndex() == 1 && !confirmServer()) return;
        dlg.accept();
    });

    if (dlg.exec() != QDialog::Accepted) return false;
    DatabaseManager::saveCentral(read());
    return true;
}
