#include "include/Updater.h"
#include "include/Launcher.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QProcess>
#include <QStandardPaths>
#include <QSysInfo>
#include <QVersionNumber>
#include <filesystem>

QString Updater::assetSuffix() {
    if (QSysInfo::buildCpuArchitecture() != "x86_64") return {};
#if defined(Q_OS_WIN)
    return "-setup.exe";
#elif defined(Q_OS_LINUX)
    return "-x86_64.AppImage";
#else
    return {};
#endif
}

Updater::Release Updater::parse(const QByteArray &json, const QString &suffix, QString *error) {
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    Release r;
    r.version = o["tag_name"].toString();
    if (r.version.startsWith('v')) r.version.remove(0, 1);
    if (QVersionNumber::fromString(r.version).isNull()) {
        *error = QObject::tr("GitHub no devolvió una versión publicada.");
        return {};
    }
    for (const QJsonValue &v : o["assets"].toArray()) {
        if (!v["name"].toString().endsWith(suffix)) continue;
        r.url = QUrl(v["browser_download_url"].toString());
        if (const QString digest = v["digest"].toString(); digest.startsWith("sha256:")) r.sha256 = digest.mid(7).toLatin1().toLower();
    }
    if (r.url.scheme() != "https" || r.sha256.size() != 64)
        *error = QObject::tr("La versión %1 todavía no tiene el archivo para este sistema. Intenta más tarde.").arg(r.version);
    return r;
}

bool Updater::isNewer(const QString &version, const QString &current) {
    return QVersionNumber::fromString(version) > QVersionNumber::fromString(current);
}

QString Updater::appImagePath() {
    if (const QString running = Launcher::runningAppImage(); !running.isEmpty()) return running;
    return QDir::homePath() + "/.local/bin/OpenPOS.AppImage";
}

QNetworkReply *Updater::get(const QUrl &url) {
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, "OpenPOS"); // GitHub lo exige
    req.setTransferTimeout(30000); // sin recibir nada; una descarga lenta pero viva sigue
    QNetworkReply *reply = m_net.get(req);
    connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
    return reply;
}

void Updater::start(const QString &current) {
    emit message(QObject::tr("Buscando la última versión publicada..."));
    // "latest" no incluye borradores ni preliminares.
    QNetworkReply *reply = get(QUrl("https://api.github.com/repos/Josyrus/OpenPOS/releases/latest"));
    connect(reply, &QNetworkReply::finished, this, [this, reply, current] {
        if (reply->error() != QNetworkReply::NoError)
            return emit failed(QObject::tr("No se pudo consultar GitHub: %1").arg(reply->errorString()));
        QString error;
        const Release release = parse(reply->readAll(), assetSuffix(), &error);
        // Primero la versión: si ya es la instalada, no importa que le falte un archivo.
        if (!release.version.isEmpty() && !isNewer(release.version, current)) {
            emit message(QObject::tr("Ya tienes la última versión (%1; la última publicada es %2).").arg(current, release.version));
            return emit upToDate();
        }
        if (!error.isEmpty()) return emit failed(error);
        emit message(QObject::tr("Versión nueva: %1 (instalada: %2).").arg(release.version, current));
        download(release);
    });
}

void Updater::download(const Release &release) {
    QNetworkReply *reply = get(release.url);
    connect(reply, &QNetworkReply::downloadProgress, this, [this, last = -1](qint64 done, qint64 total) mutable {
        const int step = total > 0 ? int(done * 10 / total) : -1; // un renglón cada 10 %
        if (step <= last) return;
        last = step;
        emit message(QObject::tr("Descargando: %1 % de %2 MB").arg(step * 10).arg(total / 1048576.0, 0, 'f', 1));
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, sha256 = release.sha256] {
        if (reply->error() != QNetworkReply::NoError)
            return emit failed(QObject::tr("No se pudo descargar: %1").arg(reply->errorString()));
        const QByteArray data = reply->readAll();
        if (QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex() != sha256)
            return emit failed(QObject::tr("El archivo llegó incompleto o alterado: no se instaló. Intenta otra vez."));
        install(data);
    });
}

void Updater::install(const QByteArray &data) {
#ifdef Q_OS_WIN
    const QString file = QDir::tempPath() + "/OpenPOS-setup.exe";
    const QString backupWith = QCoreApplication::applicationFilePath();
#else
    // Junto al definitivo: el reemplazo es un solo paso y un corte a media escritura no deja la caja sin programa.
    const QString target = appImagePath(), file = target + ".nuevo", backupWith = file;
    QDir().mkpath(QFileInfo(target).path());
#endif
    QFile out(file);
    if (!out.open(QIODevice::WriteOnly) || out.write(data) != data.size() || !out.flush())
        return emit failed(QObject::tr("No se pudo escribir %1: %2").arg(QDir::toNativeSeparators(file), out.errorString()));
    out.close();
    out.setPermissions(out.permissions() | QFile::ExeOwner | QFile::ExeUser | QFile::ExeGroup | QFile::ExeOther);

    emit message(QObject::tr("Respaldando la base..."));
    // En Linux respalda la versión nueva: de paso prueba que abre en esta computadora antes de reemplazar la actual.
    auto *proc = new QProcess(this);
    proc->setProcessChannelMode(QProcess::MergedChannels);
    const auto fail = [this, proc, file](const QString &detail) {
        proc->deleteLater();
        QFile::remove(file);
        emit failed(QObject::tr("No se actualizó: no se pudo respaldar la base, o la versión nueva no abre en esta computadora. %1").arg(detail));
    };
    connect(proc, &QProcess::errorOccurred, this, [proc, fail](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) fail(proc->errorString());
    });
    connect(proc, &QProcess::finished, this, [=, this](int code, QProcess::ExitStatus status) {
        const QString output = QString::fromLocal8Bit(proc->readAll()).trimmed();
        if (status != QProcess::NormalExit || code != 0) return fail(output);
        proc->deleteLater();
        if (!output.isEmpty()) emit message(output);
#ifdef Q_OS_WIN
        emit ready(file, {"/SILENT", "/NORESTART", "/REABRIR=1"});
#else
        std::error_code error;
        std::filesystem::rename(file.toStdString(), target.toStdString(), error); // QFile::rename no reemplaza
        if (error) {
            QFile::remove(file);
            return emit failed(QObject::tr("No se pudo escribir %1: %2").arg(target, QString::fromStdString(error.message())));
        }
        if (Launcher::runningAppImage().isEmpty()) { // se compiló: que el menú y el inicio automático abran el AppImage y no lo compilado
            const bool autostart = Launcher::autostart();
            if (!Launcher::createShortcut(target) || (autostart && !Launcher::setAutostart(true, target)))
                emit message(QObject::tr("No se pudo agregar al menú. Ábrelo desde %1").arg(target));
        }
        emit message(QObject::tr("Instalado en %1").arg(target));
        emit ready(target, {});
#endif
    });
    proc->start(backupWith, {"--backup", QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/OpenPOS/backups"});
}
