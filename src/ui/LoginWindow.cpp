#include "include/Theme.h"
#include "include/LoginWindow.h"
#include "include/DatabaseDialog.h"
#include "../database/include/DatabaseManager.h"
#include <QMessageBox>
#include "../database/include/UserRepository.h"
#include "../services/include/SessionManager.h"
#include "../services/include/TelegramService.h"
#include "../database/include/StoreConfigRepository.h"
#include <QVBoxLayout>
#include <QFormLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QLabel>

LoginWindow::LoginWindow(QWidget *parent) : QDialog(parent) {
    StoreConfig cfg = StoreConfigRepository::load();
    setWindowTitle(cfg.storeName + QObject::tr("login_sign"));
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
    form->addRow(QObject::tr("common_user"), m_userEdit);
    form->addRow(QObject::tr("common_password"), m_passEdit);
    layout->addLayout(form);

    m_errorLabel = new QLabel();
    m_errorLabel->setObjectName("error");
    layout->addWidget(m_errorLabel);

    auto *loginBtn = new QPushButton(Theme::icon("login-w"), QObject::tr("common_sign_in_button"));
    loginBtn->setObjectName("primary");
    layout->addWidget(loginBtn);
    connect(loginBtn, &QPushButton::clicked, this, &LoginWindow::onLoginClicked);
    connect(m_passEdit, &QLineEdit::returnPressed, this, &LoginWindow::onLoginClicked);

    auto *dbBtn = new QPushButton(DatabaseManager::instance().isCentral() ? QObject::tr("login_central_database") + DatabaseManager::central().host
                                                                          : QObject::tr("login_data_computer"));
    dbBtn->setFlat(true);
    dbBtn->setCursor(Qt::PointingHandCursor);
    dbBtn->setToolTip(QObject::tr("login_switch_central_database_shared_several"));
    layout->addWidget(dbBtn);
    connect(dbBtn, &QPushButton::clicked, this, [this] {
        if (!editDatabaseConnection(this)) return;
        QMessageBox::information(this, QObject::tr("common_database"), QObject::tr("login_saved_reopen_openpos_use_new"));
        reject(); // cierra la app: la conexión se elige al arrancar
    });
}

void LoginWindow::onLoginClicked() {
    QString error;
    auto userOpt = UserRepository::authenticateHere(m_userEdit->text().trimmed(), m_passEdit->text(), &error);
    if (!userOpt.has_value()) {
        m_errorLabel->setText(error);
        return;
    }
    if (!userOpt->canLogIn()) {
        m_errorLabel->setText(QObject::tr("login_role_uses_phone_app_kitchen"));
        return;
    }
    SessionManager::instance().login(userOpt.value());
    TelegramService::notifyAdminLogin(*userOpt);
    accept();
}
