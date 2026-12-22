#include <QTest>
#include <QPrinter>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include "../src/services/include/BarcodeGenerator.h"
#include "../src/services/include/TicketPrinter.h"
#include <ZXing/ReadBarcode.h>

// El papel es del ancho del rollo y crece con el contenido: antes era una hoja fija y un ticket largo perdía el total.
class TicketPrinterTest : public QObject {
    Q_OBJECT
    QTemporaryDir dir;

    QSizeF paper(int items, int width, double card = 0) {
        QSettings().setValue("ticket/paper", width);
        Sale sale;
        sale.sellerName = "Ana";
        sale.timestamp = QDateTime::currentDateTime();
        sale.storeDescription = "Gracias por su compra";
        sale.cardAmount = card;
        if (card > 0) sale.paymentMethod = "tarjeta";
        for (int i = 0; i < items; ++i) {
            SaleItem it;
            it.title = QString("Producto con un nombre bastante largo %1").arg(i + 1);
            it.quantity = 2;
            it.unitPrice = 1250.5;
            sale.items.append(it);
        }
        StoreConfig config;
        config.storeName = "Abarrotes La Esperanza";
        config.contactInfo = "Av. Hidalgo 123, Centro · Tel. 55 1234 5678";
        static QPrinter printer(QPrinter::HighResolution); // una sola: crearla busca impresoras y tarda ~1 s
        const QString keep = qEnvironmentVariable("OPENPOS_TEST_TICKETS"); // carpeta donde dejar los PDF para verlos
        printer.setOutputFileName(QString("%1/%2-%3%4.pdf").arg(keep.isEmpty() ? dir.path() : keep).arg(width).arg(items).arg(card > 0 ? "-tarjeta" : ""));
        if (!TicketPrinter::paintSaleTicket(printer, sale, config)) return {};
        return printer.pageLayout().fullRect(QPageLayout::Millimeter).size();
    }

private slots:
    void initTestCase() {
        QStandardPaths::setTestModeEnabled(true);
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path()); // no toca la configuración real
        QCoreApplication::setOrganizationName("OpenPOSTest");
        QCoreApplication::setApplicationName("OpenPOSTest");
    }

    void paperFollowsRollAndContent() {
        for (int width : {80, 58}) {
            const QSizeF few = paper(3, width), many = paper(40, width);
            QVERIFY(qAbs(few.width() - width) < 0.5);
            QVERIFY(qAbs(many.width() - width) < 0.5);
            QVERIFY(many.height() - few.height() > 37 * 2 * 3); // 2 renglones de 3 mm o más por cada producto extra
        }
    }

    // La vista previa de Configuración: del ancho del rollo a 203 ppp, y con todo el ticket dentro (abajo queda papel en blanco).
    void previewFollowsRollAndContent() {
        for (int width : {80, 58}) {
            QSettings().setValue("ticket/paper", width);
            Sale sale;
            StoreConfig config;
            config.storeName = "Abarrotes La Esperanza";
            const QImage few = TicketPrinter::previewSaleTicket(sale, config);
            sale.storeDescription = QString("Gracias por su compra ").repeated(20);
            const QImage many = TicketPrinter::previewSaleTicket(sale, config);
            QCOMPARE(few.width(), qRound(width / 25.4 * 203));
            QVERIFY(many.height() > few.height() + 100);
            const auto inked = [&](int from, int to) {
                for (int y = from; y < to; ++y)
                    for (int x = 0; x < many.width(); ++x) if (qGray(many.pixel(x, y)) < 128) return true;
                return false;
            };
            QVERIFY(inked(many.height() - 80, many.height() - 15));
            QVERIFY(!inked(many.height() - 15, many.height()));
        }
    }

    void cardSaleAddsReceipt() {
        QVERIFY(!paper(1, 80, 2501).isEmpty());
    }

    // El código del vale, con barras más cortas, debe seguir siendo legible y caber en 48 mm (384 puntos).
    void voucherBarcodeFits58mm() {
        const QImage img = BarcodeGenerator::generateCode39("VALE7K2M9QXR", 100, 2, 2).convertToFormat(QImage::Format_Grayscale8);
        QVERIFY(img.width() <= 384);
        const ZXing::ImageView view(img.constBits(), img.width(), img.height(), ZXing::ImageFormat::Lum, int(img.bytesPerLine()));
        const auto result = ZXing::ReadBarcode(view, ZXing::ReaderOptions().setFormats(ZXing::BarcodeFormat::Code39));
        QVERIFY(result.isValid());
        QVERIFY(QString::fromStdString(result.text()).contains("VALE7K2M9QXR"));
    }
};

QTEST_MAIN(TicketPrinterTest)
#include "TicketPrinterTest.moc"
