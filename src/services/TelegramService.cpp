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

QString TelegramService::errorText(int status, const QByteArray &body) {
    if (status == 200) return {};
    if (status == 0) return QObject::tr("No se pudo conectar con Telegram: revisa el internet de esta computadora.");
    if (status == 401 || status == 404) return QObject::tr("El token del bot no es válido: cópialo completo de BotFather.");
    const QJsonObject answer = QJsonDocument::fromJson(body).object();
    const QString description = answer["description"].toString();
    // Un grupo que pasa a supergrupo (p. ej. al hacer administrador al bot) cambia de ID.
    if (const qint64 moved = answer["parameters"].toObject()["migrate_to_chat_id"].toInteger(); moved != 0)
        return QObject::tr("El grupo cambió de Chat ID: en Configuración → Telegram pon %1.").arg(moved);
    if (description.contains("kicked") || description.contains("not a member") || description.contains("not enough rights") || description.contains("have no rights"))
        return QObject::tr("El bot no puede escribir en ese grupo: agrégalo de nuevo y dale permiso de enviar mensajes.");
    if (description.contains("chat not found") || description.contains("bot was blocked") || description.contains("can't initiate")
        || description.contains("to bots") || description.contains("to the bot"))
        return QObject::tr("El bot no puede escribir a ese chat. En una persona: que abra el bot en Telegram y pulse Iniciar. "
                           "En un grupo: agrega el bot, y el Chat ID lleva el signo menos (-).");
    return QObject::tr("Telegram rechazó el mensaje: %1").arg(description.isEmpty() ? QString::number(status) : description);
}

void TelegramService::sendMessage(const QString &botToken, const QString &chatId, const QString &text,
                                  const std::function<void(const QString &)> &done) {
    if (botToken.trimmed().isEmpty() || chatId.trimmed().isEmpty()) {
        if (done) done(QObject::tr("Falta el token del bot o el Chat ID. El token se pone en cada computadora."));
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
    notify("devoluciones", QString("*Devolución registrada*\nVenta: #%5\nProducto: %1\nCantidad: %2\nReembolso: $%6\nVendedor: %3\nMotivo: %4")
               .arg(ret.productTitle)
               .arg(ret.quantity)
               .arg(ret.sellerName)
               .arg(ret.reason.isEmpty() ? "(sin especificar)" : ret.reason)
               .arg(ret.saleId)
               .arg(ret.refund, 0, 'f', 2),
           [id = ret.id] {
               SaleRepository::markReturnNotified(id);
               emit instance().returnNotified();
           });
}

void TelegramService::notifyCashMovement(const CashMovement &m) {
    const QString title = m.kind == "apertura" ? QObject::tr("Apertura de caja")
                          : m.kind == "entrada" ? QObject::tr("Entrada de efectivo") : QObject::tr("Salida de efectivo");
    notify(m.kind == "apertura" ? "apertura" : "movimientos", QObject::tr("*%1*\nVendedor: %2\nMonto: $%3\nMotivo: %4\nFecha: %5")
               .arg(title, m.sellerName).arg(m.amount, 0, 'f', 2)
               .arg(m.reason.isEmpty() ? "-" : m.reason, m.timestamp.toString("dd/MM/yyyy HH:mm")));
}

void TelegramService::notifyAuthorization(const QString &action, const QString &userName, const QString &authorizerName) {
    notify("autorizaciones", QObject::tr("*Acción autorizada*\nAcción: %1\nLa hizo: %2\nAutorizó: %3\nFecha: %4")
               .arg(action, userName, authorizerName, QDateTime::currentDateTime().toString("dd/MM/yyyy HH:mm")));
}

void TelegramService::notifyLowStock(const Product &product) {
    notify("inventario", QObject::tr("*Inventario en mínimo crítico*\nProducto: %1\nExistencias: %2\nMínimo: %3")
               .arg(product.title).arg(product.stock, 0, 'g', 6).arg(product.minStock, 0, 'g', 6));
}
