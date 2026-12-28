#include "include/PointPayment.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSettings>
#include <QTimer>
#include <QUuid>

static const QString PendingKey = QStringLiteral("mercadopago/pending");

PointApi::PointApi(const QString &token, QObject *parent)
    : QObject(parent), m_token(token.toUtf8()), m_net(new QNetworkAccessManager(this)) {}

void PointApi::send(const QByteArray &method, const QString &path, const QByteArray &body, const QString &key, const Done &done) {
    QNetworkRequest req(QUrl(baseUrl + path));
    req.setTransferTimeout(15000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy); // el token no va a otro servidor
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    req.setRawHeader("Authorization", "Bearer " + m_token);
    if (!key.isEmpty()) req.setRawHeader("X-Idempotency-Key", key.toUtf8());
    if (path.endsWith("/cancel")) req.setRawHeader("x-allow-cancelable-status", "at_terminal"); // aunque ya esté en la terminal
    QNetworkReply *reply = m_net->sendCustomRequest(req, method, body);
    connect(reply, &QNetworkReply::finished, this, [reply, done] {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray raw = reply->readAll();
        const QJsonDocument json = QJsonDocument::fromJson(raw);
        // Un 2xx cortado a la mitad no es una respuesta.
        const bool cut = status >= 200 && status < 300 && (reply->error() != QNetworkReply::NoError || !json.isObject());
        done(cut ? 0 : status, json.object());
    });
}

QString PointApi::errorText(int status, const QJsonObject &body) {
    if (status == 0) return QObject::tr("point_no_connection");
    if (status == 401) return QObject::tr("point_bad_token");
    const QJsonObject first = body["errors"].toArray().first().toObject();
    const QString code = first["code"].toString(body["error"].toString());
    if (code == "already_queued_order_for_terminal") return QObject::tr("point_terminal_busy");
    if (code == "forbidden_checking_terminal_owner") return QObject::tr("point_terminal_not_yours");
    const QString message = first["message"].toString(body["message"].toString());
    return QObject::tr("point_rejected_request").arg(message.isEmpty() ? code.isEmpty() ? QString::number(status) : code : message);
}

PointPayment::PointPayment(const QString &token, QObject *parent) : QObject(parent), m_api(new PointApi(token, this)) {}

std::optional<PointPayment::Attempt> PointPayment::pending() {
    const QJsonObject o = QJsonDocument::fromJson(QSettings().value(PendingKey).toByteArray()).object();
    if (o["key"].toString().isEmpty()) return std::nullopt;
    return Attempt{o["key"].toString(), o["body"].toString().toUtf8(), o["order"].toString(), o["amount"].toDouble(),
                   QDateTime::fromString(o["started"].toString(), Qt::ISODate), o["reference"].toString()};
}

void PointPayment::save() const {
    QSettings s;
    s.setValue(PendingKey, QJsonDocument(QJsonObject{{"key", m_attempt.key}, {"body", QString::fromUtf8(m_attempt.body)},
                                                     {"order", m_attempt.orderId}, {"amount", m_attempt.amount},
                                                     {"started", m_attempt.startedAt.toString(Qt::ISODate)},
                                                     {"reference", m_attempt.reference}}).toJson(QJsonDocument::Compact));
    s.sync(); // ya en el disco antes de seguir
}

void PointPayment::clear() {
    QSettings s;
    s.remove(PendingKey);
    s.sync();
}

void PointPayment::start(const QString &key, double amount, const QString &terminalId) {
    const QJsonObject order{
        {"type", "point"},
        {"external_reference", key},
        {"expiration_time", "PT5M"},
        {"transactions", QJsonObject{{"payments", QJsonArray{QJsonObject{{"amount", QString::number(amount, 'f', 2)}}}}}},
        {"config", QJsonObject{{"point", QJsonObject{{"terminal_id", terminalId}}}}}};
    m_attempt = {key, QJsonDocument(order).toJson(QJsonDocument::Compact), {}, amount, QDateTime::currentDateTime(), {}};
    save();
    create();
}

void PointPayment::resume() {
    const auto saved = pending();
    if (!saved) return finish(NotPaid);
    m_attempt = *saved;
    m_cancel = m_lost = true;
    emit stateChanged(Sending);
    if (!m_attempt.orderId.isEmpty()) return poll();
    // Sin número de orden: repetir la petición devuelve la original. La clave vale 24 h; después crearía otro cobro.
    if (m_attempt.startedAt.secsTo(QDateTime::currentDateTime()) > 23 * 3600) return finish(Unknown);
    create();
}

void PointPayment::cancel() {
    if (m_done) return;
    m_cancel = true;
    emit stateChanged(Cancelling);
    if (!m_attempt.orderId.isEmpty()) sendCancel();
}

void PointPayment::leave() { finish(Unknown); }

void PointPayment::later(void (PointPayment::*step)()) {
    if (!m_done) QTimer::singleShot(pollMs, this, [this, step] { if (!m_done) (this->*step)(); });
}

void PointPayment::create() {
    if (!m_cancel) emit stateChanged(Sending);
    m_api->send("POST", "/v1/orders", m_attempt.body, m_attempt.key, [this](int status, const QJsonObject &body) {
        if (m_done) return;
        if (status >= 200 && status < 300 && !body["id"].toString().isEmpty()) {
            m_attempt.orderId = body["id"].toString();
            save();
            return handleOrder(body);
        }
        // Sin respuesta, o "intenta más tarde": pudo haberse creado. Se repite igual, con la misma clave.
        if (status < 400 || status >= 500 || status == 408 || status == 423 || status == 429) {
            m_lost = true;
            emit stateChanged(Offline);
            return later(&PointPayment::create);
        }
        finish(m_lost ? Unknown : NotPaid, PointApi::errorText(status, body));
    });
}

void PointPayment::poll() {
    m_api->send("GET", "/v1/orders/" + m_attempt.orderId, {}, {}, [this](int status, const QJsonObject &body) {
        if (m_done) return;
        if (status == 200) return handleOrder(body);
        emit stateChanged(Offline);
        later(&PointPayment::poll);
    });
}

void PointPayment::sendCancel() {
    m_cancelSent = true;
    m_api->send("POST", "/v1/orders/" + m_attempt.orderId + "/cancel", {}, QUuid::createUuid().toString(QUuid::WithoutBraces),
                [this](int status, const QJsonObject &) {
        // La respuesta no decide nada: la siguiente consulta dice si se canceló o si ya se había pagado.
        if (m_done) return;
        if (status == 409) emit stateChanged(CancelOnTerminal);
        else if (status != 200 && status != 202) m_cancelSent = false; // no llegó: se repite tras la siguiente consulta
    });
}

void PointPayment::handleOrder(const QJsonObject &order) {
    const QString status = order["status"].toString();
    if (status == "processed") {
        const QJsonObject payment = order["transactions"].toObject()["payments"].toArray().first().toObject();
        m_attempt.reference = payment["reference_id"].toString();
        if (m_attempt.reference.isEmpty()) m_attempt.reference = m_attempt.orderId;
        save();
        return finish(Approved);
    }
    if (status == "failed") return finish(NotPaid, QObject::tr("point_card_declined"));
    if (status == "canceled") return finish(NotPaid, QObject::tr("point_canceled"));
    if (status == "expired") return finish(NotPaid, QObject::tr("point_expired"));
    if (status == "refunded") return finish(NotPaid, QObject::tr("point_refunded"));
    if (status == "action_required") return finish(Unknown); // Mercado Pago ya no lo actualiza: solo la terminal dice si se pagó
    if (m_cancel && !m_cancelSent) sendCancel();
    else if (!m_cancel) emit stateChanged(status == "created" ? Waiting : OnTerminal);
    later(&PointPayment::poll);
}

void PointPayment::finish(Outcome outcome, const QString &error) {
    if (m_done) return;
    m_done = true;
    if (outcome == NotPaid) clear();
    emit finished(outcome, error);
}
