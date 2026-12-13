#pragma once
#include <QString>
#include <QByteArray>

// Deja el servidor PostgreSQL de la base central aceptando solo conexiones cifradas desde la red, sin consola ni
// scripts: todo por SQL con el superusuario, así funciona igual en Windows y Linux. Pensado para correr en la misma
// computadora del servidor (host "localhost"), donde la primera conexión todavía no va cifrada.
namespace ServerEncryption {

struct Request {
    QString host = "localhost";
    int port = 5432;
    QString superUser = "postgres";
    QString password;
    QString network;   // red de las cajas, ej. 192.168.1.0/24
    QString database;  // base de OpenPOS
    QString dbUser;    // usuario con el que entran las cajas
};

struct Result {
    QString error;          // vacío si todo salió bien
    QByteArray serverCert;  // PEM: la caja que lo preparó lo confía directamente
    QString fingerprint;    // para confirmar en las demás cajas
    bool needsRestart = false; // listen_addresses cambió: hay que reiniciar el servicio de PostgreSQL
    QString hbaBackup;      // copia de pg_hba.conf de antes
};

Result setup(const Request &r);

// Reescribe pg_hba.conf: las líneas "host" de esa base (o "all") que no son de esta misma computadora pasan a
// "hostssl", y agrega la línea de la red si falta. Aparte para poder probarlo sin servidor.
QStringList hardenHba(const QStringList &lines, const QString &database, const QString &dbUser, const QString &network);

}
