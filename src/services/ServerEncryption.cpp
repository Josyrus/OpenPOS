#include "include/ServerEncryption.h"
#include "include/TlsIdentity.h"
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>
#include <QSslCertificate>
#include <QRegularExpression>
#include <QDateTime>
#include <QThread>
#include <QCryptographicHash>

namespace ServerEncryption {

static const QStringList Loopback = {"127.0.0.1/32", "::1/128", "localhost", "127.0.0.1", "::1"};

QStringList hardenHba(const QStringList &lines, const QString &database, const QString &dbUser, const QString &network) {
    QStringList out;
    bool hasLine = false;
    for (const QString &line : lines) {
        const QStringList f = line.trimmed().split(QRegularExpression("\\s+"));
        // PostgreSQL usa la primera línea que coincide: una "host" de esta base dejaría entrar sin cifrar.
        if (f.size() >= 4 && f[0] == "host" && (f[1] == database || f[1] == "all") && !Loopback.contains(f[3])) {
            out << "hostssl" + line.trimmed().mid(4);
            continue;
        }
        if (f.size() >= 4 && f[0] == "hostssl" && f[1] == database && f[2] == dbUser && f[3] == network) hasLine = true;
        out << line;
    }
    if (!hasLine) out << QString("hostssl %1 %2 %3 scram-sha-256  # OpenPOS: cajas de la red, solo cifrado").arg(database, dbUser, network);
    return out;
}

static QString literal(const QString &s) { return "'" + QString(s).replace("'", "''") + "'"; }

// El servidor escribe el archivo con sus propios permisos (por eso no hacen falta los del sistema). Una fila por
// línea, en CSV con separador y comillas que nunca aparecen: así ninguna línea se escapa ni se entrecomilla.
// secret: en Linux/macOS COPY crea el archivo legible por todos (0644), y PostgreSQL rechaza así la llave privada;
// se escribe con un programa del servidor bajo umask 077. Windows no revisa esos permisos.
static bool writeServerFile(QSqlQuery &q, const QString &path, const QStringList &lines, bool secret = false) {
    QStringList rows;
    for (QString l : lines) rows << literal(l.replace('\t', ' ').remove('\r'));
    static const QRegularExpression windowsPath("^[A-Za-z]:");
    const QString target = secret && !windowsPath.match(path).hasMatch()
        ? "PROGRAM " + literal("umask 077 && cat > '" + QString(path).replace("'", "'\\''") + "'")
        : literal(path);
    return q.exec(QString("COPY (SELECT NULLIF(l, '') FROM unnest(ARRAY[%1]::text[]) WITH ORDINALITY AS t(l, n) ORDER BY n) "
                          "TO %2 (FORMAT csv, DELIMITER E'\\x02', QUOTE E'\\x01')")
                      .arg(rows.join(','), target));
}

static QString value(QSqlQuery &q, const QString &sql) {
    return q.exec(sql) && q.next() ? q.value(0).toString() : QString();
}

static Result run(QSqlDatabase &db, const Request &r);

Result setup(const Request &r) {
    const QString conn = "openpos-preparar";
    Result res;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase("QPSQL", conn);
        res = run(db, r);
    }
    QSqlDatabase::removeDatabase(conn); // también si falló a medias
    return res;
}

static Result run(QSqlDatabase &db, const Request &r) {
    Result res;
    static const QRegularExpression name("^[A-Za-z0-9_]+$");
    static const QRegularExpression net("^[0-9]{1,3}(\\.[0-9]{1,3}){3}/[0-9]{1,2}$");
    if (!name.match(r.database).hasMatch() || !name.match(r.dbUser).hasMatch()) {
        res.error = "La base y el usuario solo pueden tener letras, números y _.";
        return res;
    }
    if (!net.match(r.network).hasMatch()) {
        res.error = "Escribe la red de las cajas así: 192.168.1.0/24";
        return res;
    }

    {
        db.setHostName(r.host);
        db.setPort(r.port);
        db.setDatabaseName("postgres");
        db.setUserName(r.superUser);
        db.setPassword(r.password);
        db.setConnectOptions("connect_timeout=5");
        QSqlQuery q(db);
        auto fail = [&](const QString &what) {
            res.error = what + (q.lastError().isValid() ? ":\n" + q.lastError().text() : QString());
            return res;
        };
        if (!db.open()) {
            res.error = "No se pudo entrar como " + r.superUser + ":\n" + db.lastError().text()
                        + "\n\nHazlo en la computadora del servidor, con servidor = localhost.";
            return res;
        }
        if (value(q, "SELECT rolsuper FROM pg_roles WHERE rolname = current_user") != "true")
            return fail(r.superUser + " no es superusuario de PostgreSQL (usa postgres)");

        const QString data = value(q, "SHOW data_directory");
        const QString hba = value(q, "SHOW hba_file");
        const QString crt = data + "/openpos-server.crt", key = data + "/openpos-server.key";
        if (data.isEmpty() || hba.isEmpty()) return fail("No se pudo leer la configuración del servidor");

        // 1. Certificado: si ya hay uno se reutiliza, así las cajas no tienen que volver a confirmar la huella.
        QString pem = value(q, "SELECT pg_read_file(" + literal(crt) + ", 0, 100000, true)");
        if (pem.isEmpty() || value(q, "SELECT (pg_stat_file(" + literal(key) + ", true)).size IS NOT NULL") != "true") {
            QByteArray certPem, keyPem;
            if (!TlsIdentity::generate(&certPem, &keyPem)) return fail("No se pudo crear el certificado");
            // La llave queda solo para el servicio de PostgreSQL: crea sus archivos sin permisos para otros.
            if (!writeServerFile(q, key, QString(keyPem).split('\n'), true) || !writeServerFile(q, crt, QString(certPem).split('\n')))
                return fail("No se pudo guardar el certificado en " + data);
            pem = certPem;
        }
        const QSslCertificate cert(pem.toUtf8(), QSsl::Pem);
        if (cert.isNull()) return fail("El certificado " + crt + " está dañado; bórralo y vuelve a intentar");

        // 2. Cifrado encendido. ALTER SYSTEM no toca postgresql.conf (va a postgresql.auto.conf).
        for (const QString &sql : QStringList{"ALTER SYSTEM SET ssl = on", "ALTER SYSTEM SET ssl_cert_file = " + literal(crt),
                                   "ALTER SYSTEM SET ssl_key_file = " + literal(key),
                                   QString("ALTER SYSTEM SET ssl_min_protocol_version = 'TLSv1.2'"), QString("SELECT pg_reload_conf()")})
            if (!q.exec(sql)) return fail("No se pudo activar el cifrado");
        QThread::msleep(1500); // la recarga es asíncrona
        // SHOW ssl dice "on" aunque no haya podido cargar el certificado: se comprueba entrando cifrado.
        bool encrypted = false;
        {
            QSqlDatabase check = QSqlDatabase::addDatabase("QPSQL", "openpos-preparar-revisa");
            check.setHostName(r.host);
            check.setPort(r.port);
            check.setDatabaseName("postgres");
            check.setUserName(r.superUser);
            check.setPassword(r.password);
            check.setConnectOptions("sslmode=require;connect_timeout=5");
            encrypted = check.open();
        }
        QSqlDatabase::removeDatabase("openpos-preparar-revisa");
        if (!encrypted) return fail("PostgreSQL no cargó el certificado (revisa su registro); no se cambió quién puede entrar");

        // 3. pg_hba.conf, con copia: si el resultado tiene errores se regresa la copia y no se recarga.
        QStringList before = value(q, "SELECT pg_read_file(" + literal(hba) + ")").split('\n');
        if (!before.isEmpty() && before.last().isEmpty()) before.removeLast(); // el salto final, no una línea
        res.hbaBackup = hba + ".antes-openpos-" + QDateTime::currentDateTime().toString("yyyyMMddHHmmss");
        if (!writeServerFile(q, res.hbaBackup, before)) return fail("No se pudo respaldar " + hba);
        if (!writeServerFile(q, hba, hardenHba(before, r.database, r.dbUser, r.network))) return fail("No se pudo escribir " + hba);
        if (value(q, "SELECT count(*) FROM pg_hba_file_rules WHERE error IS NOT NULL") != "0") {
            writeServerFile(q, hba, before);
            return fail("El pg_hba.conf resultante tenía errores; se dejó como estaba");
        }
        if (!q.exec("SELECT pg_reload_conf()")) return fail("No se pudo recargar la configuración");

        // 4. Escuchar en la red: solo surte efecto al reiniciar el servicio.
        if (value(q, "SHOW listen_addresses") != "*") {
            if (!q.exec("ALTER SYSTEM SET listen_addresses = '*'")) return fail("No se pudo abrir PostgreSQL a la red");
            res.needsRestart = true;
        }
        res.serverCert = cert.toPem();
        res.fingerprint = cert.digest(QCryptographicHash::Sha256).toHex(':').toUpper();
    }
    return res;
}

}
