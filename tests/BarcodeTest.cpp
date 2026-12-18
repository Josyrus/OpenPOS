#include <QTest>
#include <QPainter>
#include "../src/services/include/BarcodeGenerator.h"

// El QR de CoDi se lee de una captura (con marco, textos y logos alrededor) y se vuelve a dibujar con el mismo contenido.
class BarcodeTest : public QObject {
    Q_OBJECT
private slots:
    void qrRoundTripThroughNoisyScreenshot() {
        const QString payload = R"({"TYP":20,"v":{"DEV":"00000000000000000000"},"ic":{"IDC":"a1b2c3","SER":0}})";
        QImage shot(720, 1280, QImage::Format_RGB32); // "captura" del teléfono
        shot.fill(QColor("#0b3d91"));
        QPainter p(&shot);
        p.setPen(Qt::white);
        p.setFont(QFont("Sans", 28));
        p.drawText(QRect(0, 60, 720, 80), Qt::AlignCenter, "Mi Banco · Cobrar con CoDi");
        p.fillRect(QRect(120, 300, 480, 480), Qt::white);
        p.setRenderHint(QPainter::SmoothPixmapTransform); // escalado y suavizado, como una captura
        p.drawImage(QRect(140, 320, 440, 440), BarcodeGenerator::qrCode(payload));
        p.drawText(QRect(0, 900, 720, 80), Qt::AlignCenter, "CLABE 012180001234567891");
        p.end();
        QCOMPARE(BarcodeGenerator::readQrCode(shot), payload);
        QCOMPARE(BarcodeGenerator::qrCode(BarcodeGenerator::readQrCode(shot)), BarcodeGenerator::qrCode(payload));
    }

    void noQrGivesEmpty() {
        QImage blank(300, 300, QImage::Format_RGB32);
        blank.fill(Qt::white);
        QVERIFY(BarcodeGenerator::readQrCode(blank).isEmpty());
        QVERIFY(BarcodeGenerator::readQrCode(QImage()).isEmpty());
    }
};

QTEST_MAIN(BarcodeTest)
#include "BarcodeTest.moc"
