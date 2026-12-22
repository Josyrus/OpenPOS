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
