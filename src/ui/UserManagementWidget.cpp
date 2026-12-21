#include "include/Theme.h"
#include "include/Authorization.h"
#include "include/UserManagementWidget.h"
#include "../database/include/ProductRepository.h"
#include <QFileDialog>
#include <QImage>
#include "../database/include/StoreConfigRepository.h"
#include "../database/include/UserRepository.h"
#include "../services/include/SessionManager.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QLineEdit>
#include <QComboBox>
#include <QPushButton>
#include <QTableWidget>
#include <QHeaderView>
#include <QMessageBox>
#include <QLabel>
#include <QInputDialog>
#include "include/RolesDialog.h"
#include "../database/include/RoleRepository.h"

UserManagementWidget::UserManagementWidget(QWidget *parent) : QWidget(parent) {
    auto *layout = new QVBoxLayout(this);

    auto *title = new QLabel(QObject::tr("Gestión de usuarios"));
    QFont f = title->font(); f.setBold(true); f.setPointSize(13); title->setFont(f);
    layout->addWidget(title);

    auto *form = new QFormLayout();
    m_usernameEdit = new QLineEdit();
    m_fullNameEdit = new QLineEdit();
    m_passwordEdit = new QLineEdit();
    m_passwordEdit->setEchoMode(QLineEdit::Password);
    m_roleCombo = new QComboBox();
    m_roleCombo->setCursor(Qt::PointingHandCursor);

    const User &current = SessionManager::instance().currentUser();
    fillRoles(m_roleCombo);

    form->addRow(QObject::tr("Usuario (login):"), m_usernameEdit);
    form->addRow(QObject::tr("Nombre completo:"), m_fullNameEdit);
    form->addRow(QObject::tr("Contraseña:"), m_passwordEdit);
    form->addRow(QObject::tr("Rol:"), m_roleCombo);
    layout->addLayout(form);
    const bool edits = current.has(Perm::Usuarios); // sin él solo están los roles o el borrar
    for (QWidget *w : {static_cast<QWidget *>(m_usernameEdit), static_cast<QWidget *>(m_fullNameEdit), static_cast<QWidget *>(m_passwordEdit),
                       static_cast<QWidget *>(m_roleCombo)})
        form->setRowVisible(w, edits);

    auto *createBtn = new QPushButton(Theme::icon("user-plus-w"), QObject::tr("Crear usuario"));
    createBtn->setObjectName("primary");
    layout->addWidget(createBtn);
    createBtn->setVisible(edits);
    connect(createBtn, &QPushButton::clicked, this, &UserManagementWidget::onCreate);

    layout->addWidget(new QLabel(QObject::tr("Usuarios existentes:")));
    m_table = new QTableWidget(0, 4);
    m_table->setHorizontalHeaderLabels({QObject::tr("Usuario"), QObject::tr("Nombre"), QObject::tr("Rol"), QObject::tr("Activo")});
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    layout->addWidget(m_table, 1);

    auto *actionsRow = new QHBoxLayout();
    auto *toggleBtn = new QPushButton(Theme::icon("user-off"), QObject::tr("Activar/Desactivar seleccionado"));
    auto *resetBtn = new QPushButton(Theme::icon("key"), QObject::tr("Restablecer contraseña"));
    actionsRow->addWidget(toggleBtn);
    actionsRow->addWidget(resetBtn);
    if (StoreConfigRepository::load().restaurant) { // el cliente ve la foto de su mesero en el menú web
        auto *photoBtn = new QPushButton(Theme::icon("photo"), QObject::tr("Foto…"));
        actionsRow->addWidget(photoBtn);
        connect(photoBtn, &QPushButton::clicked, this, &UserManagementWidget::onPhoto);
    }
    auto *roleBtn = new QPushButton(QObject::tr("Cambiar rol…"));
    actionsRow->addWidget(roleBtn);
    connect(roleBtn, &QPushButton::clicked, this, &UserManagementWidget::onChangeRole);
    for (int i = 0; i < actionsRow->count(); ++i) actionsRow->itemAt(i)->widget()->setVisible(edits);
    if (current.has(Perm::Roles)) {
        auto *rolesBtn = new QPushButton(QObject::tr("Roles…"));
        actionsRow->addWidget(rolesBtn);
        connect(rolesBtn, &QPushButton::clicked, this, [this] {
            if (!Authorization::request(this, Perm::Roles, QObject::tr("Editar los roles"))) return;
            RolesDialog(this).exec();
            fillRoles(m_roleCombo);
            refreshTable();
        });
    }
    if (current.has(Perm::UsuariosBorrar)) {
        auto *deleteBtn = new QPushButton(Theme::icon("trash"), QObject::tr("Eliminar usuario"));
        Theme::makeDelete(deleteBtn, this);
        actionsRow->addWidget(deleteBtn);
        connect(deleteBtn, &QPushButton::clicked, this, &UserManagementWidget::onDelete);
    }
    layout->addLayout(actionsRow);
    connect(toggleBtn, &QPushButton::clicked, this, &UserManagementWidget::onToggleActive);
    connect(resetBtn, &QPushButton::clicked, this, &UserManagementWidget::onResetPassword);

    refreshTable();
}

void UserManagementWidget::onCreate() {
    if (!Authorization::request(this, Perm::Usuarios, QObject::tr("Crear un usuario"))) return;
    QString username = m_usernameEdit->text().trimmed();
    QString fullName = m_fullNameEdit->text().trimmed();
    QString password = m_passwordEdit->text();

    if (username.isEmpty() || fullName.isEmpty() || password.isEmpty()) {
        QMessageBox::warning(this, QObject::tr("Falta información"), QObject::tr("Completa usuario, nombre y contraseña."));
        return;
    }
    if (password.length() < 4) {
        QMessageBox::warning(this, QObject::tr("Contraseña débil"), QObject::tr("Usa al menos 4 caracteres."));
        return;
    }

    if (m_roleCombo->currentIndex() < 0) {
        QMessageBox::warning(this, QObject::tr("Falta información"), QObject::tr("Primero crea un rol (botón Roles…)."));
        return;
    }

    if (UserRepository::findByUsername(username).has_value()) {
        QMessageBox::warning(this, QObject::tr("Usuario existente"), QObject::tr("Ese nombre de usuario ya está en uso."));
        return;
    }

    User u;
    u.username = username;
    u.fullName = fullName;
    if (!applyRole(u, m_roleCombo->currentData().toInt())) return;
    u.active = true;

    if (!UserRepository::create(u, password)) {
        QMessageBox::critical(this, QObject::tr("Error"), QObject::tr("No se pudo crear el usuario."));
        return;
    }

    QMessageBox::information(this, QObject::tr("Usuario creado"), QObject::tr("Se creó el usuario '%1'.").arg(username));
    m_usernameEdit->clear();
    m_fullNameEdit->clear();
    m_passwordEdit->clear();
    refreshTable();
}

void UserManagementWidget::onToggleActive() {
    int row = m_table->currentRow();
    if (row < 0 || !Authorization::request(this, Perm::Usuarios, QObject::tr("Activar o desactivar un usuario"))) return;
    QString username = m_table->item(row, 0)->text();
    auto userOpt = UserRepository::findByUsername(username);
    if (!userOpt.has_value()) return;

    const User &current = SessionManager::instance().currentUser();
    if (userOpt->id == current.id) {
        QMessageBox::warning(this, QObject::tr("No permitido"), QObject::tr("No puedes desactivar tu propia cuenta."));
        return;
    }
    if (!current.canManageUser(*userOpt)) {
        QMessageBox::warning(this, QObject::tr("Sin permiso"), QObject::tr("Solo un administrador puede activar o desactivar gerentes y administradores."));
        return;
    }

    UserRepository::setActive(userOpt->id, !userOpt->active);
    refreshTable();
}

void UserManagementWidget::onResetPassword() {
    int row = m_table->currentRow();
    if (row < 0) return;
    QString username = m_table->item(row, 0)->text();
    auto userOpt = UserRepository::findByUsername(username);
    if (!userOpt.has_value()) return;

    const User &current = SessionManager::instance().currentUser();
    if (userOpt->id != current.id && !current.canManageUser(*userOpt)) { // la propia siempre se puede cambiar
        QMessageBox::warning(this, QObject::tr("Sin permiso"), QObject::tr("Solo un administrador puede cambiar la contraseña de gerentes y administradores."));
        return;
    }
    if (userOpt->id != current.id && !Authorization::request(this, Perm::Usuarios, QObject::tr("Cambiar una contraseña"))) return;

    bool ok;
    QString newPass = QInputDialog::getText(this, QObject::tr("Restablecer contraseña"),
        QObject::tr("Nueva contraseña para %1:").arg(username), QLineEdit::Password, "", &ok);
    if (ok && newPass.length() >= 4) {
        UserRepository::changePassword(userOpt->id, newPass);
        QMessageBox::information(this, QObject::tr("Listo"), QObject::tr("Contraseña actualizada."));
    } else if (ok) {
        QMessageBox::warning(this, QObject::tr("Contraseña débil"), QObject::tr("Usa al menos 4 caracteres."));
    }
}

void UserManagementWidget::onPhoto() {
    const int row = m_table->currentRow();
    if (row < 0 || !Authorization::request(this, Perm::Usuarios, QObject::tr("Cambiar la foto de un usuario"))) return;
    const auto user = UserRepository::findByUsername(m_table->item(row, 0)->text());
    if (!user) return;
    const User &current = SessionManager::instance().currentUser();
    if (user->id != current.id && !current.canManageUser(*user))
        return void(QMessageBox::warning(this, QObject::tr("Sin permiso"), QObject::tr("No puedes cambiar la foto de este usuario.")));
    const QString path = QFileDialog::getOpenFileName(this, QObject::tr("Foto de ") + user->fullName, QString(), QObject::tr("Imágenes (*.png *.jpg *.jpeg)"));
    if (path.isEmpty()) return;
    QImage img(path);
    if (img.isNull()) return void(QMessageBox::warning(this, QObject::tr("Foto"), QObject::tr("No es una imagen válida.")));
    if (!UserRepository::setPhoto(user->id, ProductRepository::encodeImage(img)))
        return void(QMessageBox::critical(this, QObject::tr("Foto"), QObject::tr("No se pudo guardar la foto.")));
    QMessageBox::information(this, QObject::tr("Foto"), QObject::tr("Foto guardada. La verán los clientes de las mesas que atienda."));
}

void UserManagementWidget::onDelete() {
    int row = m_table->currentRow();
    if (row < 0) return;
    auto userOpt = UserRepository::findByUsername(m_table->item(row, 0)->text());
    if (!userOpt.has_value()) return;

    const User &current = SessionManager::instance().currentUser();
    if (!current.has(Perm::UsuariosBorrar)) return; // sin el permiso no hay botón
    if (!current.canManageUser(*userOpt)) {
        QMessageBox::warning(this, QObject::tr("Sin permiso"), QObject::tr("No puedes eliminar a este usuario."));
        return;
    }
    if (!Authorization::request(this, Perm::UsuariosBorrar, QObject::tr("Eliminar un usuario"))) return;
    if (userOpt->id == current.id) {
        QMessageBox::warning(this, QObject::tr("No permitido"), QObject::tr("No puedes eliminar tu propia cuenta."));
        return;
    }
    if (!Theme::confirmDelete(this, QObject::tr("Eliminar usuario"),
                              QObject::tr("¿Eliminar a %1 (%2)? No se puede deshacer.").arg(userOpt->fullName, userOpt->username)))
        return;

    // Quien ya vendió queda en ventas, devoluciones y cortes: borrarlo rompería ese historial.
    if (!UserRepository::remove(userOpt->id, current)) {
        QMessageBox::warning(this, QObject::tr("No se puede eliminar"),
                             QObject::tr("Este usuario tiene ventas, devoluciones, cortes o entradas de inventario registrados.\n"
                             "Desactívalo para que ya no pueda entrar; su historial se conserva."));
        return;
    }
    refreshTable();
}

void UserManagementWidget::refreshTable() {
    auto users = UserRepository::all();
    m_table->setRowCount(users.size());
    for (int i = 0; i < users.size(); ++i) {
        const auto &u = users[i];
        m_table->setItem(i, 0, new QTableWidgetItem(u.username));
        m_table->setItem(i, 1, new QTableWidgetItem(u.fullName));
        m_table->setItem(i, 2, new QTableWidgetItem(u.roleTitle()));
        m_table->setItem(i, 3, new QTableWidgetItem(u.active ? QObject::tr("Sí") : QObject::tr("No")));
    }
}

// Los roles que el usuario actual puede dar; el valor es el id del rol, o AdminRole.
void UserManagementWidget::fillRoles(QComboBox *combo) {
    const User &current = SessionManager::instance().currentUser();
    combo->clear();
    for (const UserRole &r : RoleRepository::forStore(StoreConfigRepository::load().restaurant))
        if (current.canAssign(r.perms, r.locked)) combo->addItem(r.name, r.id);
    if (current.canCreateAdmins()) combo->addItem(roleLabel(Role::Admin), AdminRole);
}

// Le pone al usuario el rol elegido (revisando de nuevo el permiso: la lista pudo cambiar en otra caja).
bool UserManagementWidget::applyRole(User &u, int roleId) {
    const User &current = SessionManager::instance().currentUser();
    if (roleId == AdminRole) {
        if (!current.canCreateAdmins()) return false;
        u.role = Role::Admin;
        u.roleId = -1;
        u.roleName.clear();
        u.perms = Perm::All;
        u.locked = 0;
        return true;
    }
    for (const UserRole &r : RoleRepository::all())
        if (r.id == roleId && current.canAssign(r.perms, r.locked)) {
            u.role = legacyRole(r.perms);
            u.roleId = r.id;
            u.roleName = r.name;
            u.perms = r.perms;
            u.locked = r.locked;
            return true;
        }
    QMessageBox::warning(this, QObject::tr("Sin permiso"), QObject::tr("No puedes dar ese rol."));
    return false;
}

void UserManagementWidget::onChangeRole() {
    const int row = m_table->currentRow();
    if (row < 0 || !Authorization::request(this, Perm::Usuarios, QObject::tr("Cambiar el rol de un usuario"))) return;
    auto user = UserRepository::findByUsername(m_table->item(row, 0)->text());
    if (!user) return;
    const User &current = SessionManager::instance().currentUser();
    if (user->id == current.id) // así el administrador nunca se queda sin sus permisos
        return void(QMessageBox::warning(this, QObject::tr("No permitido"), QObject::tr("No puedes cambiar tu propio rol.")));
    if (!current.canManageUser(*user))
        return void(QMessageBox::warning(this, QObject::tr("Sin permiso"), QObject::tr("No puedes cambiar el rol de este usuario.")));

    QComboBox combo;
    fillRoles(&combo);
    QStringList names;
    for (int i = 0; i < combo.count(); ++i) names << combo.itemText(i);
    const int at = combo.findData(user->isAdmin() ? AdminRole : user->roleId);
    bool ok = false;
    const QString chosen = QInputDialog::getItem(this, QObject::tr("Cambiar rol"), QObject::tr("Rol de %1:").arg(user->fullName),
                                                 names, qMax(0, at), false, &ok);
    if (!ok || names.isEmpty()) return;
    if (!applyRole(*user, combo.itemData(names.indexOf(chosen)).toInt())) return;
    if (!UserRepository::update(*user))
        return void(QMessageBox::critical(this, QObject::tr("Error"), QObject::tr("No se pudo cambiar el rol.")));
    refreshTable();
}
