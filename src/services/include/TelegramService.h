#pragma once
#include <QString>
#include <QObject>
#include <QNetworkAccessManager>
#include <functional>
#include "../../models/Sale.h"
#include "../../models/Product.h"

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
    // Avisa al admin de una devolución (si Telegram está habilitado y él lo pidió en la política de devoluciones)
    // y la marca como notificada: queda en su log.
    static void notifyReturn(const ReturnRecord &ret);
    // Avisa al admin que un producto llegó a su mínimo crítico de existencias (si Telegram está habilitado).
    static void notifyLowStock(const Product &product);
    static void notifyCashMovement(const CashMovement &movement); // apertura, entrada o salida de efectivo
    static void notifyAuthorization(const QString &action, const QString &userName, const QString &authorizerName);

private:
    QNetworkAccessManager m_net;
};
