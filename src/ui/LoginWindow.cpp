#include "include/Theme.h"
#include "include/LoginWindow.h"
#include "include/DatabaseDialog.h"
#include "../database/include/DatabaseManager.h"
#include <QMessageBox>
#include "../database/include/UserRepository.h"
#include "../services/include/SessionManager.h"
#include "../database/include/StoreConfigRepository.h"
#include <QVBoxLayout>
#include <QFormLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QLabel>

LoginWindow::LoginWindow(QWidget *parent) : QDialog(parent) {
    StoreConfig cfg = StoreConfigRepository::load();
    setWindowTitle(cfg.storeName + QObject::tr(" - Iniciar sesión"));
    setFixedSize(380, 340);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 24);
    layout->setSpacing(12);

    auto *title = new QLabel(cfg.storeName);
    title->setAlignment(Qt::AlignCenter);
    QFont f = title->font();
    f.setPointSize(18);
    f.setBold(true);
    title->setFont(f);
    layout->addWidget(title);

    auto *form = new QFormLayout();
    m_userEdit = new QLineEdit();
    m_passEdit = new QLineEdit();
    m_passEdit->setEchoMode(QLineEdit::Password);
    form->addRow(QObject::tr("Usuario:"), m_userEdit);
    form->addRow(QObject::tr("Contraseña:"), m_passEdit);
    layout->addLayout(form);

    m_errorLabel = new QLabel();
    m_errorLabel->setObjectName("error");
    layout->addWidget(m_errorLabel);

    auto *loginBtn = new QPushButton(Theme::icon("login-w"), QObject::tr("Entrar"));
    loginBtn->setObjectName("primary");
    layout->addWidget(loginBtn);
    connect(loginBtn, &QPushButton::clicked, this, &LoginWindow::onLoginClicked);
    connect(m_passEdit, &QLineEdit::returnPressed, this, &LoginWindow::onLoginClicked);

    auto *dbBtn = new QPushButton(DatabaseManager::instance().isCentral() ? QObject::tr("Base central: ") + DatabaseManager::central().host
                                                                          : QObject::tr("Datos en esta computadora"));
    dbBtn->setFlat(true);
    dbBtn->setCursor(Qt::PointingHandCursor);
    dbBtn->setToolTip(QObject::tr("Cambiar a la base central que comparten varias cajas"));
    layout->addWidget(dbBtn);
    connect(dbBtn, &QPushButton::clicked, this, [this] {
        if (!editDatabaseConnection(this)) return;
        QMessageBox::information(this, QObject::tr("Base de datos"), QObject::tr("Guardado. Vuelve a abrir OpenPOS para usar la nueva conexión."));
        reject(); // cierra la app: la conexión se elige al arrancar
    });
}

void LoginWindow::onLoginClicked() {
    auto userOpt = UserRepository::authenticate(m_userEdit->text().trimmed(), m_passEdit->text());
    if (!userOpt.has_value()) {
        m_errorLabel->setText(QObject::tr("Usuario o contraseña incorrectos, o usuario deshabilitado."));
        return;
    }
    if (!userOpt->canLogIn()) {
        m_errorLabel->setText(QObject::tr("Tu rol solo usa la app del teléfono (cocina), no el POS."));
        return;
    }
    SessionManager::instance().login(userOpt.value());
    accept();
}
