#include "include/TelegramService.h"
#include "../database/include/StoreConfigRepository.h"
#include "../database/include/SaleRepository.h"
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QUrl>
#include <QUrlQuery>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

TelegramService::TelegramService(QObject *parent) : QObject(parent) {}

QString TelegramService::toHtml(const QString &text) {
    static const QRegularExpression title("^\\*([^\n]+)\\*(?=\n|$)");
    return text.toHtmlEscaped().replace(title, "<b>\\1</b>");
}

// No se usa errorString(): trae la URL, y con ella el token.
static QString replyError(QNetworkReply *reply) {
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status == 200) return {};
    if (status == 0) return QObject::tr("No se pudo conectar con Telegram: revisa el internet de esta computadora.");
    if (status == 401 || status == 404) return QObject::tr("El token del bot no es válido: cópialo completo de BotFather.");
    const QString description = QJsonDocument::fromJson(reply->readAll()).object()["description"].toString();
    if (description.contains("chat not found") || description.contains("bot was blocked") || description.contains("can't initiate"))
        return QObject::tr("El bot no puede escribir a ese chat: abre el bot en Telegram, pulsa Iniciar y revisa el Chat ID.");
    return QObject::tr("Telegram rechazó el mensaje: %1").arg(description.isEmpty() ? QString::number(status) : description);
}

void TelegramService::sendMessage(const QString &botToken, const QString &chatId, const QString &text,
                                  const std::function<void(const QString &)> &done) {
    if (botToken.trimmed().isEmpty() || chatId.trimmed().isEmpty()) {
        if (done) done(QObject::tr("Falta el token del bot o el Chat ID."));
        return;
    }

    QUrl url(QString("https://api.telegram.org/bot%1/sendMessage").arg(botToken));
    QNetworkRequest req(url);
    req.setTransferTimeout(15000);
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");

    QJsonObject body;
    body["chat_id"] = chatId;
    body["text"] = toHtml(text);
    body["parse_mode"] = "HTML"; // con Markdown, un _ o * en un nombre hacía que Telegram rechazara el aviso

    QNetworkReply *reply = m_net.post(req, QJsonDocument(body).toJson());
    QObject::connect(reply, &QNetworkReply::finished, reply, [reply, done]() {
        reply->deleteLater();
        const QString error = replyError(reply);
        if (!error.isEmpty()) qWarning() << "Telegram:" << error;
        if (done) done(error);
    });
}

void TelegramService::notifyReturn(const ReturnRecord &ret) {
    StoreConfig cfg = StoreConfigRepository::load();
    if (cfg.telegramEnabled && cfg.notifyReturns) {
        static TelegramService telegram;
        QString msg = QString("*Devolución registrada*\nVenta: #%5\nProducto: %1\nCantidad: %2\nReembolso: $%6\nVendedor: %3\nMotivo: %4")
                          .arg(ret.productTitle)
                          .arg(ret.quantity)
                          .arg(ret.sellerName)
                          .arg(ret.reason.isEmpty() ? "(sin especificar)" : ret.reason)
                          .arg(ret.saleId)
                          .arg(ret.refund, 0, 'f', 2);
        telegram.sendMessage(cfg.telegramBotToken, cfg.telegramChatId, msg);
    }
    SaleRepository::markReturnNotified(ret.id);
}

void TelegramService::notifyCashMovement(const CashMovement &m) {
    StoreConfig cfg = StoreConfigRepository::load();
    if (!cfg.telegramEnabled) return;
    static TelegramService telegram;
    const QString title = m.kind == "apertura" ? QObject::tr("Apertura de caja")
                          : m.kind == "entrada" ? QObject::tr("Entrada de efectivo") : QObject::tr("Salida de efectivo");
    telegram.sendMessage(cfg.telegramBotToken, cfg.telegramChatId,
                         QObject::tr("*%1*\nVendedor: %2\nMonto: $%3\nMotivo: %4\nFecha: %5")
                             .arg(title, m.sellerName).arg(m.amount, 0, 'f', 2)
                             .arg(m.reason.isEmpty() ? "-" : m.reason, m.timestamp.toString("dd/MM/yyyy HH:mm")));
}

void TelegramService::notifyAuthorization(const QString &action, const QString &userName, const QString &authorizerName) {
    StoreConfig cfg = StoreConfigRepository::load();
    if (!cfg.telegramEnabled) return;
    static TelegramService telegram;
    telegram.sendMessage(cfg.telegramBotToken, cfg.telegramChatId,
                         QObject::tr("*Acción autorizada*\nAcción: %1\nLa hizo: %2\nAutorizó: %3\nFecha: %4")
                             .arg(action, userName, authorizerName, QDateTime::currentDateTime().toString("dd/MM/yyyy HH:mm")));
}

void TelegramService::notifyLowStock(const Product &product) {
    StoreConfig cfg = StoreConfigRepository::load();
    if (!cfg.telegramEnabled) return;
    static TelegramService telegram;
    telegram.sendMessage(cfg.telegramBotToken, cfg.telegramChatId,
                         QObject::tr("*Inventario en mínimo crítico*\nProducto: %1\nExistencias: %2\nMínimo: %3")
                             .arg(product.title).arg(product.stock, 0, 'g', 6).arg(product.minStock, 0, 'g', 6));
}
