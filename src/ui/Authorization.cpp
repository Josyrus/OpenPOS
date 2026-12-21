#include "include/Authorization.h"
#include "../database/include/UserRepository.h"
#include "../services/include/SessionManager.h"
#include "../services/include/TelegramService.h"
#include "../database/include/DatabaseManager.h"
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>
#include "include/Theme.h"

namespace Authorization {

bool request(QWidget *parent, qint64 perm, const QString &action) {
    const User &me = SessionManager::instance().currentUser();
    if (!me.has(perm)) {
        QMessageBox::warning(parent, action, QObject::tr("Tu rol no tiene permiso para esto."));
        return false;
    }
    if (!me.needsAuthorization(perm)) return true;

    QDialog dlg(parent);
    dlg.setWindowTitle(QObject::tr("Autorización"));
    auto *form = new QFormLayout(&dlg);
    auto *what = new QLabel(QObject::tr("%1 necesita la autorización de un supervisor.").arg(action));
    what->setWordWrap(true);
    form->addRow(what);
    auto *user = new QLineEdit();
    auto *pass = new QLineEdit();
    pass->setEchoMode(QLineEdit::Password);
    form->addRow(QObject::tr("Usuario:"), user);
    form->addRow(QObject::tr("Contraseña:"), pass);
    auto *error = new QLabel();
    error->setObjectName("error");
    error->setWordWrap(true);
    form->addRow(error);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(QObject::tr("Autorizar"));
    form->addRow(buttons);
    int tries = 0;
    std::optional<User> approver;
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, [&] {
        const auto who = UserRepository::authenticate(user->text().trimmed(), pass->text());
        pass->clear();
        // También necesita el permiso de la acción: solo autoriza lo que él mismo podría hacer.
        if (who && who->has(Perm::Autorizar) && who->has(perm)) {
            approver = who;
            return dlg.accept();
        }
        if (++tries >= 3) return dlg.reject(); // contra probar contraseñas a ciegas
        error->setText(!who ? QObject::tr("Usuario o contraseña incorrectos, o usuario deshabilitado.")
                            : QObject::tr("%1 no puede autorizar esta acción.").arg(who->fullName));
        pass->setFocus();
    });
    user->setFocus();
    if (dlg.exec() != QDialog::Accepted || !approver) return false;
    // Queda anotado en Registros y avisa al administrador. Sin conexión con la central no se anota, pero sí se permite:
    // si no, sin red no se podría corregir un ticket.
    DatabaseManager::logAuthorization(action, me, *approver);
    TelegramService::notifyAuthorization(action, me.fullName, approver->fullName);
    return true;
}

QWidget *gate(qint64 perm, const QString &action, const std::function<QWidget *()> &make) {
    if (!SessionManager::instance().currentUser().needsAuthorization(perm)) return make();
    auto *holder = new QWidget();
    auto *layout = new QVBoxLayout(holder);
    auto *note = new QLabel(QObject::tr("Esta sección tiene candado: necesita la autorización de un supervisor."));
    note->setWordWrap(true);
    auto *open = new QPushButton(Theme::icon("lock"), QObject::tr("Autorizar para ver"));
    open->setCursor(Qt::PointingHandCursor);
    layout->addStretch();
    layout->addWidget(note, 0, Qt::AlignHCenter);
    layout->addWidget(open, 0, Qt::AlignHCenter);
    layout->addStretch();
    QObject::connect(open, &QPushButton::clicked, holder, [=] {
        if (!request(holder, perm, action)) return;
        // Se arma hasta autorizar: antes ni siquiera consulta la base.
        delete note;
        delete open;
        while (QLayoutItem *rest = layout->takeAt(0)) delete rest; // los estiramientos
        layout->setContentsMargins(0, 0, 0, 0);
        QWidget *section = make();
        if (section->layout()) section->layout()->setContentsMargins(0, 0, 0, 0); // el contenedor ya trae los de la sección
        layout->addWidget(section, 1);
    });
    return holder;
}

}
