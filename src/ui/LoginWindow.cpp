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
    // Sin administrador (primera vez): no hay usuario de fábrica, se crea aquí.
    m_firstRun = !UserRepository::hasAdmin();
    setWindowTitle(cfg.storeName + (m_firstRun ? QObject::tr("login_welcome") : QObject::tr("login_sign")));
    setFixedSize(m_firstRun ? 440 : 380, m_firstRun ? 470 : 340);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 24);
    layout->setSpacing(12);

    auto *title = new QLabel(m_firstRun ? QObject::tr("login_welcome_openpos") : cfg.storeName);
    title->setAlignment(Qt::AlignCenter);
    QFont f = title->font();
    f.setPointSize(18);
    f.setBold(true);
    title->setFont(f);
    layout->addWidget(title);
    if (m_firstRun) {
        auto *intro = new QLabel(QObject::tr("login_create_administrator_user_set_up"));
        intro->setWordWrap(true);
        layout->addWidget(intro);
    }

    auto *form = new QFormLayout();
    m_userEdit = new QLineEdit();
    m_passEdit = new QLineEdit();
    m_passEdit->setEchoMode(QLineEdit::Password);
    form->addRow(QObject::tr("common_user"), m_userEdit);
    if (m_firstRun) {
        m_fullNameEdit = new QLineEdit();
        m_confirmEdit = new QLineEdit();
        m_confirmEdit->setEchoMode(QLineEdit::Password);
        form->addRow(QObject::tr("common_full_name"), m_fullNameEdit);
        form->addRow(QObject::tr("common_password"), m_passEdit);
        form->addRow(QObject::tr("login_repeat_password"), m_confirmEdit);
    } else {
        form->addRow(QObject::tr("common_password"), m_passEdit);
    }
    layout->addLayout(form);

    m_errorLabel = new QLabel();
    m_errorLabel->setObjectName("error");
    layout->addWidget(m_errorLabel);

    auto *loginBtn = new QPushButton(Theme::icon("login-w"), m_firstRun ? QObject::tr("login_create_sign") : QObject::tr("common_sign_in_button"));
    loginBtn->setObjectName("primary");
    layout->addWidget(loginBtn);
    connect(loginBtn, &QPushButton::clicked, this, &LoginWindow::onLoginClicked);
    connect(m_firstRun ? m_confirmEdit : m_passEdit, &QLineEdit::returnPressed, this, &LoginWindow::onLoginClicked);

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

// Mismos datos y reglas que al crear un usuario en Usuarios; el rol es administrador.
bool LoginWindow::createAdmin() {
    User u;
    u.username = m_userEdit->text().trimmed();
    u.fullName = m_fullNameEdit->text().trimmed();
    u.role = Role::Admin;
    u.perms = Perm::All;
    u.active = true;
    const QString password = m_passEdit->text();
    QString problem;
    if (u.username.isEmpty() || u.fullName.isEmpty() || password.isEmpty()) problem = QObject::tr("common_fill_user_name_password");
    else if (password.length() < 4) problem = QObject::tr("common_use_least_4_characters");
    else if (password != m_confirmEdit->text()) problem = QObject::tr("login_passwords_not_match");
    else if (UserRepository::findByUsername(u.username)) problem = QObject::tr("common_username_already_use");
    else if (!UserRepository::create(u, password)) problem = QObject::tr("common_could_not_create_user");
    m_errorLabel->setText(problem);
    return problem.isEmpty();
}

void LoginWindow::onLoginClicked() {
    if (m_firstRun && !createAdmin()) return;
    auto userOpt = UserRepository::authenticate(m_userEdit->text().trimmed(), m_passEdit->text());
    if (!userOpt.has_value()) {
        m_errorLabel->setText(QObject::tr("common_wrong_user_password_user_disabled"));
        return;
    }
    if (!userOpt->canLogIn()) {
        m_errorLabel->setText(QObject::tr("login_role_uses_phone_app_kitchen"));
        return;
    }
    SessionManager::instance().login(userOpt.value());
    accept();
}
