#include "include/TelegramService.h"
#include "../database/include/StoreConfigRepository.h"
#include "../database/include/SaleRepository.h"
#include "../database/include/DatabaseManager.h"
#include "../models/StoredText.h"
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

QString TelegramService::errorText(int status, const QByteArray &body) {
    if (status == 200) return {};
    if (status == 0) return QObject::tr("telegram_could_not_connect_telegram_check");
    if (status == 401 || status == 404) return QObject::tr("telegram_bot_token_not_valid_copy");
    const QJsonObject answer = QJsonDocument::fromJson(body).object();
    const QString description = answer["description"].toString();
    // Un grupo que pasa a supergrupo (p. ej. al hacer administrador al bot) cambia de ID.
    if (const qint64 moved = answer["parameters"].toObject()["migrate_to_chat_id"].toInteger(); moved != 0)
        return QObject::tr("telegram_group_chat_id_changed_enter").arg(moved);
    if (description.contains("kicked") || description.contains("not a member") || description.contains("not enough rights") || description.contains("have no rights"))
        return QObject::tr("telegram_bot_cannot_write_group_add");
    if (description.contains("chat not found") || description.contains("bot was blocked") || description.contains("can't initiate")
        || description.contains("to bots") || description.contains("to the bot"))
        return QObject::tr("telegram_bot_cannot_write_chat_person");
    return QObject::tr("telegram_telegram_rejected_message").arg(description.isEmpty() ? QString::number(status) : description);
}

void TelegramService::sendMessage(const QString &botToken, const QString &chatId, const QString &text,
                                  const std::function<void(const QString &)> &done) {
    if (botToken.trimmed().isEmpty() || chatId.trimmed().isEmpty()) {
        if (done) done(QObject::tr("telegram_bot_token_chat_id_missing"));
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
        // No se usa errorString(): trae la URL, y con ella el token.
        const QString error = errorText(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), reply->readAll());
        if (!error.isEmpty()) qWarning() << "Telegram:" << error;
        if (done) done(error);
    });
}

TelegramService &TelegramService::instance() {
    static TelegramService telegram;
    return telegram;
}

void TelegramService::notify(const QString &event, const QString &text, const std::function<void()> &sent) {
    const StoreConfig cfg = StoreConfigRepository::load();
    if (!cfg.notifies(event)) return;
    instance().sendMessage(cfg.telegramBotToken, cfg.telegramChatId, text, [sent](const QString &error) {
        if (!error.isEmpty()) emit instance().failed(error);
        else if (sent) sent();
    });
}

void TelegramService::notifyReturn(const ReturnRecord &ret) {
    if (!StoreConfigRepository::load().notifies("devoluciones")) {
        SaleRepository::markReturnNotified(ret.id);
        return;
    }
    notify("devoluciones", QObject::tr("telegram_return_registered")
               .arg(ret.productTitle)
               .arg(ret.quantity)
               .arg(ret.sellerName)
               .arg(ret.reason.isEmpty() ? QObject::tr("telegram_reason_not_given") : StoredText::showReason(ret.reason))
               .arg(ret.saleId)
               .arg(ret.refund, 0, 'f', 2),
           [id = ret.id] {
               SaleRepository::markReturnNotified(id);
               emit instance().returnNotified();
           });
}

void TelegramService::notifySaleCancelled(const QVector<ReturnRecord> &rows) {
    const auto markAll = [rows] {
        for (const ReturnRecord &r : rows) SaleRepository::markReturnNotified(r.id);
    };
    if (!StoreConfigRepository::load().notifies("devoluciones")) return markAll();
    double refund = 0;
    QStringList products;
    for (const ReturnRecord &r : rows) {
        refund += r.refund;
        products << r.productTitle;
    }
    const ReturnRecord &first = rows.first();
    notify("devoluciones", QObject::tr("telegram_receipt_fully_canceled_sale_refund")
               .arg(QString::number(first.saleId), QString::number(refund, 'f', 2), first.sellerName, StoredText::showReason(first.reason), products.join(", ").left(3000)), // Telegram: 4096 letras
           [markAll] {
               markAll();
               emit instance().returnNotified();
           });
}

void TelegramService::notifyCashMovement(const CashMovement &m) {
    const QString title = m.kind == "apertura" ? QObject::tr("cut_opening")
                          : m.kind == "entrada" ? QObject::tr("cut_cash_in") : QObject::tr("cut_cash_out");
    notify(m.kind == "apertura" ? "apertura" : "movimientos", QObject::tr("telegram_cashier_amount_reason_date")
               .arg(title, m.sellerName).arg(m.amount, 0, 'f', 2)
               .arg(m.reason.isEmpty() ? QString("-") : StoredText::showReason(m.reason), m.timestamp.toString("dd/MM/yyyy HH:mm")));
}

void TelegramService::notifyAuthorization(const QString &action, const QString &userName, const QString &authorizerName) {
    notify("autorizaciones", QObject::tr("telegram_authorized_action_action_done_authorized")
               .arg(action, userName, authorizerName, QDateTime::currentDateTime().toString("dd/MM/yyyy HH:mm")));
}

void TelegramService::notifyAdminLogin(const User &user, bool phone) {
    if (!user.isAdmin()) return;
    notify("admin", QObject::tr("telegram_admin_signed_in")
               .arg(user.fullName, user.username, DatabaseManager::registerName() + (phone ? " · " + QObject::tr("common_phone") : QString()),
                    QDateTime::currentDateTime().toString("dd/MM/yyyy HH:mm")));
}

void TelegramService::notifyLowStock(const Product &product) {
    notify("inventario", QObject::tr("telegram_stock_critical_minimum_product_stock")
               .arg(product.title, Product::quantityText(product.stock, product.soldByWeight), Product::quantityText(product.minStock, product.soldByWeight)));
}
