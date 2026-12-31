#include <QTest>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include "../src/services/include/Scale.h"
#ifdef Q_OS_LINUX
#include <QSocketNotifier>
#include <cstdlib>
#include <fcntl.h>
#include <unistd.h>
#endif

class ScaleTest : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName("OpenPOSTest");
        QCoreApplication::setApplicationName("ScaleTest");
    }
    void cleanupTestCase() { QSettings().clear(); }

    void answers_data() {
        QTest::addColumn<int>("protocol");
        QTest::addColumn<QByteArray>("bytes");
        QTest::addColumn<double>("grams");
        QTest::addColumn<bool>("stable");
        QTest::addColumn<bool>("metric");
        const auto type6 = [](const QByteArray &data) { return "\x01\x02" + data + "x\x03\x04"; };
        QTest::newRow("torrey") << int(Scale::Torrey) << QByteArray(" 0.652kg \n") << 652.0 << true << true;
        QTest::newRow("torrey 12 kg") << int(Scale::Torrey) << QByteArray("12.345 kg\r\n") << 12345.0 << true << true;
        QTest::newRow("torrey negativo") << int(Scale::Torrey) << QByteArray("- 0.050kg\r") << -50.0 << true << true;
        QTest::newRow("torrey en libras") << int(Scale::Torrey) << QByteArray(" 1.500lb \n") << 2.0 << true << false;
        QTest::newRow("pd2") << int(Scale::CasType2) << QByteArray("\x02" "00175\r") << 175.0 << true << true;
        QTest::newRow("pd2 en movimiento") << int(Scale::CasType2) << QByteArray("\x02?A\r") << 0.0 << false << true;
        QTest::newRow("er") << int(Scale::CasType6) << type6("S  0.175kg") << 175.0 << true << true;
        QTest::newRow("er en movimiento") << int(Scale::CasType6) << type6("U  0.175kg") << 175.0 << false << true;
        QTest::newRow("er negativo") << int(Scale::CasType6) << type6("S- 0.175kg") << -175.0 << true << true;
        QTest::newRow("er pasada de peso") << int(Scale::CasType6) << type6("SFFFFFFFkg") << 0.0 << false << true;
    }
    // Llega byte por byte: no hay lectura hasta que está completa, y no deja restos que ensucien la siguiente.
    void answers() {
        QFETCH(int, protocol);
        QFETCH(QByteArray, bytes);
        QByteArray buffer;
        int count = 0;
        for (int round = 0; round < 2; ++round)
            for (const char c : std::as_const(bytes)) {
                buffer += c;
                if (const auto r = Scale::take(Scale::Protocol(protocol), buffer)) {
                    ++count;
                    QTEST(r->grams, "grams");
                    QTEST(r->stable, "stable");
                    QTEST(r->metric, "metric");
                }
            }
        QCOMPARE(count, 2);
    }

#ifdef Q_OS_LINUX
    // Una báscula de mentira en un puerto virtual: qué se le pide, y que solo entrega el peso cuando se detiene.
    void conversation_data() {
        QTest::addColumn<QString>("model");
        QTest::newRow("torrey") << "torrey";
        QTest::newRow("cas_pd2") << "cas_pd2";
        QTest::newRow("cas_er") << "cas_er";
    }
    void conversation() {
        QFETCH(QString, model);
        const int fd = posix_openpt(O_RDWR | O_NOCTTY | O_NONBLOCK);
        QVERIFY(fd >= 0 && grantpt(fd) == 0 && unlockpt(fd) == 0);
        const QString port = ptsname(fd);
        const int hold = ::open(ptsname(fd), O_RDWR | O_NOCTTY); // sin nadie del otro lado, leer de fd falla
        QSettings().setValue("scale/model", model);
        QSettings().setValue("scale/port", port);
        QVERIFY(Scale::configured());
        QList<int> weights{100, 300, 652}; // se está asentando; el último se repite
        QSocketNotifier notifier(fd, QSocketNotifier::Read);
        connect(&notifier, &QSocketNotifier::activated, this, [&] {
            char c;
            while (::read(fd, &c, 1) == 1) {
                QByteArray answer;
                if (c == 0x05 && model == "cas_er") answer = "\x06";
                else if (c == (model == "torrey" ? 'P' : model == "cas_pd2" ? 'W' : 0x11)) {
                    const int g = weights.size() > 1 ? weights.takeFirst() : weights.first();
                    const QByteArray kg = QByteArray::number(g / 1000.0, 'f', 3);
                    answer = model == "torrey" ? " " + kg + "kg \n" : model == "cas_pd2" ? "\x02" + QByteArray::number(g).rightJustified(5, '0') + "\r"
                                                                    : "\x01\x02S " + kg.rightJustified(6) + "kgx\x03\x04";
                }
                if (!answer.isEmpty()) QCOMPARE(::write(fd, answer.constData(), answer.size()), qsizetype(answer.size()));
            }
        });
        Scale scale;
        QList<double> usable;
        connect(&scale, &Scale::reading, this, [&](double grams) { if (grams > 0) usable << grams; });
        QTRY_VERIFY_WITH_TIMEOUT(!usable.isEmpty(), 4000);
        QCOMPARE(usable.first(), 652.0);
        ::close(hold);
        ::close(fd);
    }
#endif

    void missingPortIsReported() {
        QSettings().setValue("scale/model", "torrey");
        QSettings().setValue("scale/port", "no_existe");
        Scale scale;
        QSignalSpy spy(&scale, &Scale::reading);
        QVERIFY(spy.wait(2000));
        QCOMPARE(spy.first().first().toDouble(), 0.0);
    }
};

QTEST_GUILESS_MAIN(ScaleTest)
#include "ScaleTest.moc"
