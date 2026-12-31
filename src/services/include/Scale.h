#pragma once
#include <QElapsedTimer>
#include <QSerialPort>
#include <QTimer>
#include <QVector>
#include <optional>

// Báscula de mostrador por puerto serie (RS-232 o USB que se ve como puerto COM). Por computadora: QSettings scale/model,
// scale/port y scale/baud. Pregunta el peso varias veces por segundo mientras exista.
class Scale : public QObject {
    Q_OBJECT
public:
    enum Protocol { Torrey, CasType2, CasType6 };
    struct Model {
        QString key; // se guarda en QSettings: no cambiarla
        QString name;
        Protocol protocol;
    };
    static const QVector<Model> &models();
    static bool configured();

    // Linux: los puertos serie son de un grupo (uucp en Arch, dialout en Debian) y el usuario tiene que estar en él.
    struct Permission {
        QString group;        // vacío = no falta nada
        bool granted = false; // ya se agregó, pero cuenta hasta volver a entrar a la sesión
    };
    static Permission missingPermission();
    static std::pair<QString, QStringList> permissionCommand(const QString &group); // pide la contraseña de administrador

    struct Reading {
        double grams = 0;
        bool stable = false; // lo que dice la báscula; reading() además pide dos lecturas iguales
        bool metric = true;  // false = está en libras u onzas
    };
    // Saca de [buffer] la primera respuesta completa. Sin ninguna, deja lo que haya para juntarlo con lo que siga llegando.
    static std::optional<Reading> take(Protocol protocol, QByteArray &buffer);

    explicit Scale(QObject *parent = nullptr);

signals:
    // grams > 0: peso estable, se puede cobrar. 0 = todavía no, y [status] dice por qué.
    void reading(double grams, const QString &status);

private:
    void ask();
    void receive();
    Protocol m_protocol = Torrey;
    QSerialPort m_port;
    QTimer m_timer;
    QElapsedTimer m_answered; // desde la última respuesta
    QByteArray m_buffer;
    double m_last = -1;
};
