#include "include/DatabaseManager.h"
#include "include/RoleRepository.h"
#include "include/SaleRepository.h"
#include <QObject>
#include <QSqlQuery>
#include <QSqlError>
#include <QDebug>
#include <QDateTime>
#include <QLockFile>
#include <QFile>
#include <QSettings>
#include <QSysInfo>
#include <QUuid>
#include <QSqlRecord>
#include <QSqlField>
#include <QStandardPaths>
#include <QDir>
#include <QFileInfo>
#include <QSaveFile>
#include <QImageReader>
#include <QSslSocket>
#include <QDataStream>
#include <QCryptographicHash>
#include <QTimer>
#include <QThread>
#include <QEventLoop>
#include <QHash>
#include <QSet>
#include <QCoreApplication>
#include <qt6keychain/keychain.h>
#include <filesystem>
#include <memory>

// Versión del esquema que esta versión de OpenPOS necesita; la de cada base está en schema_version.
// Para cambiarlo: súbela en uno y agrega al final de migrate() un bloque if (version < N). No edites los pasos anteriores: las
// bases que ya pasaron por ellos no los repiten. Solo agregar (columnas, tablas): puede haber cajas con la versión anterior.
constexpr int SchemaVersion = 18;

DatabaseManager &DatabaseManager::instance() {
    static DatabaseManager mgr;
    return mgr;
}

// libpq pide el certificado del servidor en un archivo. Un nombre por certificado: escribirlo dos veces
// (p. ej. desde la sonda en otro hilo) deja el mismo contenido.
static QString serverCertPath(const QByteArray &pem) {
    const QString path = QFileInfo(DatabaseManager::localPath()).dir().filePath(
        "central-" + QCryptographicHash::hash(pem, QCryptographicHash::Sha256).toHex().left(16) + ".crt");
    if (!QFile::exists(path)) {
        QSaveFile f(path);
        if (f.open(QIODevice::WriteOnly)) {
            f.write(pem);
            f.commit();
        }
    }
    return path;
}

static QSqlDatabase connectTo(const DbConnection &c, const QString &name) {
    QSqlDatabase db = QSqlDatabase::addDatabase("QPSQL", name);
    db.setHostName(c.host);
    db.setPort(c.port);
    db.setDatabaseName(c.name);
    db.setUserName(c.user);
    db.setPassword(c.password);
    // Sin red, TCP espera minutos: estos límites hacen que una conexión muerta falle en ~5-10 s y no congele la app.
    QString options = "connect_timeout=5;keepalives_idle=10;keepalives_interval=3;keepalives_count=2;tcp_user_timeout=5000";
    // Cifrada y solo con el servidor de ese certificado (autofirmado: él mismo es la raíz). Sin certificado, no conecta.
    // Entre comillas: la ruta de Windows puede llevar espacios ("C:/Users/Juan Pérez/...").
    QString path = serverCertPath(c.serverCert);
    path.replace('\\', "/").replace('\'', "\\'");
    options += ";sslmode=verify-ca;sslrootcert='" + path + "'";
    db.setConnectOptions(options);
    return db;
}

// Secretos (contraseña de la central, token de Telegram) en el llavero del sistema: Administrador de credenciales en
// Windows, Secret Service/KWallet en Linux; no en QSettings (registro o .ini en texto plano). El servicio es el nombre
// de la app, así las pruebas no pisan los de la app.
static bool runKeychainJob(QKeychain::Job &job, const QString &key) {
    job.setAutoDelete(false);
    job.setKey(key);
    QEventLoop loop;
    QObject::connect(&job, &QKeychain::Job::finished, &loop, &QEventLoop::quit);
    job.start();
    loop.exec();
    return job.error() == QKeychain::NoError || job.error() == QKeychain::EntryNotFound;
}

static QHash<QString, QString> &secretCache() { // load() se llama muy seguido: no ir al llavero cada vez
    static QHash<QString, QString> cache;
    return cache;
}

static QSet<QString> &unreadSecrets() { // el llavero no respondió: se desconoce su valor, que no es lo mismo que vacío
    static QSet<QString> keys;
    return keys;
}

// El llavero puede tardar en estar listo (OpenPOS abre al encender la computadora). Sin QEventLoop: ver secret().
static void retrySecretLater(const QString &key) {
    QTimer::singleShot(30000, qApp, [key] {
        if (!unreadSecrets().contains(key)) return;
        auto *job = new QKeychain::ReadPasswordJob(QCoreApplication::applicationName());
        job->setKey(key);
        QObject::connect(job, &QKeychain::Job::finished, qApp, [job, key] {
            if (!unreadSecrets().contains(key)) return; // mientras tanto se guardó otro valor
            if (job->error() == QKeychain::NoError || job->error() == QKeychain::EntryNotFound) {
                unreadSecrets().remove(key);
                secretCache().insert(key, job->textData());
            } else if (job->error() != QKeychain::AccessDeniedByUser) { // si no quiso abrirlo, no se le insiste
                retrySecretLater(key);
            }
        });
        job->start();
    });
}

QString DatabaseManager::secret(const QString &key) {
    if (secretCache().contains(key)) return secretCache().value(key);
    // En QSettings: de una versión anterior, o de cuando no había llavero. Se intenta pasar al llavero.
    QString value = QSettings().value(key).toString();
    if (!value.isEmpty()) {
        setSecret(key, value);
        return value;
    }
    QKeychain::ReadPasswordJob job(QCoreApplication::applicationName());
    const bool ok = runKeychainJob(job, key);
    // También si falló: esperar al llavero procesa eventos, y hacerlo en cada load() cerraba la app al mostrar Ventas.
    secretCache().insert(key, job.textData());
    if (!ok) {
        qWarning() << "No se pudo leer" << key << "del llavero del sistema:" << job.errorString();
        unreadSecrets().insert(key);
        if (job.error() != QKeychain::AccessDeniedByUser) retrySecretLater(key);
    }
    return job.textData();
}

void DatabaseManager::setSecret(const QString &key, const QString &value) {
    if (value.isEmpty() && unreadSecrets().contains(key)) return; // vacío porque no se pudo leer: no borrar el guardado
    unreadSecrets().remove(key);
    secretCache().insert(key, value);
    QSettings s;
    bool ok;
    if (value.isEmpty()) {
        QKeychain::DeletePasswordJob job(QCoreApplication::applicationName());
        ok = runKeychainJob(job, key);
    } else {
        QKeychain::WritePasswordJob job(QCoreApplication::applicationName());
        job.setTextData(value);
        ok = runKeychainJob(job, key);
        if (!ok) qWarning() << "No se pudo guardar" << key << "en el llavero del sistema:" << job.errorString();
    }
    // Sin llavero (p. ej. Linux sin Secret Service) se queda en QSettings como antes: perderlo dejaría la caja sin él.
    if (ok || value.isEmpty()) s.remove(key);
    else s.setValue(key, value);
}

DbConnection DatabaseManager::central() {
    QSettings s;
    DbConnection c;
    c.host = s.value("db/host").toString();
    c.port = s.value("db/port", c.port).toInt();
    c.name = s.value("db/name", c.name).toString();
    c.user = s.value("db/user").toString();
    c.serverCert = s.value("db/servercert").toByteArray();
    if (!c.host.isEmpty()) c.password = secret("db/password");
    return c;
}

void DatabaseManager::saveCentral(const DbConnection &c) {
    QSettings s;
    if (c.host.isEmpty()) {
        s.remove("db");
        setSecret("db/password", {});
        return;
    }
    s.setValue("db/host", c.host);
    s.setValue("db/port", c.port);
    s.setValue("db/name", c.name);
    s.setValue("db/user", c.user);
    setSecret("db/password", c.password);
    s.setValue("db/servercert", c.serverCert);
}

QSslCertificate DatabaseManager::fetchServerCertificate(const QString &host, int port, QString *error) {
    QSslSocket sock;
    sock.connectToHost(host, port);
    if (!sock.waitForConnected(5000)) {
        *error = QObject::tr("database_could_not_connect_host").arg(host, sock.errorString());
        return {};
    }
    // Así pide PostgreSQL pasar a cifrado (SSLRequest): largo 8 y el código 80877103, en orden de red.
    QByteArray request;
    QDataStream(&request, QIODevice::WriteOnly) << quint32(8) << quint32(80877103);
    sock.write(request);
    if (!sock.waitForReadyRead(5000) || sock.read(1) != "S") {
        *error = QObject::tr("database_server_not_encrypted");
        return {};
    }
    sock.setPeerVerifyMode(QSslSocket::QueryPeer); // solo leerlo: el usuario decide si confía en su huella
    sock.startClientEncryption();
    if (!sock.waitForEncrypted(5000) || sock.peerCertificate().isNull()) {
        *error = QObject::tr("database_could_not_read_certificate").arg(sock.errorString());
        return {};
    }
    return sock.peerCertificate();
}

QString DatabaseManager::fingerprint(const QSslCertificate &cert) {
    return cert.digest(QCryptographicHash::Sha256).toHex(':').toUpper();
}

QString DatabaseManager::testConnection(const DbConnection &c, const QString &name) {
    if (c.serverCert.isEmpty()) return QObject::tr("database_certificate_not_confirmed");
    QString error;
    {
        QSqlDatabase db = connectTo(c, name);
        if (!db.open()) error = db.lastError().text();
        db.close();
    }
    QSqlDatabase::removeDatabase(name);
    return error;
}

QString DatabaseManager::localPath() {
    // Fuera de la carpeta de compilación: borrar build/ o abrir la app desde otro lado no pierde datos.
    // Linux: ~/.local/share/OpenPOS   Windows: %LOCALAPPDATA%/OpenPOS
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/OpenPOS";
    QDir().mkpath(dir);
    return dir + "/pos.db";
}

QString DatabaseManager::registerId() {
    QSettings s;
    QString id = s.value("register/id").toString();
    if (id.isEmpty()) {
        id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        s.setValue("register/id", id);
    }
    return id;
}

QString DatabaseManager::registerName() { return QSysInfo::machineHostName(); }

// Padres antes que hijos, por las llaves foráneas.
static const QStringList tables = {"roles", "users", "products", "custom_fields", "product_components", "product_models", "suppliers", "store_config", "sales", "sale_items",
                                   "returns", "cash_cuts", "cash_movements", "stock_entries", "product_lots", "customers", "customer_payments",
                                   "dining_tables", "table_sessions", "table_items", "table_requests", "waiter_ratings", "game_characters", "game_prompts", "promotions", "vouchers", "orders", "order_items", "deletion_log", "authorization_log"};

QString DatabaseManager::migrateToCentral(const QString &sqlitePath, const DbConnection &c, int *rows) {
    *rows = 0;
    if (!QFile::exists(sqlitePath)) return QObject::tr("database_no_local_data").arg(sqlitePath);

    QString error;
    {
        QSqlDatabase src = QSqlDatabase::addDatabase("QSQLITE", "openpos-origen");
        src.setDatabaseName(sqlitePath);
        src.setConnectOptions("QSQLITE_OPEN_READONLY"); // el pos.db local no se toca
        QSqlDatabase dst = connectTo(c, "openpos-destino");

        auto copyAll = [&]() -> QString {
            const QString schema = createSchema(dst);
            if (!schema.isEmpty()) return schema;
            // Vacía = no hay nada que perder: a lo más el admin y la configuración que crea la primera caja.
            for (const QString &t : tables) {
                QSqlQuery count(dst);
                if (!count.exec("SELECT COUNT(*) FROM " + t) || !count.next())
                    return QObject::tr("database_could_not_check_central").arg(count.lastError().text());
                if (count.value(0).toInt() > (t == "users" || t == "store_config" ? 1 : t == "roles" ? 5 : 0)) // roles: los iniciales
                    return QObject::tr("database_central_has_data").arg(t);
            }

            if (!dst.transaction()) return dst.lastError().text();
            for (const QString &t : {QString("store_config"), QString("users"), QString("roles")}) {
                QSqlQuery del(dst);
                if (!del.exec("DELETE FROM " + t)) {
                    dst.rollback();
                    return del.lastError().text();
                }
            }

            const QStringList srcTables = src.tables();
            for (const QString &t : tables) {
                if (!srcTables.contains(t)) continue; // pos.db de una versión vieja
                const QString e = copyTable(src, dst, t, rows);
                if (!e.isEmpty()) {
                    dst.rollback();
                    return e;
                }
            }
            return dst.commit() ? QString() : dst.lastError().text();
        };

        if (!src.open()) error = QObject::tr("database_could_not_open_local").arg(src.lastError().text());
        else if (!dst.open()) error = QObject::tr("database_could_not_connect_central").arg(dst.lastError().text());
        else error = copyAll();
        if (!error.isEmpty()) *rows = 0; // se deshizo todo
        src.close();
        dst.close();
    }
    QSqlDatabase::removeDatabase("openpos-origen");
    QSqlDatabase::removeDatabase("openpos-destino");
    return error;
}

QString DatabaseManager::backup(const QString &sqlitePath, const QString &dest) {
    if (QFile::exists(dest)) return QObject::tr("database_file_exists").arg(dest); // nunca encima de otro archivo
    const DbConnection c = central();
    QString error;
    {
        QSqlDatabase out = QSqlDatabase::addDatabase("QSQLITE", "openpos-respaldo");
        if (c.host.isEmpty()) {
            // VACUUM INTO da una copia completa y consistente aunque la app tenga la base abierta.
            out.setDatabaseName(sqlitePath);
            out.setConnectOptions("QSQLITE_OPEN_READONLY");
            QSqlQuery q(out);
            if (!out.open()) error = out.lastError().text();
            else if (!q.prepare("VACUUM INTO ?")) error = q.lastError().text();
            else {
                q.addBindValue(dest);
                if (!q.exec()) error = q.lastError().text();
            }
        } else {
            // Central: sus tablas se copian a un archivo con el formato de pos.db (se restaura con migrateToCentral).
            out.setDatabaseName(dest);
            QSqlDatabase src = connectTo(c, "openpos-respaldo-central");
            auto copyAll = [&]() -> QString {
                QSqlQuery snap(src); // una sola foto: ventas y sus renglones cuadran aunque otra caja venda mientras tanto
                if (!snap.exec("BEGIN ISOLATION LEVEL REPEATABLE READ READ ONLY")) return snap.lastError().text();
                const QString schema = createSchema(out);
                if (!schema.isEmpty()) return schema;
                if (!out.transaction()) return out.lastError().text();
                for (const QString &t : {QString("store_config"), QString("users")}) // createSchema ya puso la fila por omisión
                    QSqlQuery(out).exec("DELETE FROM " + t);
                int rows = 0;
                for (const QString &t : tables) {
                    const QString e = copyTable(src, out, t, &rows);
                    if (!e.isEmpty()) return e;
                }
                QSqlQuery(src).exec("COMMIT");
                return out.commit() ? QString() : out.lastError().text();
            };
            if (!src.open()) error = QObject::tr("database_could_not_connect_central").arg(src.lastError().text());
            else if (!out.open()) error = out.lastError().text();
            else error = copyAll();
            src.close();
        }
        out.close();
    }
    QSqlDatabase::removeDatabase("openpos-respaldo");
    QSqlDatabase::removeDatabase("openpos-respaldo-central");
    if (error.isEmpty()) error = packLogo(dest);
    if (!error.isEmpty()) QFile::remove(dest); // no dejar un respaldo a medias que parezca bueno
    return error;
}

QString DatabaseManager::packLogo(const QString &file) {
    const auto pack = [&file]() -> QString {
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "openpos-logo");
        db.setDatabaseName(file);
        if (!db.open()) return db.lastError().text();
        if (db.tables().contains("store_logo")) return {}; // copia de un respaldo: ya trae el suyo
        QString path;
        {
            QSqlQuery q(db);
            if (q.exec("SELECT logo_path FROM store_config WHERE id = 1") && q.next()) path = q.value(0).toString();
        }
        QFile image(path);
        if (path.isEmpty() || !QImageReader(path).canRead() || !image.open(QIODevice::ReadOnly)) return {}; // sin logo, o ya no está
        QSqlQuery q(db);
        if (!q.exec("CREATE TABLE store_logo (image BLOB NOT NULL)") || !q.prepare("INSERT INTO store_logo (image) VALUES (?)")) return q.lastError().text();
        q.addBindValue(image.readAll());
        return q.exec() ? QString() : q.lastError().text();
    };
    const QString error = pack();
    QSqlDatabase::removeDatabase("openpos-logo");
    return error;
}

QString DatabaseManager::unpackLogo(QSqlDatabase db, const QString &dir, QString *logo) {
    if (!db.tables().contains("store_logo")) return {};
    QByteArray image;
    {
        QSqlQuery q(db);
        if (q.exec("SELECT image FROM store_logo") && q.next()) image = q.value(0).toByteArray();
    }
    if (!image.isEmpty()) {
        const QString path = dir + "/logo-" + QCryptographicHash::hash(image, QCryptographicHash::Sha256).toHex().left(16) + ".png"; // Qt ve el formato en el contenido
        QSaveFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write(image) != image.size() || !f.commit())
            return QObject::tr("update_could_not_write").arg(path, f.errorString());
        QSqlQuery q(db);
        q.prepare("UPDATE store_config SET logo_path = ? WHERE id = 1");
        q.addBindValue(path);
        if (!q.exec()) return q.lastError().text();
        *logo = path;
    }
    QSqlQuery drop(db);
    return drop.exec("DROP TABLE store_logo") ? QString() : drop.lastError().text();
}

// Deja los keep más recientes. El nombre lleva fecha y hora: al revés, el más reciente primero. Los .hold ni se borran ni cuentan.
static void prune(const QString &dir, const QString &kind, int keep) {
    int kept = 0;
    for (const QFileInfo &f : QDir(dir).entryInfoList({kind + "*.db"}, QDir::Files, QDir::Name | QDir::Reversed))
        if (!QFile::exists(f.filePath() + ".hold") && ++kept > keep) QFile::remove(f.filePath());
}

QString DatabaseManager::backupTo(const QString &sqlitePath, const QString &dir, int keep, QString *path) {
    if (!QDir().mkpath(dir)) return QObject::tr("backup_folder_missing").arg(QDir::toNativeSeparators(dir));
    const QString kind = central().host.isEmpty() ? "pos-" : "central-";
    const QString dest = dir + "/" + kind + QDateTime::currentDateTime().toString("yyyy-MM-dd-HHmmss") + ".db";
    // Con otro nombre hasta terminar: si se apaga la computadora a la mitad, no queda uno incompleto que parezca bueno.
    const QString partial = dest + ".parcial";
    const QString error = QFile::exists(dest) ? QObject::tr("database_file_exists").arg(dest) : backup(sqlitePath, partial);
    if (!error.isEmpty()) return error;
    if (!QFile::rename(partial, dest)) {
        QFile::remove(partial);
        return QObject::tr("update_could_not_write").arg(QDir::toNativeSeparators(dest), QString());
    }
    for (const QFileInfo &f : QDir(dir).entryInfoList({"*.db.parcial"}, QDir::Files)) // de otra vez que se cortó
        if (f.lastModified().daysTo(QDateTime::currentDateTime()) > 1) QFile::remove(f.filePath());
    if (path) *path = dest;
    if (keep <= 0) return {};
    prune(dir, kind, keep);
    return {};
}

static const QStringList productTables = {"products", "custom_fields", "product_components", "product_models", "suppliers"};

// Las mismas filas en las dos bases. Ante la duda dice que no: solo cuesta un respaldo de más.
static bool sameRows(const QSqlDatabase &a, const QSqlDatabase &b, const QStringList &names) {
    for (const QString &t : names) {
        const QSqlRecord columns = b.record(t);
        if (columns.isEmpty() || columns.count() != a.record(t).count()) return false;
        QStringList cols;
        for (int i = 0; i < columns.count(); ++i) cols << columns.fieldName(i);
        const QString sql = "SELECT " + cols.join(", ") + " FROM " + t;
        QSqlQuery qa(a), qb(b);
        qa.setForwardOnly(true);
        qb.setForwardOnly(true);
        if (!qa.exec(sql) || !qb.exec(sql)) return false;
        while (true) {
            const bool more = qa.next();
            if (more != qb.next()) return false;
            if (!more) break;
            for (int i = 0; i < cols.size(); ++i)
                if (qa.value(i) != qb.value(i)) return false;
        }
    }
    return true;
}

QString DatabaseManager::writePart(QSqlDatabase src, const QString &file, const QString &kind, const QStringList &partTables) {
    const auto write = [&]() -> QString {
        QSqlDatabase out = QSqlDatabase::addDatabase("QSQLITE", "openpos-parte");
        out.setDatabaseName(file);
        if (!out.open()) return out.lastError().text();
        const QString schema = createSchema(out);
        if (!schema.isEmpty()) return schema;
        if (!out.transaction()) return out.lastError().text();
        QSqlQuery q(out);
        // backup_part: que al importarlo se sepa que le faltan las otras partes.
        if (!q.exec("DELETE FROM store_config") || !q.exec("CREATE TABLE backup_part (kind TEXT NOT NULL)")
            || !q.exec("INSERT INTO backup_part (kind) VALUES ('" + kind + "')")) return q.lastError().text();
        int rows = 0;
        for (const QString &t : partTables)
            if (const QString e = copyTable(src, out, t, &rows); !e.isEmpty()) return e;
        return out.commit() ? QString() : out.lastError().text();
    };
    const QString error = write();
    QSqlDatabase::removeDatabase("openpos-parte");
    return error;
}

QString DatabaseManager::backupParts(const QString &sqlitePath, const QString &dir) {
    if (!QDir().mkpath(dir)) return QObject::tr("backup_folder_missing").arg(QDir::toNativeSeparators(dir));
    QLockFile lock(sqlitePath + ".respaldando"); // si al cerrar todavía corre el de backUpIfMissed, se espera: usan la misma foto
    lock.setStaleLockTime(0); // con muchas fotos puede tardar más de los 30 s que Qt da por muerto
    lock.lock();
    const QString stamp = QDateTime::currentDateTime().toString("yyyy-MM-dd-HHmmss");
    // Las tres salen de una sola foto en el disco local: cuadran entre sí, y una USB lenta no detiene las ventas mientras se escribe.
    const QString snapshot = sqlitePath + ".foto";
    QFile::remove(snapshot); // de otra vez que se cortó
    QString error = backup(sqlitePath, snapshot);
    if (!error.isEmpty()) return error;
    const auto newest = [&dir](const QString &kind) { return QDir(dir).entryList({kind + "-*.db"}, QDir::Files, QDir::Name | QDir::Reversed).value(0); };
    const auto save = [&](QSqlDatabase src, const QString &kind, const QStringList &partTables) -> QString {
        const QString dest = dir + "/" + kind + "-" + stamp + ".db", partial = dest + ".parcial";
        QString e = writePart(src, partial, kind, partTables);
        if (e.isEmpty() && kind == "ventas") e = packLogo(partial);
        if (e.isEmpty() && !QFile::rename(partial, dest)) e = QObject::tr("update_could_not_write").arg(QDir::toNativeSeparators(dest), QString());
        if (!e.isEmpty()) QFile::remove(partial);
        return e;
    };
    const auto unchanged = [&](const QSqlDatabase &src, const QString &kind, const QStringList &partTables) {
        const QString last = newest(kind);
        if (last.isEmpty()) return false;
        bool same = false;
        {
            QSqlDatabase old = QSqlDatabase::addDatabase("QSQLITE", "openpos-anterior");
            old.setDatabaseName(dir + "/" + last);
            old.setConnectOptions("QSQLITE_OPEN_READONLY");
            same = old.open() && sameRows(src, old, partTables);
        }
        QSqlDatabase::removeDatabase("openpos-anterior");
        return same;
    };
    {
        QSqlDatabase src = QSqlDatabase::addDatabase("QSQLITE", "openpos-foto");
        src.setDatabaseName(snapshot);
        if (!src.open()) error = src.lastError().text();
        if (error.isEmpty() && !unchanged(src, "productos", productTables)) error = save(src, "productos", productTables);
        if (error.isEmpty() && !unchanged(src, "clientes", {"customers"})) error = save(src, "clientes", {"customers"});
        if (error.isEmpty()) {
            QStringList rest = tables;
            rest.removeIf([](const QString &t) { return t == "customers" || productTables.contains(t); });
            const QString last = newest("ventas");
            error = save(src, "ventas", rest);
            // Lleva todo lo del anterior y más: si es del mismo día, semana o mes, lo reemplaza.
            if (error.isEmpty() && last >= "ventas-" + backupPeriodStart(backupEvery(), QDate::currentDate()).toString("yyyy-MM-dd")
                && !QFile::exists(dir + "/" + last + ".hold")) QFile::remove(dir + "/" + last);
        }
        src.close();
    }
    QSqlDatabase::removeDatabase("openpos-foto");
    QFile::remove(snapshot);
    for (const QFileInfo &f : QDir(dir).entryInfoList({"*.db.parcial"}, QDir::Files)) // de otra vez que se cortó
        if (f.lastModified().daysTo(QDateTime::currentDateTime()) > 1) QFile::remove(f.filePath());
    if (!error.isEmpty()) return error;
    prune(dir, "productos-", 2); // el anterior, por si el último ya llevaba un error
    prune(dir, "clientes-", 30);
    prune(dir, "ventas-", 30);
    return {};
}

QString DatabaseManager::joinParts(QSqlDatabase db, const QString &source) {
    if (!db.tables().contains("backup_part")) return {};
    {
        QSqlQuery q(db);
        if (!q.exec("SELECT kind FROM backup_part") || !q.next() || q.value(0).toString() != "ventas") return QObject::tr("store_choose_sales_file");
    }
    const QFileInfo sales(source);
    const QString stamp = sales.fileName().startsWith("ventas-") ? sales.completeBaseName().mid(7) : QString("9"); // con otro nombre: los más recientes
    const std::pair<QString, QStringList> parts[] = {{"productos", productTables}, {"clientes", {"customers"}}};
    for (const auto &[kind, partTables] : parts) {
        // El que valía al hacer el de ventas; si ya se borró, el más viejo que quede.
        const QStringList files = sales.dir().entryList({kind + "-*.db"}, QDir::Files, QDir::Name);
        if (files.isEmpty()) return QObject::tr("store_parts_missing").arg(kind + "-….db");
        QString chosen = files.first();
        for (const QString &f : files)
            if (f <= kind + "-" + stamp + ".db") chosen = f;
        const QString copy = db.databaseName() + ".parte"; // se pone al día una copia: el respaldo no se toca
        QFile::remove(copy);
        QString error = backup(sales.dir().filePath(chosen), copy);
        if (error.isEmpty()) {
            QSqlDatabase from = QSqlDatabase::addDatabase("QSQLITE", "openpos-parte");
            from.setDatabaseName(copy);
            if (!from.open() || !db.transaction()) error = from.lastError().text() + db.lastError().text();
            if (error.isEmpty()) error = createSchema(from);
            int rows = 0;
            for (const QString &t : partTables) {
                QSqlQuery del(db);
                if (error.isEmpty() && !del.exec("DELETE FROM " + t)) error = del.lastError().text();
                if (error.isEmpty()) error = copyTable(from, db, t, &rows);
            }
            if (error.isEmpty() && !db.commit()) error = db.lastError().text();
            from.close();
        }
        QSqlDatabase::removeDatabase("openpos-parte");
        QFile::remove(copy);
        if (!error.isEmpty()) return error;
    }
    QSqlQuery drop(db);
    return drop.exec("DROP TABLE backup_part") ? QString() : drop.lastError().text();
}

QString DatabaseManager::replaceStore(const QString &source, QString *saved) {
    // La central es de todas las cajas. También si se acaba de configurar y falta reiniciar: backup() respaldaría la otra base.
    if (m_central || !central().host.isEmpty()) return QObject::tr("store_only_local");
    const QString path = m_db.databaseName(), next = path + ".nuevo";
    const QString dir = QFileInfo(path).path();
    QString logo;
    QFile::remove(next); // de un intento que se cortó
    QString error = source.isEmpty() ? QString() : backup(source, next); // se revisa y actualiza una copia: source no se toca
    if (error.isEmpty()) {
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "openpos-tienda");
        db.setDatabaseName(next);
        if (!db.open()) error = db.lastError().text();
        else if (!source.isEmpty()) {
            const QStringList found = db.tables();
            for (const char *t : {"users", "products", "sales", "store_config"})
                if (!found.contains(t)) error = QObject::tr("store_not_a_store");
            QSqlQuery q(db);
            if (q.exec("SELECT version FROM schema_version") && q.next() && q.value(0).toInt() > SchemaVersion)
                error = QObject::tr("store_newer_version");
        }
        if (error.isEmpty()) error = createSchema(db);
        if (error.isEmpty()) error = joinParts(db, source);
        if (error.isEmpty()) error = unpackLogo(db, dir, &logo);
        db.close();
    }
    QSqlDatabase::removeDatabase("openpos-tienda");
    if (error.isEmpty()) error = backupTo(path, dir + "/backups/tiendas", 0, saved);
    if (error.isEmpty()) {
        m_db.close(); // Windows no deja reemplazar un archivo abierto
        std::error_code failed;
        std::filesystem::rename(QFileInfo(next).filesystemFilePath(), QFileInfo(path).filesystemFilePath(), failed); // QFile::rename no reemplaza
        if (failed) {
            error = QObject::tr("update_could_not_write").arg(path, QString::fromStdString(failed.message()));
            if (m_db.open()) QSqlQuery(m_db).exec("PRAGMA foreign_keys = ON;");
        }
    }
    if (!error.isEmpty()) {
        QFile::remove(next);
        return error;
    }
    // Los automáticos se apartan: si no, las ventas de una tienda acabarían junto a los productos de la otra.
    // shortcut: con la USB desconectada no se apartan; avisarlo si alguien cambia de tienda así.
    const QString automatic = QSettings().value("backup/dir").toString().isEmpty() ? dir + "/backups/automaticos" : autoBackupDir();
    QDir().rename(automatic, automatic + "-" + QFileInfo(*saved).completeBaseName().mid(4));
    for (const QFileInfo &f : QDir(dir).entryInfoList({"logo-*.png"}, QDir::Files)) // el de la anterior ya va en su copia
        if (f.filePath() != logo) QFile::remove(f.filePath());
    // Eran de la tienda anterior: la nueva cobraría en su cuenta de Mercado Pago y avisaría por su bot.
    for (const char *key : {"telegram/token", "mercadopago/token"}) setSecret(key, {});
    QSettings().remove("mercadopago/terminal");
    return {};
}

QStringList DatabaseManager::removeBackups(const QString &saved) {
    QStringList left;
    if (!QFile::remove(saved)) left << saved;
    const QString dir = QFileInfo(m_db.databaseName()).path() + "/backups";
    QStringList dirs = {dir, dir + "/cortes", dir + "/automaticos"}; // cortes: también los de antes de elegir otra carpeta
    if (const QString chosen = QSettings().value("backup/dir").toString(); !chosen.isEmpty()) {
        if (QDir(chosen).exists()) dirs << cutBackupDir() << autoBackupDir();
        else left << chosen; // la USB no está: ahí siguen
    }
    const QString stamp = QFileInfo(saved).completeBaseName().mid(4); // los automáticos que apartó replaceStore
    for (const QString &d : QStringList(dirs))
        if (d.endsWith("/automaticos")) dirs << d + "-" + stamp;
    for (const QString &d : std::as_const(dirs))
        for (const QFileInfo &f : QDir(d).entryInfoList({"pos-*.db", "ventas-*.db", "productos-*.db", "clientes-*.db"}, QDir::Files))
            if (QFile::exists(f.filePath() + ".hold") || !QFile::remove(f.filePath())) left << f.filePath();
    return left;
}

QString DatabaseManager::cutBackupDir() {
    const QString chosen = QSettings().value("backup/dir").toString();
    // En la elegida, una carpeta por caja: puede ser de red, y cada una borra solo sus respaldos viejos.
    return chosen.isEmpty() ? QFileInfo(localPath()).path() + "/backups/cortes" : chosen + "/OpenPOS-" + registerName();
}

QString DatabaseManager::autoBackupDir() {
    return QSettings().value("backup/dir").toString().isEmpty() ? QFileInfo(localPath()).path() + "/backups/automaticos" : cutBackupDir() + "/automaticos";
}

QString DatabaseManager::backupEvery() {
    const QString every = QSettings().value("backup/every").toString();
    return every == "week" || every == "month" ? every : "day";
}

QDate DatabaseManager::backupPeriodStart(const QString &every, const QDate &today) {
    return every == "week" ? today.addDays(1 - today.dayOfWeek()) : every == "month" ? QDate(today.year(), today.month(), 1) : today;
}

bool DatabaseManager::autoBackupDue() {
    const QStringList made = QDir(autoBackupDir()).entryList({"ventas-*.db"}, QDir::Files, QDir::Name); // el nombre lleva la fecha: el último es el más reciente
    return made.isEmpty() || made.last() < "ventas-" + QDate::currentDate().addDays(-1).toString("yyyy-MM-dd");
}

QString DatabaseManager::missingBackupDir() {
    // La elegida no se crea: si falta es que la USB no está, y el respaldo acabaría en el disco de esta computadora.
    const QString chosen = QSettings().value("backup/dir").toString();
    return chosen.isEmpty() || QDir(chosen).exists() ? QString() : QObject::tr("backup_folder_missing").arg(QDir::toNativeSeparators(chosen));
}

QString DatabaseManager::backupAfterCut() {
    if (const QString missing = missingBackupDir(); !missing.isEmpty()) return missing;
    return backupTo(localPath(), cutBackupDir(), 5); // completas, con fotos; el historial largo está en las partes
}

QString DatabaseManager::copyTable(QSqlDatabase src, QSqlDatabase dst, const QString &t, int *rows, const QString &where) {
    const QSqlRecord from = src.record(t), to = dst.record(t);
    QStringList cols;
    for (int i = 0; i < from.count(); ++i)
        if (to.contains(from.fieldName(i))) cols << from.fieldName(i);

    QSqlQuery ins(dst);
    if (!ins.prepare(QString("INSERT INTO %1 (%2) VALUES (%3)").arg(t, cols.join(", "), QStringList(cols.size(), "?").join(", "))))
        return ins.lastError().text();
    QSqlQuery sel(src);
    sel.setForwardOnly(true);
    if (!sel.exec(QString("SELECT %1 FROM %2").arg(cols.join(", "), t) + where)) return sel.lastError().text();
    while (sel.next()) {
        for (int i = 0; i < cols.size(); ++i) {
            QVariant v = sel.value(i);
            // SQLite guarda los booleanos como 0/1; PostgreSQL no convierte solo un entero a boolean.
            if (!v.isNull() && to.field(cols[i]).metaType().id() == QMetaType::Bool) v = v.toBool();
            ins.bindValue(i, v);
        }
        if (!ins.exec()) return ins.lastError().text();
        ++*rows;
    }

    // Los id se copiaron tal cual: en PostgreSQL la secuencia debe seguir después del mayor o el próximo INSERT choca.
    // custom_fields y product_models no tienen id.
    if (dst.driverName() != "QPSQL" || t == "store_config" || !to.contains("id")) return {};
    QSqlQuery seq(dst);
    if (!seq.exec(QString("SELECT setval(pg_get_serial_sequence('%1', 'id'), COALESCE(MAX(id), 1), MAX(id) IS NOT NULL) FROM %1").arg(t)))
        return seq.lastError().text();
    return {};
}

bool DatabaseManager::open(const QString &path) {
    if (m_opened) return true;

    const DbConnection c = central();
    m_central = !c.host.isEmpty();
    if (m_central && c.serverCert.isEmpty()) {
        // Configurada antes del cifrado: sin certificado confirmado no hay conexión (ni modo sin conexión que la tape).
        m_error = QObject::tr("database_certificate_not_confirmed_hint");
        return false;
    }
    if (m_central) {
        m_db = connectTo(c, QSqlDatabase::defaultConnection);
        m_cache = QSqlDatabase::addDatabase("QSQLITE", "openpos-cache");
        m_cache.setDatabaseName(QFileInfo(localPath()).dir().filePath("cache-central.db"));
        if (m_cache.open()) createSchema(m_cache); // si falla queda en el registro: la caja trabaja con la central
    } else {
        m_db = QSqlDatabase::addDatabase("QSQLITE");
        m_db.setDatabaseName(path);
    }

    const auto forget = [this] { // para reintentar con otros datos
        m_db = QSqlDatabase();
        m_cache = QSqlDatabase();
        QSqlDatabase::removeDatabase(QSqlDatabase::defaultConnection);
        QSqlDatabase::removeDatabase("openpos-cache");
        return false;
    };
    if (!m_db.open()) {
        m_error = m_db.lastError().text();
        qWarning() << "No se pudo abrir la base de datos:" << m_error;
        const auto hasCopy = [this] {
            QSqlQuery users(m_cache);
            return users.exec("SELECT COUNT(*) FROM users") && users.next() && users.value(0).toInt() > 0;
        };
        if (m_central && hasCopy()) {
            m_opened = true; // la central no responde pero esta caja tiene su copia: arranca vendiendo sin conexión
            goOffline();
            return true;
        }
        return forget();
    }

    if (!m_central) QSqlQuery(m_db).exec("PRAGMA foreign_keys = ON;"); // PostgreSQL siempre las revisa

    m_error = createSchema(m_db);
    if (!m_error.isEmpty()) return forget(); // con el esquema a medias fallaría al vender; así la base queda intacta
    RoleRepository::seedDefaults(m_db);

    m_opened = true;
    if (m_central) {
        sync(); // sube lo vendido sin conexión la vez anterior y trae la copia al día
        auto *refresh = new QTimer();
        QObject::connect(refresh, &QTimer::timeout, [this] { refreshCache(); }); // cambios hechos en otras cajas
        refresh->start(10 * 60 * 1000);
    }
    return true;
}

bool DatabaseManager::removeLogged(const QString &table, const QString &labelSql, int id, const User &by, const QStringList &related) {
    if (!begin()) return false;
    QSqlQuery q(m_db);
    q.prepare(QString("SELECT %1 FROM %2 WHERE id = ?").arg(labelSql, table)); // table y labelSql vienen del código, nunca del usuario
    q.addBindValue(id);
    bool ok = q.exec() && q.next();
    const QVariant label = ok ? q.value(0) : QVariant();
    q.finish();
    if (ok) {
        q.prepare("INSERT INTO deletion_log (table_name, row_id, label, user_id, user_name, timestamp) VALUES (?, ?, ?, ?, ?, ?)");
        for (const QVariant &v : {QVariant(table), QVariant(id), label, QVariant(by.id), QVariant(by.username),
                                  QVariant(QDateTime::currentDateTime().toString(Qt::ISODate))})
            q.addBindValue(v);
        ok = q.exec();
    }
    for (const QString &sql : related) {
        if (!ok) break;
        q.prepare(sql);
        q.addBindValue(id);
        ok = q.exec();
    }
    if (ok) {
        q.prepare(QString("DELETE FROM %1 WHERE id = ?").arg(table));
        q.addBindValue(id);
        ok = q.exec() && q.numRowsAffected() == 1;
    }
    if (ok) return commit();
    rollback();
    return false;
}

QVector<Deletion> DatabaseManager::deletions() {
    QVector<Deletion> result;
    QSqlQuery q("SELECT timestamp, table_name, row_id, label, user_name FROM deletion_log ORDER BY id DESC", instance().db());
    while (q.next())
        result.append({QDateTime::fromString(q.value(0).toString(), Qt::ISODate), q.value(1).toString(), q.value(2).toInt(),
                       q.value(3).toString(), q.value(4).toString()});
    return result;
}

bool DatabaseManager::logAuthorization(const QString &action, const User &by, const User &authorizer) {
    QSqlQuery q(instance().db());
    q.prepare("INSERT INTO authorization_log (action, user_id, user_name, authorizer_id, authorizer_name, timestamp) VALUES (?, ?, ?, ?, ?, ?)");
    for (const QVariant &v : {QVariant(action), QVariant(by.id), QVariant(by.fullName), QVariant(authorizer.id), QVariant(authorizer.fullName),
                              QVariant(QDateTime::currentDateTime().toString(Qt::ISODate))})
        q.addBindValue(v);
    if (q.exec()) return true;
    qWarning() << "No se pudo anotar la autorización:" << q.lastError().text();
    return false;
}

QVector<AuthorizationEntry> DatabaseManager::authorizations() {
    QVector<AuthorizationEntry> result;
    QSqlQuery q("SELECT timestamp, action, user_name, authorizer_name FROM authorization_log ORDER BY id DESC", instance().db());
    while (q.next())
        result.append({QDateTime::fromString(q.value(0).toString(), Qt::ISODate), q.value(1).toString(), q.value(2).toString(), q.value(3).toString()});
    return result;
}

int DatabaseManager::insertReturningId(QSqlQuery &q) {
    if (!q.exec() || !q.next()) return -1;
    const int id = q.value(0).toInt();
    q.finish(); // SQLite no deja cerrar la transacción con la sentencia abierta
    return id;
}

QString DatabaseManager::ddl(const QSqlDatabase &db, QString sql) {
    if (db.driverName() != "QPSQL") return sql;
    return sql.replace("INTEGER PRIMARY KEY AUTOINCREMENT", "SERIAL PRIMARY KEY")
        .replace("BLOB", "BYTEA")
        .replace("REAL", "DOUBLE PRECISION"); // REAL en PostgreSQL es de 4 bytes: pierde centavos
}

QSqlDatabase &DatabaseManager::db() {
    if (m_opened && m_central && !m_inTransaction && (!m_lastCheck.isValid() || m_lastCheck.hasExpired(2000))) {
        if (!QSqlQuery(m_db).exec("SELECT 1")) {
            m_db.close();
            if (m_db.open()) qInfo() << "Reconectado a la base central";
            else goOffline();
        }
        m_lastCheck.start();
    }
    return m_db;
}

QSqlDatabase &DatabaseManager::readDb() {
    QSqlDatabase &central = db();
    return m_offline ? m_cache : central;
}

int DatabaseManager::pendingSales() {
    if (!m_central || !m_cache.isOpen()) return 0;
    QSqlQuery q(m_cache);
    return q.exec("SELECT COUNT(*) FROM sales") && q.next() ? q.value(0).toInt() : 0;
}

void DatabaseManager::goOffline() {
    qWarning() << "Sin conexión con la base central:" << m_db.lastError().text();
    m_db.close(); // las escrituras fallan al instante en vez de esperar al servidor
    if (!m_cache.isOpen()) return;
    m_offline = true;
    m_copied.clear(); // lo que se venda sin conexión cambia la copia: al volver se trae completa
    if (!m_probe) {
        m_probe = new QTimer();
        QObject::connect(m_probe, &QTimer::timeout, [this] { probe(); });
    }
    m_probe->start(5000);
}

void DatabaseManager::probe() {
    if (m_probing) return;
    m_probing = true;
    auto error = std::make_shared<QString>();
    const DbConnection c = central();
    QThread *t = QThread::create([c, error] { *error = testConnection(c, "openpos-sonda"); });
    QObject::connect(t, &QThread::finished, m_probe, [this, t, error] { // de vuelta en el hilo de la caja
        t->deleteLater();
        m_probing = false;
        if (error->isEmpty()) reconnect();
    });
    t->start();
}

void DatabaseManager::reconnect() {
    if (!m_db.open()) return; // se volvió a caer: la sonda sigue
    qInfo() << "Reconectado a la base central";
    m_offline = false;
    m_probe->stop();
    m_lastCheck.start();
    sync();
}

void DatabaseManager::sync() {
    if (!m_central || m_offline) return;
    m_syncError.clear();
    SaleRepository::uploadPending(&m_syncError);
    if (!m_syncError.isEmpty()) qWarning() << "No se pudieron subir las ventas pendientes:" << m_syncError;
    refreshCache();
}

void DatabaseManager::refreshCache() {
    if (!m_central || m_offline || !m_cache.isOpen() || pendingSales() > 0) return; // no pisar ventas sin subir
    // De los productos, solo los que cambiaron: traer todas las fotos congelaría la caja. xmin (PostgreSQL) es la transacción
    // que escribió cada renglón: cambia con cualquier cambio. Se lee antes de copiar: lo que cambie en medio se copia la próxima vez.
    QHash<int, QString> now;
    QStringList same{"0"};
    QSqlQuery versions(m_db);
    if (!versions.exec("SELECT id, xmin::text FROM products")) return;
    while (versions.next()) {
        const int id = versions.value(0).toInt();
        now.insert(id, versions.value(1).toString());
        if (m_copied.value(id) == now[id]) same << QString::number(id);
    }
    if (!m_cache.transaction()) return;
    int rows = 0;
    for (const QString &t : {QString("roles"), QString("users"), QString("products"), QString("custom_fields"), QString("product_components"), QString("store_config"), QString("customers"), QString("promotions"), QString("product_lots")}) {
        QSqlQuery del(m_cache);
        const QString where = t == "products" ? " WHERE id NOT IN (" + same.join(',') + ")" : QString();
        const QString error = del.exec("DELETE FROM " + t + where) ? copyTable(m_db, m_cache, t, &rows, where) : del.lastError().text();
        if (!error.isEmpty()) {
            qWarning() << "No se pudo actualizar la copia local:" << error;
            m_cache.rollback();
            return;
        }
    }
    if (m_cache.commit()) m_copied = now;
    else m_cache.rollback();
}

bool DatabaseManager::begin() {
    db(); // reconecta antes de empezar, si hace falta
    m_inTransaction = m_db.transaction();
    return m_inTransaction;
}

bool DatabaseManager::commit() {
    m_inTransaction = false;
    if (m_db.commit()) return true;
    m_db.rollback(); // SQLite ocupado (un respaldo leyendo) la deja abierta: ya no se podría vender hasta reiniciar
    m_lastCheck.invalidate(); // si fue la red, que el siguiente db() lo note
    return false;
}

void DatabaseManager::rollback() {
    m_inTransaction = false;
    m_db.rollback();
}

// Pone db al día. Todo o nada: si un paso falla, la base queda como estaba y se devuelve el error.
QString DatabaseManager::createSchema(QSqlDatabase db) {
    QSqlQuery q(db);
    int version = 0; // sin la tabla: base nueva, o de antes de que se llevara la versión
    if (q.exec("SELECT version FROM schema_version") && q.next()) version = q.value(0).toInt();
    q.finish();
    if (version < SchemaVersion) {
        const QString error = migrate(db);
        if (!error.isEmpty()) {
            qWarning() << "No se pudo actualizar el esquema:" << error;
            return QObject::tr("database_could_not_update_schema").arg(error);
        }
    }

    // En cada arranque: también llegan filas de cajas con una versión anterior y de bases migradas.
    q.exec("INSERT INTO store_config (id, store_name) VALUES (1, 'Mi Tienda') ON CONFLICT DO NOTHING;"); // fila única
    QSqlQuery pending(db); // clientes de antes del número: uno por segundos UNIX (no se sabe su fecha de alta, se usa la de hoy)
    pending.exec("SELECT id FROM customers WHERE number IS NULL ORDER BY id");
    for (qint64 n = QDateTime::currentSecsSinceEpoch(); pending.next(); ++n) {
        QSqlQuery set(db);
        set.prepare("UPDATE customers SET number = ? WHERE id = ?");
        set.addBindValue(QString::number(n));
        set.addBindValue(pending.value(0));
        set.exec();
    }
    return {};
}

QString DatabaseManager::migrate(QSqlDatabase db) {
    QString error = migrateUserRoles(db); // antes: en SQLite usa su propia transacción
    if (!error.isEmpty()) return error;
    if (!db.transaction()) return db.lastError().text();
    // Después del primer error ya no se ejecuta nada: PostgreSQL rechaza el resto de la transacción.
    const auto run = [&](const QString &sql) {
        QSqlQuery q(db);
        if (error.isEmpty() && !q.exec(ddl(db, sql))) error = q.lastError().text() + "\n" + sql.simplified().left(80);
    };
    // Agrega la columna si falta; true si la agregó. definition empieza con el nombre.
    const auto column = [&](const QString &table, const QString &definition) {
        if (!error.isEmpty() || db.record(table).contains(definition.section(' ', 0, 0))) return false;
        run("ALTER TABLE " + table + " ADD COLUMN " + definition);
        return error.isEmpty();
    };

    // Dos cajas que abren a la vez con una versión nueva: la segunda espera, y encuentra el trabajo hecho.
    if (db.driverName() == "QPSQL") run("SELECT pg_advisory_xact_lock(76736779)");
    run("CREATE TABLE IF NOT EXISTS schema_version (version INTEGER NOT NULL)");
    int version = 0;
    {
        QSqlQuery q(db);
        if (error.isEmpty() && q.exec("SELECT version FROM schema_version") && q.next()) version = q.value(0).toInt();
    }
    if (version < 1) { // todo lo de antes de llevar la versión: sirve igual para una base nueva y para una vieja a medias
        run(R"(
            CREATE TABLE IF NOT EXISTS users (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                username TEXT UNIQUE NOT NULL,
                password_hash TEXT NOT NULL,
                salt TEXT NOT NULL,
                full_name TEXT NOT NULL,
                role TEXT NOT NULL CHECK(role IN ('admin','gerente','vendedor','mesero','recepcionista','cocinero')),
                active BOOLEAN NOT NULL DEFAULT TRUE,
                created_at TEXT NOT NULL
            );
        )");

        run(R"(
            CREATE TABLE IF NOT EXISTS products (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                barcode TEXT UNIQUE NOT NULL,
                title TEXT NOT NULL,
                description TEXT,
                image_path TEXT, -- obsoleto: solo para migrar bases viejas a "image"
                image BLOB,
                price REAL NOT NULL,
                sold_by_weight BOOLEAN NOT NULL DEFAULT FALSE,
                stock REAL NOT NULL DEFAULT 0,
                track_stock BOOLEAN NOT NULL DEFAULT FALSE,
                active BOOLEAN NOT NULL DEFAULT TRUE
            );
        )");

        run(R"(
            CREATE TABLE IF NOT EXISTS sales (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                timestamp TEXT NOT NULL,
                user_id INTEGER NOT NULL,
                seller_name TEXT NOT NULL,
                store_description TEXT,
                total_discount REAL NOT NULL DEFAULT 0,
                total REAL NOT NULL,
                FOREIGN KEY(user_id) REFERENCES users(id)
            );
        )");

        run(R"(
            CREATE TABLE IF NOT EXISTS sale_items (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                sale_id INTEGER NOT NULL,
                product_id INTEGER,
                title TEXT NOT NULL,
                quantity REAL NOT NULL,
                unit_price REAL NOT NULL,
                discount REAL NOT NULL DEFAULT 0,
                FOREIGN KEY(sale_id) REFERENCES sales(id) ON DELETE CASCADE,
                FOREIGN KEY(product_id) REFERENCES products(id)
            );
        )");

        run(R"(
            CREATE TABLE IF NOT EXISTS returns (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                sale_id INTEGER,
                product_id INTEGER,
                product_title TEXT NOT NULL,
                quantity REAL NOT NULL,
                reason TEXT,
                user_id INTEGER NOT NULL,
                seller_name TEXT NOT NULL,
                timestamp TEXT NOT NULL,
                admin_notified BOOLEAN NOT NULL DEFAULT FALSE,
                FOREIGN KEY(sale_id) REFERENCES sales(id),
                FOREIGN KEY(product_id) REFERENCES products(id),
                FOREIGN KEY(user_id) REFERENCES users(id)
            );
        )");

        run(R"(
            CREATE TABLE IF NOT EXISTS stock_entries (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                product_id INTEGER,
                product_title TEXT NOT NULL,
                quantity REAL NOT NULL,
                user_id INTEGER NOT NULL,
                user_name TEXT NOT NULL,
                timestamp TEXT NOT NULL,
                FOREIGN KEY(product_id) REFERENCES products(id),
                FOREIGN KEY(user_id) REFERENCES users(id)
            );
        )");

        run(R"(
            CREATE TABLE IF NOT EXISTS cash_cuts (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                user_id INTEGER NOT NULL,
                seller_name TEXT NOT NULL,
                timestamp TEXT NOT NULL,
                system_total REAL NOT NULL,
                counted_total REAL NOT NULL,
                difference REAL NOT NULL,
                notes TEXT,
                FOREIGN KEY(user_id) REFERENCES users(id)
            );
        )");

        run(R"(
            CREATE TABLE IF NOT EXISTS store_config (
                id INTEGER PRIMARY KEY CHECK (id = 1),
                store_name TEXT NOT NULL DEFAULT 'Mi Tienda',
                contact_info TEXT,
                ticket_description TEXT,
                logo_path TEXT,
                telegram_enabled BOOLEAN NOT NULL DEFAULT FALSE,
                telegram_bot_token TEXT,
                telegram_chat_id TEXT
            );
        )");

        run(R"(
            CREATE TABLE IF NOT EXISTS customers (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                name TEXT NOT NULL,
                phone TEXT NOT NULL,
                email TEXT,
                rfc TEXT,
                discount REAL NOT NULL DEFAULT 0
            );
        )");

        if (column("products", "image BLOB") && error.isEmpty()) migrateProductImages(db);
        column("products", "custom_fields TEXT"); // JSON {nombre: texto}
        column("products", "category TEXT NOT NULL DEFAULT ''");
        column("products", "warranty_days INTEGER NOT NULL DEFAULT 0"); // garantía; 0 = sin garantía
        column("sales", "uuid TEXT"); // identifica la venta: subirla dos veces no la duplica
        run("CREATE UNIQUE INDEX IF NOT EXISTS sales_uuid ON sales (uuid);");
        column("sales", "customer_name TEXT");
        column("customers", "number TEXT"); // número de cliente (no el id): se identifica con él en el menú web
        run("CREATE UNIQUE INDEX IF NOT EXISTS customers_number ON customers (number);"); // NULL (sin número) se repite sin problema
        column("sales", "payment_method TEXT NOT NULL DEFAULT 'efectivo'");
        if (column("sales", "card_amount REAL NOT NULL DEFAULT 0")) // solo al crearla
            run("UPDATE sales SET card_amount = total WHERE payment_method = 'tarjeta';");
        column("cash_cuts", "card_total REAL NOT NULL DEFAULT 0");
        column("cash_cuts", "transfer_total REAL NOT NULL DEFAULT 0");
        column("store_config", "transfer_qr TEXT"); // datos de transferencia (CLABE...), como texto
        column("store_config", "codi_payload TEXT"); // en la base: todas las cajas lo ven
        column("sales", "voucher_code TEXT");
        column("sales", "vale_amount REAL NOT NULL DEFAULT 0"); // vales externos
        column("sales", "transfer_amount REAL NOT NULL DEFAULT 0"); // parte por transferencia
        column("cash_cuts", "vale_total REAL NOT NULL DEFAULT 0");
        // Fondo, entradas y salidas: lo esperado en la caja es fondo + ventas en efectivo + entradas - salidas.
        column("cash_cuts", "opening_total REAL NOT NULL DEFAULT 0");
        column("cash_cuts", "cash_in REAL NOT NULL DEFAULT 0");
        column("cash_cuts", "cash_out REAL NOT NULL DEFAULT 0");
        run(R"(
            CREATE TABLE IF NOT EXISTS cash_movements (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                user_id INTEGER NOT NULL,
                seller_name TEXT NOT NULL,
                timestamp TEXT NOT NULL,
                kind TEXT NOT NULL,
                amount REAL NOT NULL,
                reason TEXT,
                FOREIGN KEY(user_id) REFERENCES users(id)
            );
        )");
        // El corte es por caja (computadora). NULL: de cuando era por usuario; se conservan, pero no entran en cortes nuevos.
        for (const QString &t : {QString("sales"), QString("cash_cuts"), QString("cash_movements")})
            column(t, "register_id TEXT");
        column("cash_cuts", "register_name TEXT");
        column("cash_cuts", "sellers TEXT"); // lo vendido por cada usuario, como texto
        column("sale_items", "promotion_id INTEGER"); // NxM en que entró: se devuelve completa
        // Productos compuestos: se venden como uno, descuentan sus componentes del inventario y su precio es la suma de
        // ellos más composite_extra. Un componente no puede ser a su vez compuesto (ver ProductRepository::setComposite).
        column("products", "composite_extra REAL NOT NULL DEFAULT 0");
        // Mínimo crítico de existencias: con track_stock, la venta que lo alcanza avisa al cajero y por Telegram al admin.
        column("products", "min_stock REAL NOT NULL DEFAULT 0");
        // Tipo de cada campo personalizado (ProductCsv::CustomTypes); el valor sigue en products.custom_fields, como texto.
        run("CREATE TABLE IF NOT EXISTS custom_fields (name TEXT PRIMARY KEY, type TEXT NOT NULL DEFAULT 'texto');");
        run(R"(
            CREATE TABLE IF NOT EXISTS product_components (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                product_id INTEGER NOT NULL REFERENCES products(id),
                component_id INTEGER NOT NULL REFERENCES products(id),
                quantity REAL NOT NULL CHECK(quantity > 0)
            );
        )");
        // Promociones automáticas: a un producto (product_id) o a una categoría; vigentes entre las dos fechas (AAAA-MM-DD).
        run(R"(
            CREATE TABLE IF NOT EXISTS promotions (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                name TEXT NOT NULL,
                product_id INTEGER,
                category TEXT NOT NULL DEFAULT '',
                kind TEXT NOT NULL CHECK(kind IN ('porcentaje','nxm')),
                percent REAL NOT NULL DEFAULT 0,
                buy INTEGER NOT NULL DEFAULT 0,
                pay INTEGER NOT NULL DEFAULT 0,
                start_date TEXT NOT NULL,
                end_date TEXT NOT NULL
            );
        )");
        // Vales de un solo uso: used_sale es el uuid de la venta que lo usó.
        run(R"(
            CREATE TABLE IF NOT EXISTS vouchers (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                code TEXT NOT NULL UNIQUE,
                percent BOOLEAN NOT NULL,
                value REAL NOT NULL,
                stackable BOOLEAN NOT NULL,
                created_at TEXT NOT NULL,
                used_at TEXT,
                used_sale TEXT
            );
        )");
        column("store_config", "business_type TEXT NOT NULL DEFAULT 'comercio'"); // o 'restaurante'

        // Restaurante: una sesión es una visita a la mesa, de que se ocupa hasta que se cobra (sale_id).
        run(R"(
            CREATE TABLE IF NOT EXISTS dining_tables (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                name TEXT NOT NULL,
                seats INTEGER NOT NULL,
                active BOOLEAN NOT NULL DEFAULT TRUE
            );
        )");
        run(R"(
            CREATE TABLE IF NOT EXISTS table_sessions (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                table_id INTEGER NOT NULL,
                waiter_id INTEGER NOT NULL,
                waiter_name TEXT NOT NULL,
                guests INTEGER NOT NULL,
                status TEXT NOT NULL CHECK(status IN ('ocupada','cuenta','cerrada')),
                opened_at TEXT NOT NULL,
                closed_at TEXT,
                sale_id INTEGER,
                FOREIGN KEY(table_id) REFERENCES dining_tables(id),
                FOREIGN KEY(waiter_id) REFERENCES users(id),
                FOREIGN KEY(sale_id) REFERENCES sales(id)
            );
        )");
        run(R"(
            CREATE TABLE IF NOT EXISTS table_items (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                session_id INTEGER NOT NULL,
                product_id INTEGER,
                title TEXT NOT NULL,
                quantity REAL NOT NULL,
                unit_price REAL NOT NULL,
                note TEXT,
                created_at TEXT NOT NULL,
                FOREIGN KEY(session_id) REFERENCES table_sessions(id) ON DELETE CASCADE,
                FOREIGN KEY(product_id) REFERENCES products(id)
            );
        )");
        column("table_sessions", "merged_into INTEGER"); // mesa juntada a la visita de otra
        column("table_items", "paid_sale_id INTEGER");   // cuentas separadas: ya cobrado en esa venta
        column("table_items", "diner TEXT");            // quién lo pidió desde su teléfono: separa la cuenta
        column("table_items", "done_at TEXT");          // cocina lo terminó (pantalla del cocinero)
        column("table_sessions", "customer_id INTEGER"); // cliente que se identificó desde el menú web
        column("table_sessions", "customer_diner TEXT"); // desde qué teléfono: cobrando aparte, su descuento es solo para lo suyo
        column("table_sessions", "bill_at TEXT");       // cuándo pidieron la cuenta: desde ahí corren los 15 min para calificar
        column("table_sessions", "rate_key TEXT");      // código que guarda el navegador de quien estuvo en la visita
        // Menú web de clientes (fase 2).
        column("dining_tables", "qr_key TEXT");   // va en el QR de la mesa
        column("dining_tables", "waiting_since TEXT"); // cliente con pedido listo, sin mesero (azul)
        column("dining_tables", "waiting_order TEXT"); // ese pedido (JSON); al abrir la mesa pasa a preorden
        column("table_sessions", "pending_customer TEXT"); // ese cliente al abrir la mesa (JSON id, diner): lo confirma el mesero
        column("dining_tables", "waiting_customer TEXT"); // cliente que se identificó sin mesero (JSON id, diner, at); al abrir pasa a la visita
        column("users", "photo BLOB");  // la ve el cliente de la mesa que atiende
        // Roles personalizados: los crea el administrador y elige sus permisos (ver Perm en User.h).
        run(R"(
            CREATE TABLE IF NOT EXISTS roles (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                name TEXT UNIQUE NOT NULL,
                permissions TEXT NOT NULL DEFAULT ''
            );
        )");
        column("users", "role_id INTEGER"); // NULL: administrador, o usuario de antes (RoleRepository::seedDefaults)
        column("store_config", "wifi_ssid TEXT");
        column("store_config", "wifi_password TEXT"); // se imprime en la mesa: no es secreto
        // Lo que pide el cliente desde su teléfono; el mesero lo atiende (resolved_at). payload: preorden en JSON, o nota.
        run(R"(
            CREATE TABLE IF NOT EXISTS table_requests (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                session_id INTEGER NOT NULL,
                kind TEXT NOT NULL CHECK(kind IN ('preorden','complementos','platos')),
                payload TEXT,
                created_at TEXT NOT NULL,
                resolved_at TEXT,
                resolved_by INTEGER,
                FOREIGN KEY(session_id) REFERENCES table_sessions(id) ON DELETE CASCADE
            );
        )");
        run(R"(
            CREATE TABLE IF NOT EXISTS waiter_ratings (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                session_id INTEGER NOT NULL UNIQUE,
                waiter_id INTEGER NOT NULL,
                stars INTEGER NOT NULL CHECK(stars BETWEEN 1 AND 5),
                comment TEXT,
                created_at TEXT NOT NULL,
                FOREIGN KEY(session_id) REFERENCES table_sessions(id),
                FOREIGN KEY(waiter_id) REFERENCES users(id)
            );
        )");

        // Fase 4: platillos en 3D y juegos del menú web. El modelo va aparte: products se lee entero muy seguido.
        run(R"(
            CREATE TABLE IF NOT EXISTS product_models (
                product_id INTEGER PRIMARY KEY,
                glb BLOB NOT NULL,
                FOREIGN KEY(product_id) REFERENCES products(id) ON DELETE CASCADE
            );
        )");
        // Frases de "Verdad o reto"; sin ninguna de un tipo, el juego usa las que trae de fábrica.
        run(R"(
            CREATE TABLE IF NOT EXISTS game_prompts (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                kind TEXT NOT NULL CHECK(kind IN ('verdad', 'reto')),
                text TEXT NOT NULL
            );
        )");
        // Personajes con foto de "Adivina el personaje"; sin ninguno, el juego usa los dibujados.
        run(R"(
            CREATE TABLE IF NOT EXISTS game_characters (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                name TEXT NOT NULL,
                photo BLOB NOT NULL
            );
        )");
        column("store_config", "menu_3d BOOLEAN NOT NULL DEFAULT FALSE");
        column("store_config", "logo_corner BOOLEAN NOT NULL DEFAULT FALSE");
        column("store_config", "menu_design TEXT NOT NULL DEFAULT 'clasico'");
        column("store_config", "game_truth BOOLEAN NOT NULL DEFAULT FALSE"); // verdad o reto
        column("store_config", "game_guess BOOLEAN NOT NULL DEFAULT FALSE"); // adivina el personaje
        column("store_config", "payment_copy BOOLEAN NOT NULL DEFAULT TRUE"); // comprobante para el negocio
        column("store_config", "blind_cut BOOLEAN NOT NULL DEFAULT FALSE"); // corte a ciegas
        column("store_config", "hidden_sections TEXT NOT NULL DEFAULT ''"); // "clientes,registros"
        column("store_config", "return_days INTEGER NOT NULL DEFAULT 0"); // política de devoluciones sin falla
        column("returns", "refund REAL NOT NULL DEFAULT 0"); // las de antes: 0, no se guardaba
        column("returns", "restock BOOLEAN NOT NULL DEFAULT TRUE"); // false = merma
        column("stock_entries", "folio INTEGER NOT NULL DEFAULT 0"); // 0 = su propio id
        column("stock_entries", "reason TEXT NOT NULL DEFAULT ''");
        column("store_config", "notify_returns BOOLEAN NOT NULL DEFAULT TRUE");
        column("store_config", "telegram_events TEXT NOT NULL DEFAULT 'corte,apertura,movimientos,autorizaciones,inventario'"); // StoreConfig::TelegramEvents
        column("store_config", "transfer_holder TEXT"); // antes iban junto a la CLABE, en transfer_qr
        column("store_config", "transfer_bank TEXT");

        // Bitácora de borrados: qué se borró, quién y cuándo. Sin llave foránea a users: debe sobrevivir a lo que anota.
        run(R"(
            CREATE TABLE IF NOT EXISTS deletion_log (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                table_name TEXT NOT NULL,
                row_id INTEGER NOT NULL,
                label TEXT,
                user_id INTEGER NOT NULL,
                user_name TEXT NOT NULL,
                timestamp TEXT NOT NULL
            );
        )");

        // Bitácora de autorizaciones: qué aprobó un supervisor, a quién y cuándo. Sin llaves foráneas, como la de borrados.
        run(R"(
            CREATE TABLE IF NOT EXISTS authorization_log (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                action TEXT NOT NULL,
                user_id INTEGER NOT NULL,
                user_name TEXT NOT NULL,
                authorizer_id INTEGER NOT NULL,
                authorizer_name TEXT NOT NULL,
                timestamp TEXT NOT NULL
            );
        )");

        // Pedidos y cotizaciones de clientes (OrderRepository). Sin llave foránea a clientes ni productos: borrarlos no
        // debe borrar ni impedir lo que se pidió; nombre y teléfono quedan copiados. product_id NULL = producto personalizado.
        run(R"(
            CREATE TABLE IF NOT EXISTS orders (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                created_at TEXT NOT NULL,
                user_id INTEGER NOT NULL,
                seller_name TEXT NOT NULL,
                customer_id INTEGER,
                customer_name TEXT NOT NULL,
                customer_phone TEXT NOT NULL DEFAULT '',
                status TEXT NOT NULL DEFAULT 'pendiente' CHECK(status IN ('pendiente','completado','cancelado')),
                sale_id INTEGER,
                FOREIGN KEY(user_id) REFERENCES users(id)
            );
        )");
        run(R"(
            CREATE TABLE IF NOT EXISTS order_items (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                order_id INTEGER NOT NULL,
                product_id INTEGER,
                title TEXT NOT NULL,
                details TEXT NOT NULL DEFAULT '',
                quantity REAL NOT NULL,
                unit_price REAL NOT NULL DEFAULT 0,
                discount REAL NOT NULL DEFAULT 0,
                by_weight BOOLEAN NOT NULL DEFAULT FALSE,
                FOREIGN KEY(order_id) REFERENCES orders(id) ON DELETE CASCADE
            );
        )");

        // Una sola visita abierta por mesa (SQLite y PostgreSQL aceptan índices parciales).
        run("CREATE UNIQUE INDEX IF NOT EXISTS table_open ON table_sessions (table_id) WHERE status <> 'cerrada';");
    }

    if (version < 2) column("store_config", "menu_categories TEXT NOT NULL DEFAULT ''"); // StoreConfig::menuCategories, lista JSON
    if (version < 3) column("store_config", "prep_categories TEXT NOT NULL DEFAULT ''"); // StoreConfig::prepCategories, igual
    if (version < 4) { // para reimprimir la comanda de barra
        column("sales", "order_name TEXT");
        column("sale_items", "note TEXT");
    }
    if (version < 5) column("store_config", "table_menu BOOLEAN NOT NULL DEFAULT TRUE"); // StoreConfig::tableMenu
    if (version < 6) column("products", "wholesale_prices TEXT NOT NULL DEFAULT ''"); // Product::wholesale, JSON [[desde, precio], ...]
    if (version < 7) column("sales", "card_reference TEXT"); // Sale::cardReference
    if (version < 8) {
        column("products", "cost REAL NOT NULL DEFAULT 0"); // Product::cost
        column("sale_items", "unit_cost REAL"); // costo al venderse; NULL = no se sabía
    }
    if (version < 9) column("sales", "takeaway BOOLEAN NOT NULL DEFAULT FALSE"); // Sale::takeaway
    if (version < 10) { // antes iban en contact_info, como texto libre: ahí se quedan hasta que el dueño los pase
        column("store_config", "tax_id TEXT"); // StoreConfig::taxId
        column("store_config", "address TEXT");
    }
    if (version < 11) { // SaleUnit: con sold_by_weight, es por litro y no por kg
        column("products", "sold_by_volume BOOLEAN NOT NULL DEFAULT FALSE");
        column("order_items", "by_volume BOOLEAN NOT NULL DEFAULT FALSE");
    }
    // Antes track_stock solo encendía los avisos; ahora sin él no se cuentan existencias. A los que ya las llevaban se les enciende
    // para que no dejen de contarse. De un compuesto cuentan las de sus componentes.
    if (version < 12)
        run("UPDATE products SET track_stock = TRUE WHERE stock > 0 AND track_stock = FALSE AND id NOT IN (SELECT product_id FROM product_components)");

    if (version < 13) { // fiado
        column("customers", "balance REAL NOT NULL DEFAULT 0"); // Customer::balance
        column("sales", "customer_id INTEGER"); // sin llave foránea: borrar al cliente no toca sus ventas
        column("sales", "credit_amount REAL NOT NULL DEFAULT 0"); // Sale::creditAmount
        column("cash_cuts", "credit_total REAL NOT NULL DEFAULT 0");
        // Lo que baja el saldo de un cliente (los cargos son las ventas con credit_amount). Un ajuste puede ser negativo: lo sube.
        run(R"(
            CREATE TABLE IF NOT EXISTS customer_payments (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                customer_id INTEGER NOT NULL,
                timestamp TEXT NOT NULL,
                method TEXT NOT NULL,
                amount REAL NOT NULL,
                sale_id INTEGER,
                note TEXT NOT NULL DEFAULT '',
                user_id INTEGER NOT NULL,
                user_name TEXT NOT NULL,
                register_id TEXT
            );
        )");
        run("CREATE INDEX IF NOT EXISTS customer_payments_customer ON customer_payments (customer_id);");
        run("CREATE INDEX IF NOT EXISTS sales_customer ON sales (customer_id);");
    }

    if (version < 14) { // caducidades
        column("products", "expiry_days INTEGER NOT NULL DEFAULT 0"); // Product::expiryDays
        column("store_config", "expiry_notified TEXT NOT NULL DEFAULT ''"); // último día en que se avisó por Telegram
        // quantity: lo que llegó, o lo que quedaba la última vez que subieron las existencias (LotRepository::settle).
        run(R"(
            CREATE TABLE IF NOT EXISTS product_lots (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                product_id INTEGER NOT NULL,
                code TEXT NOT NULL DEFAULT '',
                expires TEXT NOT NULL,
                quantity REAL NOT NULL
            );
        )");
        run("CREATE INDEX IF NOT EXISTS product_lots_product ON product_lots (product_id);");
    }

    if (version < 15) { // etiquetas de lote
        column("sale_items", "lot_id INTEGER"); // SaleItem::lotId; NULL = no se sabe
        column("sale_items", "lot_returned REAL NOT NULL DEFAULT 0"); // de esta línea, lo que ya se devolvió
        column("order_items", "lot_id INTEGER");
    }

    if (version < 16) { // proveedores
        run(R"(
            CREATE TABLE IF NOT EXISTS suppliers (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                name TEXT NOT NULL,
                phone TEXT NOT NULL DEFAULT '',
                notes TEXT NOT NULL DEFAULT ''
            );
        )");
        column("products", "supplier_id INTEGER"); // Product::supplierId; NULL = sin proveedor
    }

    if (version < 17) { // sin ellos se leía el historial completo; Mesas, cada 2 segundos
        run("CREATE INDEX IF NOT EXISTS table_items_session ON table_items (session_id);");
        run("CREATE INDEX IF NOT EXISTS table_requests_session ON table_requests (session_id);");
        run("CREATE INDEX IF NOT EXISTS sale_items_sale ON sale_items (sale_id);");
        run("CREATE INDEX IF NOT EXISTS returns_sale ON returns (sale_id);");
        run("CREATE INDEX IF NOT EXISTS sales_timestamp ON sales (timestamp);");
    }

    if (version < 18) { // Sale::delivery
        column("sales", "delivery_address TEXT");
        column("sales", "delivery_phone TEXT");
        column("sales", "delivery_coords TEXT");
    }

    if (version < SchemaVersion) {
        run("DELETE FROM schema_version");
        run(QString("INSERT INTO schema_version (version) VALUES (%1)").arg(SchemaVersion));
    }
    if (error.isEmpty() && db.commit()) return {};
    if (error.isEmpty()) error = db.lastError().text();
    db.rollback();
    return error;
}

// Bases viejas solo aceptaban admin, gerente y vendedor en users.role: se amplía la lista de roles.
QString DatabaseManager::migrateUserRoles(QSqlDatabase db) {
    static const char *Roles = "('admin','gerente','vendedor','mesero','recepcionista','cocinero')";
    if (db.driverName() == "QPSQL") { // el CHECK de una columna se llama tabla_columna_check
        QSqlQuery check(db);
        if (!check.exec("SELECT pg_get_constraintdef(oid) FROM pg_constraint WHERE conname = 'users_role_check' "
                        "AND conrelid = to_regclass('users')"))
            return check.lastError().text();
        if (!check.next() || check.value(0).toString().contains("'cocinero'")) return {}; // base nueva, o ya ampliada
        QSqlQuery widen(db);
        return widen.exec(QString("ALTER TABLE users DROP CONSTRAINT users_role_check, "
                                  "ADD CONSTRAINT users_role_check CHECK (role IN %1)").arg(Roles)) ? QString() : widen.lastError().text();
    }
    QSqlQuery sql(db);
    if (!sql.exec("SELECT sql FROM sqlite_master WHERE name = 'users'") || !sql.next() || sql.value(0).toString().contains("'cocinero'"))
        return {};
    sql.finish();
    // Corre antes de agregar columnas nuevas a users (photo): la tabla rehecha solo lleva las originales.
    // SQLite no cambia un CHECK: se rehace la tabla. Sin llaves foráneas mientras, para que DROP no toque ventas ni cortes.
    QSqlQuery fk(db);
    const bool fkOn = fk.exec("PRAGMA foreign_keys;") && fk.next() && fk.value(0).toBool(); // la copia local no las usa
    fk.finish();
    QSqlQuery(db).exec("PRAGMA foreign_keys = OFF;");
    QSqlQuery q(db);
    const bool ok = db.transaction() &&
        q.exec(QString(R"(CREATE TABLE users_new (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            username TEXT UNIQUE NOT NULL,
            password_hash TEXT NOT NULL,
            salt TEXT NOT NULL,
            full_name TEXT NOT NULL,
            role TEXT NOT NULL CHECK(role IN %1),
            active BOOLEAN NOT NULL DEFAULT TRUE,
            created_at TEXT NOT NULL))").arg(Roles)) &&
        q.exec("INSERT INTO users_new (id, username, password_hash, salt, full_name, role, active, created_at) "
               "SELECT id, username, password_hash, salt, full_name, role, active, created_at FROM users") &&
        q.exec("DROP TABLE users") && q.exec("ALTER TABLE users_new RENAME TO users");
    QString error;
    if (!ok) error = q.lastError().text();
    else if (!db.commit()) error = db.lastError().text();
    if (!error.isEmpty()) db.rollback();
    if (fkOn) QSqlQuery(db).exec("PRAGMA foreign_keys = ON;");
    return error;
}

// Bases viejas guardaban solo la ruta de la imagen: copia los bytes a la columna "image".
void DatabaseManager::migrateProductImages(QSqlDatabase db) {
    QSqlQuery sel(db);
    sel.exec("SELECT id, image_path FROM products WHERE image IS NULL AND image_path <> '';");
    while (sel.next()) {
        QFile f(sel.value(1).toString());
        if (!f.open(QIODevice::ReadOnly)) continue; // archivo perdido: el producto queda sin imagen
        QSqlQuery upd(db);
        upd.prepare("UPDATE products SET image = :img WHERE id = :id;");
        upd.bindValue(":img", f.readAll());
        upd.bindValue(":id", sel.value(0));
        upd.exec();
    }
}
