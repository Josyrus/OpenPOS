#pragma once
#include <QString>
#include <QObject>
#include <QNetworkAccessManager>
#include <functional>
#include "../../models/Sale.h"
#include "../../models/Product.h"
#include "../../models/User.h"

// Envía notificaciones al administrador vía bot de Telegram.
// Solo se configura y habilita desde la cuenta de Administrador (StoreConfig).
class TelegramService : public QObject {
    Q_OBJECT
public:
    explicit TelegramService(QObject *parent = nullptr);

    // Envía un mensaje de texto simple de forma asíncrona (no bloquea la UI)
    // y al terminar llama a done con el error para mostrar, o vacío si Telegram lo aceptó.
    void sendMessage(const QString &botToken, const QString &chatId, const QString &text,
                     const std::function<void(const QString &error)> &done = {});
    // Los avisos llevan el título como *título*: aquí se vuelve negritas y lo demás se escapa.
    static QString toHtml(const QString &text);
    // Lo que contestó Telegram, en palabras para mostrar; vacío si aceptó el mensaje.
    static QString errorText(int status, const QByteArray &body);
    static TelegramService &instance(); // la que manda los avisos: de ella salen las señales
    // Manda un aviso al chat configurado, si el admin quiere los de ese tipo (StoreConfig::notifies). sent: solo si Telegram lo aceptó; si no, sale failed.
    static void notify(const QString &event, const QString &text, const std::function<void()> &sent = {});
    // Avisa al admin de una devolución (si Telegram está habilitado y él lo pidió en la política de devoluciones) y la
    // marca como notificada. Si el aviso no llega queda pendiente, para reenviarla desde el historial.
    static void notifyReturn(const ReturnRecord &ret);
    // Un solo aviso por el ticket cancelado, no uno por producto (Telegram limita los mensajes por minuto a un grupo).
    static void notifySaleCancelled(const QVector<ReturnRecord> &rows);
    // Avisa al admin que un producto llegó a su mínimo crítico de existencias (si Telegram está habilitado).
    static void notifyLowStock(const Product &product);
    static void notifyCashMovement(const CashMovement &movement); // apertura, entrada o salida de efectivo
    static void notifyAuthorization(const QString &action, const QString &userName, const QString &authorizerName);
    static void notifyAdminLogin(const User &user, bool phone = false); // si no es administrador, no avisa

signals:
    void failed(const QString &error); // un aviso no se pudo enviar
    void returnNotified();

private:
    QNetworkAccessManager m_net;
};
