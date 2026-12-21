#include "include/RolesDialog.h"
#include "include/Theme.h"
#include "../database/include/RoleRepository.h"
#include "../database/include/StoreConfigRepository.h"
#include "../services/include/SessionManager.h"
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>
#include <QTimer>

RolesDialog::RolesDialog(QWidget *parent) : QDialog(parent) {
    setWindowTitle(QObject::tr("Roles"));
    auto *layout = new QHBoxLayout(this);

    auto *left = new QVBoxLayout();
    m_list = new QListWidget();
    left->addWidget(m_list, 1);
    auto *add = new QPushButton(Theme::icon("plus"), QObject::tr("Nuevo rol"));
    left->addWidget(add);
    layout->addLayout(left);

    auto *right = new QVBoxLayout();
    auto *form = new QFormLayout();
    m_name = new QLineEdit();
    m_name->setMaxLength(40);
    form->addRow(QObject::tr("Nombre:"), m_name);
    right->addLayout(form);
    right->addWidget(new QLabel(QObject::tr("Permisos:")));
    m_restaurant = StoreConfigRepository::load().restaurant;
    for (const auto &[bit, key] : Perm::keys()) {
        auto *box = new QCheckBox(Perm::label(bit));
        box->setCursor(Qt::PointingHandCursor);
        // Oculta, no quitada: el rol conserva el bit al guardarse (por si la tienda vuelve a ser restaurante).
        box->setVisible(m_restaurant || !(bit & (Perm::Mesas | Perm::Cocina)));
        m_perms.append({bit, box});
        right->addWidget(box);
    }
    auto *hint = new QLabel(QObject::tr("El administrador siempre tiene todos los permisos. "
                                        "Mesas y cocina solo se usan cuando la tienda es restaurante; "
                                        "un rol con solo cocina entra únicamente desde la app del teléfono."));
    hint->setWordWrap(true);
    right->addWidget(hint);
    right->addStretch(1);
    auto *buttons = new QHBoxLayout();
    m_status = new QLabel(QObject::tr("Los cambios se guardan solos."));
    m_status->setWordWrap(true);
    auto *removeBtn = new QPushButton(Theme::icon("trash"), QObject::tr("Eliminar rol"));
    buttons->addWidget(m_status, 1);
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
    resize(640, 380);
    reload();
}

void RolesDialog::reload(int selectId) {
    m_list->blockSignals(true);
    m_list->clear();
    int row = selectId < 0 ? 0 : -1;
    for (const UserRole &r : RoleRepository::forStore(m_restaurant)) {
        auto *item = new QListWidgetItem(r.name);
        item->setData(Qt::UserRole, r.id);
        item->setData(Qt::UserRole + 1, r.perms);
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
    const int perms = item ? item->data(Qt::UserRole + 1).toInt() : 0;
    for (const auto &[bit, box] : m_perms) box->setChecked(perms & bit);
}

void RolesDialog::save() {
    UserRole role{m_currentId, m_name->text(), 0};
    for (const auto &[bit, box] : m_perms) if (box->isChecked()) role.perms |= bit;
    // Sin ventanas emergentes: con autoguardado saldrían a medio escribir. El aviso queda en rojo y no se guarda.
    const QString error = role.perms == 0 ? QObject::tr("Elige al menos un permiso.") : RoleRepository::save(role);
    m_status->setText(error.isEmpty() ? QObject::tr("Guardado ✓") : error);
    m_status->setStyleSheet(error.isEmpty() ? QString() : QStringLiteral("color: #c0392b; font-weight: bold;"));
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
    item->setText(role.name);
    item->setData(Qt::UserRole + 1, role.perms);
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
    const int users = RoleRepository::usersWith(id);
    if (users != 0)
        return void(QMessageBox::warning(this, QObject::tr("Roles"),
            QObject::tr("%1 usuario(s) tienen este rol. Cámbiales el rol antes de eliminarlo.").arg(users)));
    if (QMessageBox::question(this, QObject::tr("Eliminar rol"), QObject::tr("¿Eliminar el rol %1?").arg(item->text())) != QMessageBox::Yes) return;
    if (!RoleRepository::remove(id, SessionManager::instance().currentUser()))
        QMessageBox::warning(this, QObject::tr("Roles"), QObject::tr("No se pudo eliminar el rol."));
    reload();
}
