#include <QTest>
#include <QApplication>
#include <QDialog>
#include <QFile>
#include <QGraphicsView>
#include <QTimer>
#include <QComboBox>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QSpinBox>
#include <QPrinter>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include "../src/services/include/BarcodeGenerator.h"
#include "../src/services/include/TicketPrinter.h"
#include "../src/ui/include/PrintDialog.h"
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
        for (int width : {80, 58, 44, 110}) {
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

#ifndef Q_OS_WIN
    // Con un "lp" falso: qué impresora recibe la orden y con qué bytes, y que una falla se avisa.
    void drawerSendsPulseToTicketPrinter() {
        QSettings().remove("ticket/printer");
        QVERIFY(!TicketPrinter::openDrawer());
        QSettings().setValue("ticket/printer", "Caja 1");
        const auto fakeLp = [&](const QByteArray &script) {
            QFile lp(dir.filePath("lp"));
            return lp.open(QIODevice::WriteOnly) && lp.write("#!/bin/sh\n" + script) > 0
                   && lp.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        };
        const QByteArray path = qgetenv("PATH");
        qputenv("PATH", dir.path().toLocal8Bit() + ":" + path);
        QVERIFY(fakeLp("cd '" + dir.path().toLocal8Bit() + "'\nprintf '%s|' \"$@\" > args\ncat > bytes\n"));
        const bool sent = TicketPrinter::openDrawer();
        QVERIFY(fakeLp("cat > /dev/null\nexit 1\n"));
        const bool failed = !TicketPrinter::openDrawer();
        qputenv("PATH", path);
        QSettings().remove("ticket/printer");
        QVERIFY(sent);
        QVERIFY(failed);
        QFile args(dir.filePath("args")), bytes(dir.filePath("bytes"));
        QVERIFY(args.open(QIODevice::ReadOnly) && bytes.open(QIODevice::ReadOnly));
        QCOMPARE(args.readAll(), QByteArray("-d|Caja 1|-o|raw|"));
        QCOMPARE(bytes.readAll().toHex(), QByteArray("1b700019fa1b700119fa"));
    }
#endif

    // La ventana de imprimir pinta la vista previa y, si se cancela, no recuerda ni imprime nada.
    void printDialogPreviewsAndCancels() {
        for (bool paper : {false, true}) {
            QPrinter printer(QPrinter::HighResolution);
            int painted = 0, width = 80;
            QTimer::singleShot(1500, qApp, [paper] {
                QWidget *dlg = QApplication::activeModalWidget();
                if (!dlg) return;
                const QString keep = qEnvironmentVariable("OPENPOS_TEST_TICKETS");
                if (!keep.isEmpty()) dlg->grab().save(QString("%1/imprimir-%2.png").arg(keep).arg(paper));
                static_cast<QDialog *>(dlg)->reject();
            });
            showPrintDialog(printer, "Imprimir", "prueba", paper ? nullptr : &width, [&](QPrinter &p) {
                ++painted;
                Sale sale;
                sale.timestamp = QDateTime::currentDateTime();
                StoreConfig config;
                config.storeName = "Abarrotes La Esperanza";
                return TicketPrinter::paintSaleTicket(p, sale, config);
            }, nullptr);
            QVERIFY(painted > 0);
            QVERIFY(!QSettings().contains("print/prueba"));
        }
    }

    // "Otro…" pide la medida en mm; mientras no se entienda, no deja imprimir.
    void printDialogCustomPaper() {
        QPrinter printer(QPrinter::HighResolution);
        QStringList wrong;
        bool ran = false;
        QTimer::singleShot(1000, qApp, [&] {
            QWidget *dlg = QApplication::activeModalWidget();
            if (!dlg) return;
            auto *sizes = dlg->findChild<QComboBox *>("paperSize");
            auto *custom = dlg->findChild<QLineEdit *>("customPaper");
            auto *print = dlg->findChild<QPushButton *>("primary");
            if (custom->isVisible()) wrong << "visible sin elegir Otro";
            sizes->setCurrentIndex(sizes->count() - 1);
            if (!custom->isVisible()) wrong << "oculto con Otro";
            for (const QString &bad : {"", "50", "50 x", "0 x 30", "50 x 3", "abc", "50 x 99999"}) {
                custom->setText(bad);
                if (print->isEnabled()) wrong << bad;
            }
            for (const auto &[text, size] : {std::pair{"62 x 29", QSizeF(62, 29)}, {"40,5X70.5 mm", QSizeF(40.5, 70.5)}}) {
                custom->setText(text);
                const QSizeF got = printer.pageLayout().fullRect(QPageLayout::Millimeter).size();
                if (!print->isEnabled() || qAbs(got.width() - size.width()) > 0.5 || qAbs(got.height() - size.height()) > 0.5) wrong << text;
            }
            const QString keep = qEnvironmentVariable("OPENPOS_TEST_TICKETS");
            if (!keep.isEmpty()) dlg->grab().save(keep + "/imprimir-otro.png");
            ran = true;
            static_cast<QDialog *>(dlg)->reject();
        });
        showPrintDialog(printer, "Imprimir", "prueba", nullptr, [](QPrinter &p) { return QPainter(&p).isActive(); }, nullptr);
        QVERIFY(ran);
        QCOMPARE(wrong, QStringList());
    }

    // En un rollo, "Otro…" cambia solo el ancho de esta impresión, no el de Configuración.
    void printDialogCustomRoll() {
        QSettings().setValue("ticket/paper", 80);
        QPrinter printer(QPrinter::HighResolution);
        int width = 76;
        bool ran = false, opensOnOther = false, hidden = false, barFixed = false;
        QTimer::singleShot(1000, qApp, [&] {
            QWidget *dlg = QApplication::activeModalWidget();
            if (!dlg) return;
            auto *sizes = dlg->findChild<QComboBox *>("paperSize");
            auto *spin = dlg->findChild<QSpinBox *>("rollWidth");
            opensOnOther = spin->isVisible() && spin->value() == 76;
            // Con la barra "según haga falta", un ticket que casi cabe la ponía y quitaba sin fin y trababa la caja.
            barFixed = dlg->findChild<QGraphicsView *>()->verticalScrollBarPolicy() == Qt::ScrollBarAlwaysOn;
            const QString keep = qEnvironmentVariable("OPENPOS_TEST_TICKETS");
            if (!keep.isEmpty()) dlg->grab().save(keep + "/imprimir-rollo.png");
            sizes->setCurrentIndex(1);
            hidden = !spin->isVisible() && width == 58;
            sizes->setCurrentIndex(sizes->count() - 1);
            spin->setValue(110);
            ran = true;
            static_cast<QDialog *>(dlg)->reject();
        });
        showPrintDialog(printer, "Imprimir", "prueba", &width, [](QPrinter &p) { return QPainter(&p).isActive(); }, nullptr);
        QVERIFY(ran);
        QVERIFY(opensOnOther);
        QVERIFY(barFixed);
        QVERIFY(hidden);
        QCOMPARE(width, 110);
        QCOMPARE(QSettings().value("ticket/paper").toInt(), 80);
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
