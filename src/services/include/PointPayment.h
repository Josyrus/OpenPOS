#pragma once
#include <QByteArray>
#include <QDateTime>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <functional>
#include <optional>

class QNetworkAccessManager;

// Peticiones a la API de Mercado Pago. El token nunca sale en errores ni en el registro.
class PointApi : public QObject {
    Q_OBJECT
public:
    explicit PointApi(const QString &token, QObject *parent = nullptr);
    using Done = std::function<void(int status, const QJsonObject &body)>; // status 0 = sin respuesta
    // key: X-Idempotency-Key; repetir una petición con la misma clave no la hace dos veces. Vacía = no se manda.
    void send(const QByteArray &method, const QString &path, const QByteArray &body, const QString &key, const Done &done);
    static QString errorText(int status, const QJsonObject &body); // para mostrar
    static inline QString baseUrl = QStringLiteral("https://api.mercadopago.com"); // las pruebas la cambian

private:
    QByteArray m_token;
    QNetworkAccessManager *m_net; // hijo, no miembro: al destruirse ya no llegan respuestas a medias
};

// Un cobro en la terminal Mercado Pago Point de esta caja. Se guarda en QSettings antes de enviarse y sigue ahí hasta que
// la venta queda registrada (clear): si se va la red o se cierra la app, resume() averigua en qué terminó.
class PointPayment : public QObject {
    Q_OBJECT
public:
    struct Attempt {
        QString key;       // clave de idempotencia, referencia externa y uuid de la venta: la misma en los tres
        QByteArray body;   // lo que se envió: al repetirlo tiene que ser idéntico
        QString orderId;   // vacío = no llegó la respuesta
        double amount = 0;
        QDateTime startedAt;
        QString reference; // número de operación
    };
    enum Outcome { Approved, NotPaid, Unknown }; // Unknown: no se pudo confirmar; el intento queda guardado
    enum State { Sending, Waiting, OnTerminal, Offline, Cancelling, CancelOnTerminal };

    explicit PointPayment(const QString &token, QObject *parent = nullptr);
    void start(const QString &key, double amount, const QString &terminalId);
    void resume(); // el intento guardado: si nadie lo ha pagado, lo cancela
    void cancel(); // termina cuando Mercado Pago lo confirma: el cliente pudo pagar antes
    void leave();  // deja de esperar sin saber: Unknown

    static std::optional<Attempt> pending();
    static void clear();
    static inline int pollMs = 3000;

signals:
    void stateChanged(PointPayment::State state);
    void finished(PointPayment::Outcome outcome, const QString &error);

private:
    void create();
    void poll();
    void sendCancel();
    void later(void (PointPayment::*step)());
    void handleOrder(const QJsonObject &order);
    void finish(Outcome outcome, const QString &error = {});
    void save() const;

    PointApi *m_api;
    Attempt m_attempt;
    bool m_lost = false;     // una creación se quedó sin respuesta: la orden pudo existir aunque la siguiente se rechace
    bool m_cancel = false;
    bool m_cancelSent = false;
    bool m_done = false;
};
