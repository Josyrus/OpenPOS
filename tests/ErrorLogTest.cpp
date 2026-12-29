#include <QTest>
#include <QProcess>
#include <QTemporaryDir>
#include <cstdio>
#include <stdexcept>
#include "../src/services/include/ErrorLog.h"

// La prueba se abre a sí misma, falla a propósito y revisa lo que quedó escrito.
static int crash(const QString &how, const QString &file) {
    ErrorLog::install(file, "9.9.9");
    qWarning("aviso de prueba");
    qInfo("esto no se guarda");
    if (how == "throw") throw std::runtime_error("sin cambio en la caja");
    if (how == "segv") *reinterpret_cast<volatile int *>(quintptr(8)) = 1;
    return 0;
}

class ErrorLogTest : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;
    QString m_file = m_dir.filePath("errores.log");

    QString run(const QString &how, bool crashes) {
        QProcess p;
        p.start(QCoreApplication::applicationFilePath(), {"--crash", how, m_file});
        if (!p.waitForFinished(30000)) return "no terminó";
        if ((p.exitStatus() == QProcess::CrashExit || p.exitCode() != 0) != crashes) return "no terminó como se esperaba";
        QFile f(m_file);
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString("sin archivo");
    }
private slots:
    void init() { QFile::remove(m_file); }
    void warnings() {
        const QString log = run("none", false);
        QVERIFY2(log.contains("OpenPOS 9.9.9") && log.contains("aviso de prueba"), qPrintable(log));
        QVERIFY(!log.contains("esto no se guarda") && !log.contains("se cerró por un error"));
    }
    void crashes_data() {
        QTest::addColumn<QString>("expected");
        QTest::newRow("segv") << "se cerró por un error";
        QTest::newRow("throw") << "sin cambio en la caja";
    }
    void crashes() {
        QFETCH(QString, expected);
        const QString log = run(QTest::currentDataTag(), true);
        QVERIFY2(log.contains(expected) && log.contains("se cerró por un error"), qPrintable(log));
        QVERIFY2(log.section("se cerró por un error", 1).contains("ErrorLogTest"), qPrintable(log)); // dónde pasó
    }
    void trimsWhenBig() {
        QFile f(m_file);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QByteArray(3 * 1024 * 1024, 'x') + "lo último");
        f.close();
        const QString log = run("none", false);
        QVERIFY(log.size() < 1024 * 1024);
        QVERIFY(log.contains("lo último") && log.contains("aviso de prueba"));
    }
};

int main(int argc, char *argv[]) {
    QCoreApplication app(argc, argv);
    if (argc == 4 && qstrcmp(argv[1], "--crash") == 0) return crash(argv[2], QString::fromLocal8Bit(argv[3]));
    ErrorLogTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "ErrorLogTest.moc"
