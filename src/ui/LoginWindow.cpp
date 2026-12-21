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
    setWindowTitle(cfg.storeName + (m_firstRun ? QObject::tr(" - Bienvenido") : QObject::tr(" - Iniciar sesión")));
    setFixedSize(m_firstRun ? 440 : 380, m_firstRun ? 470 : 340);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 24);
    layout->setSpacing(12);

    auto *title = new QLabel(m_firstRun ? QObject::tr("Bienvenido a OpenPOS") : cfg.storeName);
    title->setAlignment(Qt::AlignCenter);
    QFont f = title->font();
    f.setPointSize(18);
    f.setBold(true);
    title->setFont(f);
    layout->addWidget(title);
    if (m_firstRun) {
        auto *intro = new QLabel(QObject::tr("Crea tu usuario de administrador: con él configuras la tienda y das de alta a los demás. "
                                             "Si esta caja se une a una base central, elígela abajo."));
        intro->setWordWrap(true);
        layout->addWidget(intro);
    }

    auto *form = new QFormLayout();
    m_userEdit = new QLineEdit();
    m_passEdit = new QLineEdit();
    m_passEdit->setEchoMode(QLineEdit::Password);
    form->addRow(QObject::tr("Usuario:"), m_userEdit);
    if (m_firstRun) {
        m_fullNameEdit = new QLineEdit();
        m_confirmEdit = new QLineEdit();
        m_confirmEdit->setEchoMode(QLineEdit::Password);
        form->addRow(QObject::tr("Nombre completo:"), m_fullNameEdit);
        form->addRow(QObject::tr("Contraseña:"), m_passEdit);
        form->addRow(QObject::tr("Repite la contraseña:"), m_confirmEdit);
    } else {
        form->addRow(QObject::tr("Contraseña:"), m_passEdit);
    }
    layout->addLayout(form);

    m_errorLabel = new QLabel();
    m_errorLabel->setObjectName("error");
    layout->addWidget(m_errorLabel);

    auto *loginBtn = new QPushButton(Theme::icon("login-w"), m_firstRun ? QObject::tr("Crear y entrar") : QObject::tr("Entrar"));
    loginBtn->setObjectName("primary");
    layout->addWidget(loginBtn);
    connect(loginBtn, &QPushButton::clicked, this, &LoginWindow::onLoginClicked);
    connect(m_firstRun ? m_confirmEdit : m_passEdit, &QLineEdit::returnPressed, this, &LoginWindow::onLoginClicked);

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
    if (u.username.isEmpty() || u.fullName.isEmpty() || password.isEmpty()) problem = QObject::tr("Completa usuario, nombre y contraseña.");
    else if (password.length() < 4) problem = QObject::tr("Usa al menos 4 caracteres.");
    else if (password != m_confirmEdit->text()) problem = QObject::tr("Las contraseñas no coinciden.");
    else if (UserRepository::findByUsername(u.username)) problem = QObject::tr("Ese nombre de usuario ya está en uso.");
    else if (!UserRepository::create(u, password)) problem = QObject::tr("No se pudo crear el usuario.");
    m_errorLabel->setText(problem);
    return problem.isEmpty();
}

void LoginWindow::onLoginClicked() {
    if (m_firstRun && !createAdmin()) return;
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
