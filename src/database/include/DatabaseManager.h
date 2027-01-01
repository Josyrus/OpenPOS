#pragma once
#include <QHash>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QString>
#include <QElapsedTimer>
#include <QSslCertificate>
#include <QVector>
#include "../models/User.h"

class QTimer;

// Una fila de la bitácora de autorizaciones (authorization_log): qué aprobó un supervisor y a quién.
struct AuthorizationEntry {
    QDateTime timestamp;
    QString action;         // como se mostró en la caja ("Hacer devoluciones", "Bajar la cantidad"...)
    QString userName;       // quién hizo la acción
    QString authorizerName; // quién la autorizó
};

// Una fila de la bitácora de borrados (deletion_log).
struct Deletion {
    QDateTime timestamp;
    QString table;    // users, customers, game_prompts o game_characters
    int rowId = 0;
    QString label;    // qué era (usuario, frase...); vacío en clientes
    QString userName; // quién lo borró
};

// Datos de la base central (PostgreSQL) que comparten varias cajas. host vacío = solo esta computadora (SQLite).
struct DbConnection {
    QString host;
    int port = 5432;
    QString name = "openpos";
    QString user;
    QString password;
    QByteArray serverCert; // PEM del certificado del servidor: la conexión va cifrada y solo a ese servidor
};

// Maneja la conexión y creación/migración del esquema, en SQLite o en la base central.
// El SQL de la app se escribe para que corra igual en los dos.
class DatabaseManager {
public:
    static DatabaseManager &instance();

    // La contraseña va en el llavero del sistema; solo si no hay llavero queda en texto plano en OpenPOS.conf (setSecret).
    static DbConnection central();
    static void saveCentral(const DbConnection &c);
    static QString secret(const QString &key); // del llavero del sistema, por computadora
    static void setSecret(const QString &key, const QString &value); // vacío = borrarlo
    static QString testConnection(const DbConnection &c, const QString &name = "openpos-prueba"); // vacío si conecta; si no, el error
    // Lee el certificado que presenta el servidor PostgreSQL (sin validarlo) para que el usuario confirme su huella.
    static QSslCertificate fetchServerCertificate(const QString &host, int port, QString *error);
    static QString fingerprint(const QSslCertificate &cert); // SHA-256 "AB:CD:...", como la imprime openssl

    static QString localPath(); // pos.db de esta computadora
    // Esta caja (computadora) en ventas, movimientos y cortes: un id que se crea una sola vez, y el nombre del equipo.
    static QString registerId();
    static QString registerName();
    bool open(const QString &sqlitePath); // a la base central si está configurada
    QString lastError() const { return m_error; }
    bool isCentral() const { return m_central; }
    // Base central: si el servidor se cayó o reinició, reabre la conexión sola (revisa cada 2 s como mucho).
    QSqlDatabase &db();
    // Transacciones de la app: mientras hay una abierta no se reconecta, para no guardar media venta.
    bool begin();
    bool commit();
    void rollback();

    // Venta sin conexión (base central). Cada caja guarda una copia de productos, usuarios y configuración;
    // si la central no responde, se lee de ahí y las ventas quedan pendientes en esa copia hasta reconectar.
    // Todo lo demás (devoluciones, inventario, productos, usuarios, corte) necesita la central.
    bool isOffline() const { return m_offline; }
    QSqlDatabase &readDb();  // para lecturas que sirven sin conexión: la central, o la copia si se cayó
    QSqlDatabase &cache() { return m_cache; }
    int pendingSales();      // ventas hechas sin conexión que faltan subir
    QString syncError() const { return m_syncError; } // por qué no subieron las que siguen pendientes; vacío si no hubo error
    void sync();             // sube las pendientes y, si no queda ninguna, actualiza la copia

    // Copia todo el pos.db local a una base central vacía (o solo con el admin que crea la primera caja).
    // Todo o nada: si algo falla, la central queda como estaba. Devuelve el error, o vacío; filas copiadas en *rows.
    static QString migrateToCentral(const QString &sqlitePath, const DbConnection &c, int *rows);
    // Respalda la base en uso (la central si está configurada, si no sqlitePath) a dest, un SQLite con el formato de pos.db.
    // Devuelve el error, o vacío. Lo usa OpenPOS --backup, antes de actualizar.
    static QString backup(const QString &sqlitePath, const QString &dest);
    // Lo mismo, a dir/pos-<fecha>.db (o central-<fecha>.db); el archivo queda en *path. keep > 0: borra los más viejos y deja
    // ese número. Uno con <archivo>.hold al lado es de retención legal: nunca se borra ni cuenta.
    static QString backupTo(const QString &sqlitePath, const QString &dir, int keep, QString *path = nullptr);
    // Cambia toda la tienda de esta computadora por la de source (un respaldo o una exportada); vacío = eliminarla y dejar una nueva.
    // Antes guarda la actual en backups/tiendas (la ruta queda en *saved; no se borra sola). Con error no cambia nada.
    // Si sale bien la base queda cerrada, para que nada de la sesión anterior se escriba en la nueva: hay que reiniciar OpenPOS.
    QString replaceStore(const QString &source, QString *saved);
    // Tras eliminar la tienda: borra saved y los respaldos de cortes y actualizaciones. Las demás copias de backups/tiendas
    // pueden ser de otra tienda y se quedan. Devuelve lo que no se borró: sin permiso, USB desconectada o retención legal (.hold).
    QStringList removeBackups(const QString &saved);
    static QString cutBackupDir();   // donde respalda esta caja al hacer corte (Configuración → Sistema)
    // Respaldo automático, al cerrar OpenPOS (main.cpp). En partes, para no repetir las fotos de los productos cada día:
    //   productos-<fecha>.db  solo si cambiaron; se quedan el último y el anterior
    //   clientes-<fecha>.db   solo si cambiaron; los 30 más recientes
    //   ventas-<fecha>.db     todo lo demás (ventas, cortes, inventario, usuarios, configuración...); uno por día, semana o mes
    // Se recuperan importando el de ventas, con los otros dos en la misma carpeta.
    static QString backupParts(const QString &sqlitePath, const QString &dir);
    static QString autoBackupDir();
    static bool autoBackupDue();    // el último es de antes de ayer o no hay: no se cerró bien, o nunca se cierra
    static QString backupEvery();   // "day", "week" o "month"
    static QDate backupPeriodStart(const QString &every, const QDate &today); // el día, el lunes o el primero del mes
    static QString missingBackupDir(); // el error si la carpeta elegida no está (USB desconectada); vacío si está
    static QString backupAfterCut(); // shortcut: la ventana espera a que termine; pasarlo a otro hilo si la base crece a cientos de MB

    // Borra la fila id de table y deja constancia en deletion_log, en una sola transacción: o las dos cosas o ninguna.
    // labelSql es la columna (o NULL) que se anota como "qué era". false si no existía o no se pudo (p. ej. llave foránea).
    // [related]: DELETEs con un ? (el id) que van antes, en la misma transacción.
    bool removeLogged(const QString &table, const QString &labelSql, int id, const User &by, const QStringList &related = {});
    static QVector<Deletion> deletions(); // la más reciente primero
    // Deja constancia de que authorizer aprobó action de by. false si no se pudo escribir (p. ej. sin conexión).
    static bool logAuthorization(const QString &action, const User &by, const User &authorizer);
    static QVector<AuthorizationEntry> authorizations(); // la más reciente primero

    // Crea las tablas o pone al día las de una versión anterior. El error (y la base queda como estaba), o vacío.
    static QString createSchema(QSqlDatabase db);

    // Ejecuta un INSERT ... RETURNING id ya preparado; -1 si falla. (lastInsertId no sirve en PostgreSQL.)
    static int insertReturningId(QSqlQuery &q);

private:
    DatabaseManager() = default;
    static QString ddl(const QSqlDatabase &db, QString sql); // tipos de SQLite -> PostgreSQL
    static QString migrate(QSqlDatabase db);
    static void migrateProductImages(QSqlDatabase db);
    static QString migrateUserRoles(QSqlDatabase db);
    // store_config solo guarda la ruta del logo: el respaldo lleva además la imagen, en la tabla store_logo, que solo existe ahí.
    static QString writePart(QSqlDatabase src, const QString &file, const QString &kind, const QStringList &partTables);
    static QString joinParts(QSqlDatabase db, const QString &source); // si source es una parte, le agrega las otras
    static QString packLogo(const QString &file);
    static QString unpackLogo(QSqlDatabase db, const QString &dir, QString *logo); // a dir/logo-<hash>.png; quita la tabla
    // Copia las filas de table (las de where, si se da) de src a dst (columnas en común), sin manejar la transacción. Error, o vacío.
    static QString copyTable(QSqlDatabase src, QSqlDatabase dst, const QString &table, int *rows, const QString &where = {});
    void goOffline();
    void probe();      // en otro hilo, para no congelar la caja mientras el servidor no responde
    void reconnect();
    void refreshCache();

    QSqlDatabase m_db;
    bool m_opened = false;
    bool m_central = false;
    bool m_inTransaction = false;
    bool m_offline = false;
    bool m_probing = false;
    QSqlDatabase m_cache;
    QHash<int, QString> m_copied; // producto -> xmin de su renglón en la central cuando se copió a m_cache
    QTimer *m_probe = nullptr;
    QElapsedTimer m_lastCheck;
    QString m_error;
    QString m_syncError;
};
