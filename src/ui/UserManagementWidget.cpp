#include "include/Theme.h"
#include "include/Authorization.h"
#include "include/UserManagementWidget.h"
#include "../database/include/ProductRepository.h"
#include "../models/StoredText.h"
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

    auto *title = new QLabel(QObject::tr("users_user_management"));
    title->setObjectName("pageTitle");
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

    form->addRow(QObject::tr("users_user_login"), m_usernameEdit);
    form->addRow(QObject::tr("common_full_name"), m_fullNameEdit);
    form->addRow(QObject::tr("common_password"), m_passwordEdit);
    form->addRow(QObject::tr("users_role_label"), m_roleCombo);
    layout->addLayout(form);
    const bool edits = current.has(Perm::Usuarios); // sin él solo están los roles o el borrar
    for (QWidget *w : {static_cast<QWidget *>(m_usernameEdit), static_cast<QWidget *>(m_fullNameEdit), static_cast<QWidget *>(m_passwordEdit),
                       static_cast<QWidget *>(m_roleCombo)})
        form->setRowVisible(w, edits);

    auto *createBtn = new QPushButton(Theme::icon("user-plus-w"), QObject::tr("users_create_user"));
    createBtn->setObjectName("primary");
    layout->addWidget(createBtn);
    createBtn->setVisible(edits);
    connect(createBtn, &QPushButton::clicked, this, &UserManagementWidget::onCreate);

    layout->addWidget(new QLabel(QObject::tr("users_existing_users")));
    m_table = new QTableWidget(0, 4);
    m_table->setHorizontalHeaderLabels({QObject::tr("common_username"), QObject::tr("common_name"), QObject::tr("users_role"), QObject::tr("common_active")});
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    layout->addWidget(m_table, 1);

    auto *actionsRow = new QHBoxLayout();
    auto *toggleBtn = new QPushButton(Theme::icon("user-off"), QObject::tr("users_enable_disable_selected"));
    auto *resetBtn = new QPushButton(Theme::icon("key"), QObject::tr("users_reset_password"));
    actionsRow->addWidget(toggleBtn);
    actionsRow->addWidget(resetBtn);
    if (StoreConfigRepository::load().restaurant) { // el cliente ve la foto de su mesero en el menú web
        auto *photoBtn = new QPushButton(Theme::icon("photo"), QObject::tr("users_photo"));
        actionsRow->addWidget(photoBtn);
        connect(photoBtn, &QPushButton::clicked, this, &UserManagementWidget::onPhoto);
    }
    auto *roleBtn = new QPushButton(QObject::tr("users_change_role_more"));
    actionsRow->addWidget(roleBtn);
    connect(roleBtn, &QPushButton::clicked, this, &UserManagementWidget::onChangeRole);
    for (int i = 0; i < actionsRow->count(); ++i) actionsRow->itemAt(i)->widget()->setVisible(edits);
    if (current.has(Perm::Roles)) {
        auto *rolesBtn = new QPushButton(QObject::tr("users_roles"));
        actionsRow->addWidget(rolesBtn);
        connect(rolesBtn, &QPushButton::clicked, this, [this] {
            if (!Authorization::request(this, Perm::Roles, QObject::tr("users_edit_roles"))) return;
            RolesDialog(this).exec();
            fillRoles(m_roleCombo);
            refreshTable();
        });
    }
    if (current.has(Perm::UsuariosBorrar)) {
        auto *deleteBtn = new QPushButton(Theme::icon("trash"), QObject::tr("users_delete_user"));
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
    if (!Authorization::request(this, Perm::Usuarios, QObject::tr("users_auth_create"))) return;
    QString username = m_usernameEdit->text().trimmed();
    QString fullName = m_fullNameEdit->text().trimmed();
    QString password = m_passwordEdit->text();

    if (username.isEmpty() || fullName.isEmpty() || password.isEmpty()) {
        QMessageBox::warning(this, QObject::tr("common_missing_information"), QObject::tr("common_fill_user_name_password"));
        return;
    }
    if (password.length() < 4) {
        QMessageBox::warning(this, QObject::tr("users_weak_password"), QObject::tr("common_use_least_4_characters"));
        return;
    }

    if (m_roleCombo->currentIndex() < 0) {
        QMessageBox::warning(this, QObject::tr("common_missing_information"), QObject::tr("users_create_role_first_roles_button"));
        return;
    }

    if (UserRepository::findByUsername(username).has_value()) {
        QMessageBox::warning(this, QObject::tr("users_existing_user"), QObject::tr("common_username_already_use"));
        return;
    }

    User u;
    u.username = username;
    u.fullName = fullName;
    if (!applyRole(u, m_roleCombo->currentData().toInt())) return;
    u.active = true;

    if (!UserRepository::create(u, password)) {
        QMessageBox::critical(this, QObject::tr("common_error"), QObject::tr("common_could_not_create_user"));
        return;
    }

    QMessageBox::information(this, QObject::tr("users_user_created"), QObject::tr("users_user_created_value").arg(username));
    m_usernameEdit->clear();
    m_fullNameEdit->clear();
    m_passwordEdit->clear();
    refreshTable();
}

void UserManagementWidget::onToggleActive() {
    int row = m_table->currentRow();
    if (row < 0 || !Authorization::request(this, Perm::Usuarios, QObject::tr("users_activate_deactivate_user"))) return;
    QString username = m_table->item(row, 0)->text();
    auto userOpt = UserRepository::findByUsername(username);
    if (!userOpt.has_value()) return;

    const User &current = SessionManager::instance().currentUser();
    if (userOpt->id == current.id) {
        QMessageBox::warning(this, QObject::tr("users_not_allowed"), QObject::tr("users_cannot_disable_own_account"));
        return;
    }
    if (!current.canManageUser(*userOpt)) {
        QMessageBox::warning(this, QObject::tr("users_no_permission"), QObject::tr("users_administrator_can_enable_disable_managers"));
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
        QMessageBox::warning(this, QObject::tr("users_no_permission"), QObject::tr("users_administrator_can_change_password_managers"));
        return;
    }
    if (userOpt->id != current.id && !Authorization::request(this, Perm::Usuarios, QObject::tr("users_change_password"))) return;

    bool ok;
    QString newPass = QInputDialog::getText(this, QObject::tr("users_reset_password"),
        QObject::tr("users_new_password").arg(username), QLineEdit::Password, "", &ok);
    if (ok && newPass.length() >= 4) {
        UserRepository::changePassword(userOpt->id, newPass);
        QMessageBox::information(this, QObject::tr("common_done"), QObject::tr("users_password_updated"));
    } else if (ok) {
        QMessageBox::warning(this, QObject::tr("users_weak_password"), QObject::tr("common_use_least_4_characters"));
    }
}

void UserManagementWidget::onPhoto() {
    const int row = m_table->currentRow();
    if (row < 0 || !Authorization::request(this, Perm::Usuarios, QObject::tr("users_change_user_photo"))) return;
    const auto user = UserRepository::findByUsername(m_table->item(row, 0)->text());
    if (!user) return;
    const User &current = SessionManager::instance().currentUser();
    if (user->id != current.id && !current.canManageUser(*user))
        return void(QMessageBox::warning(this, QObject::tr("users_no_permission"), QObject::tr("users_cannot_change_user_photo")));
    const QString path = QFileDialog::getOpenFileName(this, QObject::tr("users_photo_of") + user->fullName, QString(), QObject::tr("users_images_png_jpg_jpeg"));
    if (path.isEmpty()) return;
    QImage img(path);
    if (img.isNull()) return void(QMessageBox::warning(this, QObject::tr("common_photo"), QObject::tr("common_not_valid_image")));
    if (!UserRepository::setPhoto(user->id, ProductRepository::encodeImage(img)))
        return void(QMessageBox::critical(this, QObject::tr("common_photo"), QObject::tr("users_could_not_save_photo")));
    QMessageBox::information(this, QObject::tr("common_photo"), QObject::tr("users_photo_saved_customers_tables_serve"));
}

void UserManagementWidget::onDelete() {
    int row = m_table->currentRow();
    if (row < 0) return;
    auto userOpt = UserRepository::findByUsername(m_table->item(row, 0)->text());
    if (!userOpt.has_value()) return;

    const User &current = SessionManager::instance().currentUser();
    if (!current.has(Perm::UsuariosBorrar)) return; // sin el permiso no hay botón
    if (!current.canManageUser(*userOpt)) {
        QMessageBox::warning(this, QObject::tr("users_no_permission"), QObject::tr("users_cannot_delete_user"));
        return;
    }
    if (!Authorization::request(this, Perm::UsuariosBorrar, QObject::tr("users_auth_delete"))) return;
    if (userOpt->id == current.id) {
        QMessageBox::warning(this, QObject::tr("users_not_allowed"), QObject::tr("users_cannot_delete_own_account"));
        return;
    }
    if (!Theme::confirmDelete(this, QObject::tr("users_delete_user"),
                              QObject::tr("users_delete_cannot_undone").arg(userOpt->fullName, userOpt->username)))
        return;

    // Quien ya vendió queda en ventas, devoluciones y cortes: borrarlo rompería ese historial.
    if (!UserRepository::remove(userOpt->id, current)) {
        QMessageBox::warning(this, QObject::tr("common_cannot_delete"),
                             QObject::tr("users_user_sales_returns_cash_counts"));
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
        m_table->setItem(i, 3, new QTableWidgetItem(u.active ? QObject::tr("common_yes") : QObject::tr("common_no")));
    }
}

// Los roles que el usuario actual puede dar; el valor es el id del rol, o AdminRole.
void UserManagementWidget::fillRoles(QComboBox *combo) {
    const User &current = SessionManager::instance().currentUser();
    combo->clear();
    for (const UserRole &r : RoleRepository::forStore(StoreConfigRepository::load().restaurant))
        if (current.canAssign(r.perms, r.locked)) combo->addItem(StoredText::showRole(r.name), r.id);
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
    QMessageBox::warning(this, QObject::tr("users_no_permission"), QObject::tr("users_cannot_give_role"));
    return false;
}

void UserManagementWidget::onChangeRole() {
    const int row = m_table->currentRow();
    if (row < 0 || !Authorization::request(this, Perm::Usuarios, QObject::tr("users_change_user_role"))) return;
    auto user = UserRepository::findByUsername(m_table->item(row, 0)->text());
    if (!user) return;
    const User &current = SessionManager::instance().currentUser();
    if (user->id == current.id) // así el administrador nunca se queda sin sus permisos
        return void(QMessageBox::warning(this, QObject::tr("users_not_allowed"), QObject::tr("users_cannot_change_own_role")));
    if (!current.canManageUser(*user))
        return void(QMessageBox::warning(this, QObject::tr("users_no_permission"), QObject::tr("users_cannot_change_user_role")));

    QComboBox combo;
    fillRoles(&combo);
    QStringList names;
    for (int i = 0; i < combo.count(); ++i) names << combo.itemText(i);
    const int at = combo.findData(user->isAdmin() ? AdminRole : user->roleId);
    bool ok = false;
    const QString chosen = QInputDialog::getItem(this, QObject::tr("users_change_role"), QObject::tr("users_role_of").arg(user->fullName),
                                                 names, qMax(0, at), false, &ok);
    if (!ok || names.isEmpty()) return;
    if (!applyRole(*user, combo.itemData(names.indexOf(chosen)).toInt())) return;
    if (!UserRepository::update(*user))
        return void(QMessageBox::critical(this, QObject::tr("common_error"), QObject::tr("users_could_not_change_role")));
    refreshTable();
}
