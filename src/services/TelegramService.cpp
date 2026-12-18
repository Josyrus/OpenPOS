#include "include/TelegramService.h"
#include "../database/include/StoreConfigRepository.h"
#include "../database/include/SaleRepository.h"
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QUrl>
#include <QUrlQuery>
#include <QJsonDocument>
#include <QJsonObject>

TelegramService::TelegramService(QObject *parent) : QObject(parent) {}

void TelegramService::sendMessage(const QString &botToken, const QString &chatId, const QString &text) {
    if (botToken.trimmed().isEmpty() || chatId.trimmed().isEmpty()) return;

    QUrl url(QString("https://api.telegram.org/bot%1/sendMessage").arg(botToken));
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");

    QJsonObject body;
    body["chat_id"] = chatId;
    body["text"] = text;
    body["parse_mode"] = "Markdown";

    QNetworkReply *reply = m_net.post(req, QJsonDocument(body).toJson());
    QObject::connect(reply, &QNetworkReply::finished, reply, [reply]() {
        reply->deleteLater();
    });
}

void TelegramService::notifyReturn(const ReturnRecord &ret) {
    StoreConfig cfg = StoreConfigRepository::load();
    if (cfg.telegramEnabled) {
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
