#pragma once
#include <QString>
#include <functional>

class QWidget;

// Candado (ver User::needsAuthorization): quien hace la acción necesita su permiso, y si su rol lo tiene con candado,
// alguien con Perm::Autorizar (y también ese permiso) escribe su usuario y contraseña en esta caja. Cada autorización
// queda en Registros y avisa por Telegram.
namespace Authorization {
// false si no se autorizó o falta el permiso; el aviso ya se mostró.
bool request(QWidget *parent, qint64 perm, const QString &action);
// Para una sección de consulta: con candado, en su lugar un botón que pide la autorización y entonces la arma con make.
QWidget *gate(qint64 perm, const QString &action, const std::function<QWidget *()> &make);
}
