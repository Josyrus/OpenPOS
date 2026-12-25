#include <QTest>
#include "SpanishTexts.h"
#include <QApplication>
#include <QDialog>
#include <QFile>
#include <QGraphicsView>
#include <QTimer>
#include <QComboBox>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QSpinBox>
#include <QLabel>
#include <QPrinter>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include "../src/services/include/BarcodeGenerator.h"
#include "../src/services/include/TicketPrinter.h"
#include "../src/services/include/LabelPrinter.h"
#include "../src/ui/include/LabelDialog.h"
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
        installSpanishTexts();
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

    // Comanda de barra: solo lo de sus categorías, con las notas; un ticket de puro pan no imprime nada.
    void barOrderOnlyWhatIsPrepared() {
        QSettings().setValue("ticket/paper", 80);
        Sale sale;
        sale.id = 1284;
        sale.timestamp = QDateTime::currentDateTime();
        SaleItem bread, latte;
        bread.title = "Concha";
        bread.category = "Panadería";
        bread.quantity = 3;
        latte.title = "Latte grande";
        latte.category = "Cafetería";
        latte.quantity = 1;
        QPrinter printer(QPrinter::HighResolution);
        const auto height = [&](const QString &file) { // 0 = no imprimió
            const QString path = dir.filePath(file);
            printer.setOutputFileName(path);
            if (!TicketPrinter::paintBarOrder(printer, sale, {"Cafetería"})) return -1.0;
            return QFile::exists(path) ? printer.pageLayout().fullRect(QPageLayout::Millimeter).height() : 0.0;
        };
        sale.items = {bread};
        QCOMPARE(height("pan.pdf"), 0.0);
        sale.items = QVector<SaleItem>(15, latte); // más largo que el papel mínimo (ver paintRoll)
        const double plain = height("barra.pdf");
        QVERIFY(plain > 80);
        sale.items << bread;
        QCOMPARE(height("barra-pan.pdf"), plain); // el pan no ocupa renglón
        for (SaleItem &it : sale.items) it.note = "leche de almendra";
        QVERIFY(height("barra-notas.pdf") > plain);
        printer.setOutputFileName(dir.filePath("barra-58.pdf")); // el ancho elegido en la ventana de imprimir
        QVERIFY(TicketPrinter::paintBarOrder(printer, sale, {"Cafetería"}, 58));
        QCOMPARE(qRound(printer.pageLayout().fullRect(QPageLayout::Millimeter).width()), 58);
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

    // El número de venta sale en el ticket; el de una hecha sin conexión no, porque cambia al subirla.
    void saleNumberOnTicket() {
        Sale sale;
        StoreConfig config;
        const QImage none = TicketPrinter::previewSaleTicket(sale, config);
        sale.id = 7;
        const QImage seven = TicketPrinter::previewSaleTicket(sale, config);
        sale.id = 8;
        QVERIFY(seven.height() > none.height());
        QVERIFY(TicketPrinter::previewSaleTicket(sale, config) != seven);
        sale.pending = true;
        const QImage pending = TicketPrinter::previewSaleTicket(sale, config);
        sale.id = 7;
        QCOMPARE(TicketPrinter::previewSaleTicket(sale, config), pending);
    }

    void cardSaleAddsReceipt() {
        QVERIFY(!paper(1, 80, 2501).isEmpty());
    }

    // El comprobante para el negocio: una hoja más con cualquier medio que no sea efectivo, solo si está activado.
    void paymentCopyPages() {
        QSettings().setValue("ticket/paper", 80);
        SaleItem it;
        it.title = "Pan";
        it.quantity = 1;
        it.unitPrice = 100;
        Sale base;
        base.items = {it};
        const auto pages = [&](const Sale &sale, bool copy) {
            StoreConfig config;
            config.paymentCopy = copy;
            QPrinter printer(QPrinter::HighResolution);
            const QString path = dir.filePath("copia.pdf");
            printer.setOutputFileName(path);
            if (!TicketPrinter::paintSaleTicket(printer, sale, config)) return -1;
            QFile pdf(path);
            return pdf.open(QIODevice::ReadOnly) ? int(QString::fromLatin1(pdf.readAll()).count(QRegularExpression("/Type\\s*/Page\\b"))) : -1;
        };
        QCOMPARE(pages(base, true), 1); // efectivo
        Sale card = base, transfer = base, vales = base;
        card.paymentMethod = "tarjeta";
        card.cardAmount = 100;
        transfer.paymentMethod = "transferencia"; // sin transferAmount, como las ventas viejas
        vales.paymentMethod = "vales";
        vales.valeAmount = 60;
        for (const Sale &sale : {card, transfer, vales}) {
            QCOMPARE(pages(sale, true), 2);
            QCOMPARE(pages(sale, false), 1);
        }
        card.cancelledAt = QDateTime::currentDateTime(); // cancelado: no hay pago que comprobar
        QCOMPARE(pages(card, true), 1);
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

    void labelGrid() {
        LabelOptions o;
        QCOMPARE(LabelPrinter::grid(o), QSize(1, 1)); // rollo: una por hoja
        o.sheet = {215.9, 279.4};
        QCOMPARE(LabelPrinter::grid(o), QSize(3, 8)); // 195.9 x 259.4 útiles; 50 x 30 con 2 de separación
        o.label = {195.9, 259.4};
        QCOMPARE(LabelPrinter::grid(o), QSize(1, 1)); // justo lo que queda sin márgenes
        o.label = {196, 30};
        QVERIFY(LabelPrinter::grid(o).isEmpty());
        QPrinter printer(QPrinter::HighResolution);
        printer.setOutputFileName(dir.filePath("no-cabe.pdf"));
        QVERIFY(!LabelPrinter::paint(printer, {{Product(), 1}}, o, "Tienda"));
    }

    // Dibujada como la imprime una térmica (203 ppp), el lector lee el código; si no cabe, se avisa antes.
    void labelBarcodeIsReadable() {
        Product p;
        p.title = "Café de olla con piloncillo y canela 500 g";
        p.barcode = "75012345678";
        p.price = 89.5;
        LabelOptions o;
        o.store = o.category = true;
        for (const QSizeF size : {QSizeF(50, 30), QSizeF(25, 15), QSizeF(100, 60)}) {
            QVERIFY(LabelPrinter::barcodeFits(p.barcode, size.width()));
            const double mm = 203 / 25.4;
            QImage img((size * mm).toSize(), QImage::Format_RGB32);
            img.fill(Qt::white);
            {
                QPainter painter(&img);
                LabelPrinter::draw(painter, QRectF(img.rect()), mm, p, o, "Abarrotes La Esperanza");
            }
            const QString keep = qEnvironmentVariable("OPENPOS_TEST_TICKETS");
            if (!keep.isEmpty()) img.save(QString("%1/etiqueta-%2.png").arg(keep).arg(size.width()));
            const QImage gray = img.convertToFormat(QImage::Format_Grayscale8);
            const ZXing::ImageView view(gray.constBits(), gray.width(), gray.height(), ZXing::ImageFormat::Lum, int(gray.bytesPerLine()));
            const auto result = ZXing::ReadBarcode(view, ZXing::ReaderOptions().setFormats(ZXing::BarcodeFormat::Code39));
            QVERIFY2(result.isValid(), qPrintable(QString::number(size.width())));
            QVERIFY(QString::fromStdString(result.text()).contains(p.barcode));
        }
        QVERIFY(!LabelPrinter::barcodeFits(p.barcode, 20));
    }

    // La etiqueta no puede pasar de la hoja sin márgenes, aunque se teclee más o se cambie de hoja después.
    void labelDialogLimitsSizeAndCounts() {
        Product a, b;
        a.title = "Café";
        a.barcode = "75012345678";
        b.title = "Azúcar";
        b.barcode = "75087654321";
        double width = 0, height = 0, narrowed = 0;
        QString text, zero;
        bool ran = false, blocked = false;
        QTimer::singleShot(500, qApp, [&] {
            QWidget *dlg = QApplication::activeModalWidget();
            if (!dlg) return;
            const auto spin = [&](const char *name) { return dlg->findChild<QDoubleSpinBox *>(name); };
            auto *sheet = dlg->findChild<QComboBox *>("sheet");
            auto *next = dlg->findChild<QPushButton *>("primary");
            auto *summary = dlg->findChild<QLabel *>("labelSummary");
            QList<QSpinBox *> counts;
            for (QSpinBox *s : dlg->findChildren<QSpinBox *>()) counts << s;
            QList<QPushButton *> steps = dlg->findChildren<QPushButton *>("small"); // −, +, −, +
            for (int i = 0; i < 24; ++i) steps[1]->click();
            text = summary->text(); // 25 + 1 en carta, 24 por hoja
            const QString keep = qEnvironmentVariable("OPENPOS_TEST_TICKETS");
            if (!keep.isEmpty()) dlg->grab().save(keep + "/etiquetas.png");
            spin("width")->setValue(900);
            spin("height")->setValue(900);
            width = spin("width")->value();
            height = spin("height")->value();
            sheet->setCurrentIndex(sheet->count() - 1); // Otro…
            spin("sheetWidth")->setValue(80);
            narrowed = spin("width")->value();
            for (QSpinBox *s : counts) s->setValue(0);
            zero = summary->text();
            blocked = !next->isEnabled();
            ran = true;
            static_cast<QDialog *>(dlg)->reject();
        });
        showLabelDialog({a, b}, "Tienda", nullptr);
        QVERIFY(ran);
        QCOMPARE(text, QString("Etiquetas: 26 · Por hoja: 24 · Hojas: 2"));
        QCOMPARE(width, 195.9);
        QCOMPARE(height, 259.4);
        QCOMPARE(narrowed, 60.0); // 80 - 2 × 10
        QVERIFY(blocked);
        QVERIFY(!zero.isEmpty());
        QVERIFY(!QSettings().contains("labels/width")); // cancelar no guarda
    }

    // Con el papel ya elegido, la ventana de imprimir no lo vuelve a preguntar.
    void labelPreviewUsesChosenSheet() {
        Product p;
        p.title = "Café de olla";
        p.barcode = "75012345678";
        p.price = 89.5;
        LabelOptions o;
        o.sheet = {215.9, 279.4};
        QPrinter printer(QPrinter::HighResolution);
        bool asked = true;
        QTimer::singleShot(1500, qApp, [&] {
            QWidget *dlg = QApplication::activeModalWidget();
            if (!dlg) return;
            asked = dlg->findChild<QComboBox *>("paperSize") || dlg->findChild<QLineEdit *>("customPaper");
            const QString keep = qEnvironmentVariable("OPENPOS_TEST_TICKETS");
            if (!keep.isEmpty()) dlg->grab().save(keep + "/etiquetas-hoja.png");
            static_cast<QDialog *>(dlg)->reject();
        });
        QVERIFY(!showPrintDialog(printer, "Imprimir etiquetas", "prueba", nullptr, [&](QPrinter &q) { return LabelPrinter::paint(q, {{p, 26}}, o, "Tienda"); }, nullptr, true));
        QVERIFY(!asked);
        const QSizeF page = printer.pageLayout().fullRect(QPageLayout::Millimeter).size();
        QVERIFY(qAbs(page.width() - 215.9) < 1 && qAbs(page.height() - 279.4) < 1);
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
