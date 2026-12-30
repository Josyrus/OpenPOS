#include "include/RolesDialog.h"
#include "include/Theme.h"
#include "../database/include/RoleRepository.h"
#include "../database/include/StoreConfigRepository.h"
#include "../services/include/SessionManager.h"
#include "../models/StoredText.h"
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QScrollArea>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>
#include <QTimer>
#include <QToolButton>

RolesDialog::RolesDialog(QWidget *parent) : QDialog(parent) {
    setWindowTitle(QObject::tr("roles_title"));
    auto *layout = new QHBoxLayout(this);

    auto *left = new QVBoxLayout();
    m_list = new QListWidget();
    left->addWidget(m_list, 1);
    auto *add = new QPushButton(Theme::icon("plus"), QObject::tr("roles_new"));
    left->addWidget(add);
    layout->addLayout(left);

    auto *right = new QVBoxLayout();
    auto *form = new QFormLayout();
    m_name = new QLineEdit();
    m_name->setMaxLength(40);
    form->addRow(QObject::tr("common_name_label"), m_name);
    right->addLayout(form);
    right->addWidget(new QLabel(QObject::tr("roles_permissions")));
    m_restaurant = StoreConfigRepository::load().restaurant;
    const User &me = SessionManager::instance().currentUser();
    // Un grupo por tema, desplazable: son muchos permisos para una columna.
    auto *scroll = new QScrollArea();
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *permsWidget = new QWidget();
    auto *permsLayout = new QVBoxLayout(permsWidget);
    permsLayout->setContentsMargins(0, 0, 8, 0);
    scroll->setWidget(permsWidget);
    QString group;
    QVBoxLayout *groupLayout = nullptr;
    for (const Perm::Def &d : Perm::defs()) {
        if (!m_restaurant && (d.bit & Perm::SoloRestaurante)) {
            // Sin casilla, pero el rol conserva el permiso al guardarse (por si la tienda vuelve a ser restaurante).
            m_hidden |= d.bit;
            continue;
        }
        if (group != d.group) {
            group = d.group;
            auto *box = new QGroupBox(Perm::groupLabel(d.group));
            groupLayout = new QVBoxLayout(box);
            permsLayout->addWidget(box);
        }
        auto *box = new QCheckBox(Perm::label(d.bit));
        box->setCursor(Qt::PointingHandCursor);
        // Solo da lo que él mismo tiene; Usuarios y Roles, solo el administrador.
        m_grantable[d.bit] = me.isAdmin() || (me.has(d.bit) && !(d.bit & (Perm::Usuarios | Perm::Roles)));
        m_perms.append({d.bit, box});
        auto *row = new QHBoxLayout();
        row->addWidget(box, 1);
        if (d.bit & Perm::Lockable) {
            // Candado a la derecha de cada permiso: cerrado, cada vez pide que alguien con "Autorizar" apruebe.
            auto *lock = new QToolButton();
            lock->setCheckable(true);
            lock->setAutoRaise(true);
            lock->setCursor(Qt::PointingHandCursor);
            lock->setIconSize(QSize(18, 18));
            lock->setAccessibleName(QObject::tr("roles_require_authorization").arg(Perm::label(d.bit)));
            const auto paint = [lock](bool closed) {
                lock->setIcon(Theme::icon(closed ? "lock" : "lock-open"));
                lock->setToolTip(closed ? QObject::tr("roles_locked_every_time_asks_authorization")
                                        : QObject::tr("roles_unlocked_done_without_authorization_click"));
            };
            paint(false);
            connect(lock, &QToolButton::toggled, lock, paint);
            connect(lock, &QToolButton::clicked, this, [this] { m_autoSave->start(); });
            // Al dar el permiso, su candado empieza como viene por omisión (cerrado en devoluciones, salidas…).
            connect(box, &QCheckBox::clicked, lock, [lock, bit = d.bit](bool on) {
                lock->setChecked(on && (bit & Perm::Requieren));
                lock->setEnabled(on);
            });
            m_locks.insert(d.bit, lock);
            row->addWidget(lock);
        }
        groupLayout->addLayout(row);
    }
    permsLayout->addStretch();
    right->addWidget(scroll, 1);
    auto *hint = Theme::help(QObject::tr("roles_brief"), QObject::tr("roles_administrator_always_every_permission_closed"));
    right->addWidget(hint);
    auto *buttons = new QHBoxLayout();
    m_status = new QLabel(QObject::tr("common_changes_saved_automatically"));
    m_status->setWordWrap(true);
    auto *removeBtn = m_removeBtn = new QPushButton(Theme::icon("trash"), QObject::tr("roles_delete"));
    buttons->addWidget(m_status, 1);
    Theme::makeDelete(removeBtn, m_list); // en la lista de roles; en el nombre, Supr borra letras
    buttons->addWidget(removeBtn);
    right->addLayout(buttons);
    auto *close = new QDialogButtonBox(QDialogButtonBox::Close);
    right->addWidget(close);
    layout->addLayout(right, 1);

    connect(m_list, &QListWidget::currentRowChanged, this, &RolesDialog::showRole);
    connect(add, &QPushButton::clicked, this, [this] { m_list->setCurrentRow(-1); m_list->clearSelection(); showRole(); m_name->setFocus(); });
    // Autoguardado: espera a que el usuario deje de teclear el nombre.
    m_autoSave = new QTimer(this);
    m_autoSave->setSingleShot(true);
    m_autoSave->setInterval(800);
    connect(m_autoSave, &QTimer::timeout, this, &RolesDialog::save);
    connect(m_name, &QLineEdit::textEdited, m_autoSave, qOverload<>(&QTimer::start));
    for (const auto &[bit, box] : m_perms) connect(box, &QCheckBox::clicked, m_autoSave, qOverload<>(&QTimer::start));
    connect(removeBtn, &QPushButton::clicked, this, &RolesDialog::remove);
    connect(close, &QDialogButtonBox::rejected, this, &QDialog::accept);
    resize(780, 600);
    reload();
}

void RolesDialog::reload(int selectId) {
    m_list->blockSignals(true);
    m_list->clear();
    int row = selectId < 0 ? 0 : -1;
    for (const UserRole &r : RoleRepository::forStore(m_restaurant)) {
        auto *item = new QListWidgetItem(StoredText::showRole(r.name));
        item->setData(Qt::UserRole, r.id);
        item->setData(Qt::UserRole + 1, QVariant::fromValue<qint64>(r.perms));
        item->setData(Qt::UserRole + 2, QVariant::fromValue<qint64>(r.locked));
        if (r.id == selectId) row = m_list->count();
        m_list->addItem(item);
    }
    m_list->blockSignals(false);
    m_list->setCurrentRow(row);
    showRole();
}

void RolesDialog::showRole() {
    flush(); // el cambio pendiente es del rol anterior, no del recién elegido
    const QListWidgetItem *item = m_list->currentItem();
    m_currentId = item ? item->data(Qt::UserRole).toInt() : -1;
    m_name->setText(item ? item->text() : QString());
    const qint64 perms = item ? item->data(Qt::UserRole + 1).toLongLong() : 0;
    const qint64 locked = item ? item->data(Qt::UserRole + 2).toLongLong() : 0;
    for (const auto &[bit, box] : m_perms) box->setChecked(perms & bit);
    // Uno que no puede cambiar (el suyo, o con más permisos que él) se ve, pero no se toca.
    const bool editable = SessionManager::instance().currentUser().canEditRole(perms, locked, m_currentId);
    m_name->setReadOnly(!editable);
    m_removeBtn->setEnabled(editable && item);
    for (const auto &[bit, box] : m_perms) box->setEnabled(editable && m_grantable.value(bit));
    for (auto it = m_locks.cbegin(); it != m_locks.cend(); ++it) {
        it.value()->setChecked(locked & it.key());
        it.value()->setEnabled(editable && m_grantable.value(it.key()) && (perms & it.key()));
    }
    m_status->setText(editable ? QObject::tr("common_changes_saved_automatically") : QObject::tr("roles_read_cannot_change_role"));
    m_status->setStyleSheet(QString());
}

void RolesDialog::save() {
    UserRole role{m_currentId, StoredText::saveRole(m_name->text())};
    const QListWidgetItem *current = m_list->currentItem();
    if (m_currentId >= 0 && current) { // los ocultos se conservan, con su candado
        role.perms = current->data(Qt::UserRole + 1).toLongLong() & m_hidden;
        role.locked = current->data(Qt::UserRole + 2).toLongLong() & m_hidden;
    }
    for (const auto &[bit, box] : m_perms) if (box->isChecked()) role.perms |= bit;
    for (auto it = m_locks.cbegin(); it != m_locks.cend(); ++it) if (it.value()->isChecked()) role.locked |= it.key();
    role.perms = Perm::withImplied(role.perms);
    role.locked &= role.perms & Perm::Lockable;
    for (const auto &[bit, box] : m_perms) box->setChecked(role.perms & bit); // marcar "Editar" marca "Ver"
    for (auto it = m_locks.cbegin(); it != m_locks.cend(); ++it) it.value()->setEnabled(role.perms & it.key());
    const User &me = SessionManager::instance().currentUser();
    if (!me.canEditRole(role.perms, role.locked, role.id)) {
        m_status->setText(me.locksCovered(role.perms, role.locked) ? QObject::tr("roles_cannot_grant_permissions_not")
                                                                   : QObject::tr("roles_cannot_unlock_what_yourself_authorization"));
        m_status->setStyleSheet(QString("color: %1; font-weight: bold;").arg(Theme::color("danger").name()));
        return;
    }
    // Sin ventanas emergentes: con autoguardado saldrían a medio escribir. El aviso queda en rojo y no se guarda.
    const QString error = role.perms == 0 ? QObject::tr("roles_pick_one") : RoleRepository::save(role);
    m_status->setText(error.isEmpty() ? QObject::tr("common_saved") : error);
    m_status->setStyleSheet(error.isEmpty() ? QString() : QString("color: %1; font-weight: bold;").arg(Theme::color("danger").name()));
    if (!error.isEmpty()) return;
    // Actualizar la fila en su lugar, sin recargar la lista: no mueve el cursor mientras se escribe.
    QListWidgetItem *item = nullptr;
    for (int i = 0; i < m_list->count() && !item; ++i)
        if (m_list->item(i)->data(Qt::UserRole).toInt() == role.id) item = m_list->item(i);
    if (!item) {
        item = new QListWidgetItem();
        item->setData(Qt::UserRole, role.id);
        m_list->addItem(item);
        m_list->blockSignals(true);
        m_list->setCurrentItem(item);
        m_list->blockSignals(false);
        m_currentId = role.id;
    }
    item->setText(StoredText::showRole(role.name));
    item->setData(Qt::UserRole + 1, QVariant::fromValue<qint64>(role.perms));
    item->setData(Qt::UserRole + 2, QVariant::fromValue<qint64>(role.locked));
}

void RolesDialog::flush() {
    if (m_autoSave->isActive()) { m_autoSave->stop(); save(); }
}

void RolesDialog::done(int r) {
    flush(); // cerrar (o Esc) con un cambio pendiente también guarda
    QDialog::done(r);
}

void RolesDialog::remove() {
    const QListWidgetItem *item = m_list->currentItem();
    if (!item) return;
    flush();
    const int id = item->data(Qt::UserRole).toInt();
    if (!SessionManager::instance().currentUser().canEditRole(item->data(Qt::UserRole + 1).toLongLong(),
                                                              item->data(Qt::UserRole + 2).toLongLong(), id)) return;
    const int users = RoleRepository::usersWith(id);
    if (users != 0)
        return void(QMessageBox::warning(this, QObject::tr("roles_title"),
            QObject::tr("roles_in_use").arg(users)));
    if (!Theme::confirmDelete(this, QObject::tr("roles_delete"), QObject::tr("roles_delete_role").arg(item->text()))) return;
    if (!RoleRepository::remove(id, SessionManager::instance().currentUser()))
        QMessageBox::warning(this, QObject::tr("roles_title"), QObject::tr("roles_could_not_delete_role"));
    reload();
}
