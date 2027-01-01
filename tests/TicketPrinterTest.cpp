#include <QTest>
#include "SpanishTexts.h"
#include <QApplication>
#include <QDialog>
#include <QFile>
#include <QGraphicsView>
#include <QElapsedTimer>
#include <QThread>
#include <QTimer>
#include <QComboBox>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QSpinBox>
#include <QBuffer>
#include <QCheckBox>
#include <QInputDialog>
#include <QMessageBox>
#include <QLabel>
#include <QPrinter>
#include <QSettings>
#include <QStandardPaths>
#include <QTableWidget>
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
        config.taxId = "XAXX010101000";
        config.address = "Av. Hidalgo 123, Centro";
        config.contactInfo = "Tel. 55 1234 5678";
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
        QVERIFY(seven != none);
        QVERIFY(TicketPrinter::previewSaleTicket(sale, config) != seven);
        sale.pending = true;
        const QImage pending = TicketPrinter::previewSaleTicket(sale, config);
        sale.id = 7;
        QCOMPARE(TicketPrinter::previewSaleTicket(sale, config), pending);
    }

    // RFC, dirección y contacto: cada uno en su renglón, y sin hueco si falta.
    void storeDetailsOnTicket() {
        QSettings().setValue("ticket/paper", 80);
        StoreConfig config;
        int before = TicketPrinter::previewSaleTicket({}, config).height();
        for (QString StoreConfig::*field : {&StoreConfig::taxId, &StoreConfig::address, &StoreConfig::contactInfo}) {
            config.*field = "ABC";
            const int now = TicketPrinter::previewSaleTicket({}, config).height();
            QVERIFY(now > before);
            before = now;
        }
    }

    // La cuenta de una mesa dice cuál fue, quién atendió y cuántos eran.
    void tableOnTicket() {
        QSettings().setValue("ticket/paper", 80);
        Sale sale;
        StoreConfig config;
        const int plain = TicketPrinter::previewSaleTicket(sale, config).height();
        sale.tableName = "Mesa 4";
        sale.waiterName = "Beto";
        sale.guests = 3;
        QVERIFY(TicketPrinter::previewSaleTicket(sale, config).height() > plain);
    }

    // Lo que lleva un compuesto sale solo si está marcado en Configuración, también en un rollo angosto.
    void componentsOnTicket() {
        SaleItem combo;
        combo.title = "Combo";
        combo.quantity = 1;
        combo.unitPrice = 50;
        Sale plain, composite;
        plain.items = {combo};
        combo.components = "2 Pan, 0.050 kg Jamón";
        composite.items = {combo};
        const auto height = [](const Sale &s) { return TicketPrinter::previewSaleTicket(s, {}).height(); };
        for (int width : {80, 44}) {
            QSettings().setValue("ticket/paper", width);
            QSettings().remove("ticket/components");
            QCOMPARE(height(composite), height(plain));
            QSettings().setValue("ticket/components", true);
            QVERIFY(height(composite) > height(plain));
        }
        QSettings().remove("ticket/components");
    }

    // El agradecimiento a OpenPOS sale solo si está marcado en Configuración.
    void openposThanksOnTicket() {
        QSettings().setValue("ticket/paper", 58);
        QSettings().remove("ticket/openpos");
        const int plain = TicketPrinter::previewSaleTicket({}, {}).height();
        QSettings().setValue("ticket/openpos", true);
        const int thanks = TicketPrinter::previewSaleTicket({}, {}).height();
        QSettings().remove("ticket/openpos");
        QVERIFY(thanks > plain);
    }

    void amountsInWords() {
        const std::pair<double, const char *> cases[] = {
            {0, "Cero pesos 00/100 M.N."}, {1, "Un peso 00/100 M.N."}, {55, "Cincuenta y cinco pesos 00/100 M.N."},
            {21.5, "Veintiún pesos 50/100 M.N."}, {30, "Treinta pesos 00/100 M.N."}, {100, "Cien pesos 00/100 M.N."},
            {101.05, "Ciento un pesos 05/100 M.N."}, {1000, "Mil pesos 00/100 M.N."}, {19.999, "Veinte pesos 00/100 M.N."},
            {31516.29, "Treinta y un mil quinientos dieciséis pesos 29/100 M.N."}, {1000000, "Un millón de pesos 00/100 M.N."},
            {2100001, "Dos millones cien mil un pesos 00/100 M.N."}};
        for (const auto &[amount, words] : cases) QCOMPARE(TicketPrinter::amountInWords(amount), QString(words));
    }

    // El corte impreso: del ancho del rollo; a ciegas lleva menos (nada de lo esperado).
    void cashCutPrints() {
        CashCut cut;
        cut.id = 12;
        cut.sellerName = "Ana";
        cut.registerName = "Mostrador";
        cut.sellers = "Ana: $500.00 · Beto: $195.00";
        cut.openedAt = QDateTime::currentDateTime().addSecs(-3600);
        cut.timestamp = QDateTime::currentDateTime();
        cut.openingTotal = 200;
        cut.systemTotal = 695;
        cut.cashOut = 220;
        cut.countedTotal = 550;
        cut.difference = cut.countedTotal - cut.expectedCash();
        cut.salesCount = 9;
        cut.firstSale = 944;
        cut.lastSale = 952;
        StoreConfig config;
        config.storeName = "Abarrotes La Esperanza";
        const QString keep = qEnvironmentVariable("OPENPOS_TEST_TICKETS");
        QPrinter printer(QPrinter::HighResolution);
        for (int width : {80, 58}) {
            QSettings().setValue("ticket/paper", width);
            double heights[2];
            for (bool blind : {false, true}) {
                printer.setOutputFileName(QString("%1/corte-%2-%3.pdf").arg(keep.isEmpty() ? dir.path() : keep).arg(width).arg(blind));
                QVERIFY(TicketPrinter::paintCashCut(printer, cut, config, blind));
                const QSizeF size = printer.pageLayout().fullRect(QPageLayout::Millimeter).size();
                QVERIFY(qAbs(size.width() - width) < 0.5);
                heights[blind] = size.height();
            }
            QVERIFY(heights[false] > heights[true]);
        }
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
        // A domicilio: una hoja más, la del repartidor.
        Sale delivery = base;
        delivery.orderName = "Ana";
        delivery.delivery = {"Av. Hidalgo 123, Centro", "55 1234 5678", "19.4326,-99.1332"};
        QCOMPARE(pages(delivery, true), 2);
        delivery.cancelledAt = QDateTime::currentDateTime();
        QCOMPARE(pages(delivery, true), 1);
        card.delivery = delivery.delivery;
        QCOMPARE(pages(card, true), 3);
        card.cancelledAt = QDateTime::currentDateTime(); // cancelado: no hay pago que comprobar
        QCOMPARE(pages(card, true), 1);
    }

    void deliveryCoordsFromMaps() {
        const QString ok = "19.4326,-99.1332";
        for (const char *text : {"19.4326, -99.1332", " (19.4326,-99.1332) ", "https://www.google.com/maps?q=19.4326,-99.1332",
                                 "https://www.google.com/maps/search/?api=1&query=19.4326%2C-99.1332", "https://www.google.com/maps/search/19.4326,+-99.1332",
                                 "https://www.google.com/maps/place/Casa/@19.5,-99.5,17z/data=!3m1!4b1!4m5!3m4!8m2!3d19.4326!4d-99.1332"})
            QCOMPARE(Delivery::parseCoords(text), ok);
        for (const char *text : {"", "Av. Hidalgo 123", "119.4326,-99.1332", "95.1,-99.1", "19.4,-190.5", "https://maps.app.goo.gl/abc123",
                                 "https://www.google.com/maps/@19.5,-99.5,17z", "https://www.google.com/maps/dir/19.4,-99.1/19.5,-99.2"})
            QVERIFY2(Delivery::parseCoords(text).isEmpty(), text);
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
        const auto received = [&] {
            QFile bytes(dir.filePath("bytes"));
            return bytes.open(QIODevice::ReadOnly) ? bytes.readAll() : QByteArray();
        };
        const QByteArray pulse = received();
        QByteArrayList pins; // el elegido en Configuración, y el que pide Detectar aunque haya otro elegido
        for (const auto &[saved, asked] : {std::pair{2, 0}, {5, 0}, {5, 2}}) {
            QSettings().setValue("ticket/drawerPin", saved);
            TicketPrinter::openDrawer(asked);
            pins << received().toHex();
        }
        QSettings().remove("ticket/drawerPin");
        QSettings().setValue("ticket/paper", 80);
        Sale sale;
        StoreConfig config;
        config.storeName = "Abarrotes La Esperanza";
        const bool ticketSent = TicketPrinter::openDrawerAndPrint(sale, config);
        const QByteArray ticket = received();
        QVERIFY(fakeLp("cat > /dev/null\nexit 1\n"));
        const bool failed = !TicketPrinter::openDrawer() && !TicketPrinter::openDrawerAndPrint(sale, config);
        qputenv("PATH", path);
        QSettings().remove("ticket/printer");
        QVERIFY(sent);
        QVERIFY(failed);
        QFile args(dir.filePath("args"));
        QVERIFY(args.open(QIODevice::ReadOnly));
        QCOMPARE(args.readAll(), QByteArray("-d|Caja 1|-o|raw|"));
        QCOMPARE(pulse.toHex(), QByteArray("1b700019641b70011964"));
        QCOMPARE(pins, (QByteArrayList{"1b70001964", "1b70011964", "1b70001964"}));
        // El ticket en el mismo trabajo: cajón, todas las franjas de la imagen (72 bytes = 576 puntos) y corte.
        QVERIFY(ticketSent);
        const QByteArray start = QByteArray(2048, '\0') + QByteArray::fromHex("1b40") + pulse;
        QVERIFY(ticket.startsWith(start));
        qsizetype at = start.size();
        int rows = 0;
        bool ink = false;
        while (ticket.mid(at, 4) == QByteArray::fromHex("1d763000")) {
            QCOMPARE(int(uchar(ticket[at + 4])), 72);
            const int band = uchar(ticket[at + 6]);
            for (const char c : ticket.mid(at + 8, band * 72)) ink = ink || c;
            rows += band;
            at += 8 + band * 72;
        }
        QVERIFY(ink);
        QCOMPARE(rows, TicketPrinter::previewSaleTicket(sale, config).height());
        QCOMPARE(ticket.mid(at).toHex(), QByteArray("1b64051d5601"));
    }
#endif

    // Una impresora que ya no existe se avisa: nada sale por otra. Dos veces, porque la conexión se reutiliza.
    void missingPrinterIsReported() {
        for (const char *key : {"bar/printer", "kitchen/printer"}) QSettings().setValue(key, "No existe");
        Sale sale;
        SaleItem it;
        it.title = "Café";
        it.category = "Barra";
        it.quantity = 1;
        sale.items = {it};
        bool printed = false;
        for (int i = 0; i < 2; ++i)
            printed = TicketPrinter::printBarOrder(sale, {"Barra"}) || TicketPrinter::printKitchenOrder({}, {})
                      || TicketPrinter::printCounterOrder(sale) || printed;
        for (const char *key : {"bar/printer", "kitchen/printer"}) QSettings().remove(key);
        QVERIFY(!printed);
    }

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

    // Etiqueta de exhibición: foto, nombre y precio; lo que se mueve a mano no recorre lo demás.
    void labelPartsAndPhoto() {
        Product p;
        p.title = "Pan";
        p.price = 3;
        LabelOptions o;
        o.image = true;
        o.bars = o.number = false;
        QCOMPARE(LabelPrinter::parts(p, o, "").size(), 2); // sin foto no se le deja hueco
        QImage photo(40, 40, QImage::Format_RGB32);
        photo.fill(Qt::red);
        QBuffer buffer(&p.image);
        QVERIFY(buffer.open(QIODevice::WriteOnly) && photo.save(&buffer, "PNG"));
        const auto before = LabelPrinter::parts(p, o, "");
        QCOMPARE(before.size(), 3);
        QCOMPARE(before[0].key, QString("image"));
        QVERIFY(qAbs(before[2].place.bottom() - 1) < 1e-9);
        o.places["image"] = QRectF(0.5, 0.5, 0.5, 0.5);
        const auto after = LabelPrinter::parts(p, o, "");
        QCOMPARE(after[0].place, QRectF(0.5, 0.5, 0.5, 0.5));
        QCOMPARE(after[1].place, before[1].place);
        QImage img(500, 300, QImage::Format_RGB32);
        img.fill(Qt::white);
        {
            QPainter painter(&img);
            LabelPrinter::draw(painter, QRectF(img.rect()), 10, p, o, "");
        }
        QCOMPARE(img.pixelColor(367, 217), QColor(Qt::red)); // el centro de su nuevo lugar
        QCOMPARE(img.pixelColor(100, 40), QColor(Qt::white));
    }

    // La imagen general es una parte más; el fondo llena la etiqueta y, aunque sea negro, el código se sigue leyendo.
    void labelPictureAndBackground() {
        Product p;
        p.title = "Pan";
        p.barcode = "75012345678";
        p.price = 3;
        LabelOptions o;
        o.picture = o.background = true;
        QCOMPARE(LabelPrinter::parts(p, o, "").size(), 4); // sin elegirlas no dejan hueco
        o.pictureImage = QImage(40, 40, QImage::Format_RGB32);
        o.pictureImage.fill(Qt::red);
        o.backgroundImage = QImage(300, 30, QImage::Format_RGB32); // muy alargada: se recorta, sin dejar orillas
        o.backgroundImage.fill(Qt::black);
        QCOMPARE(LabelPrinter::parts(p, o, "").first().key, QString("picture"));
        o.places["picture"] = QRectF(0, 0, 0.2, 0.2);
        const double mm = 203 / 25.4;
        QImage img((o.label * mm).toSize(), QImage::Format_RGB32);
        img.fill(Qt::white);
        {
            QPainter painter(&img);
            LabelPrinter::draw(painter, QRectF(img.rect()), mm, p, o, "");
        }
        const QString keep = qEnvironmentVariable("OPENPOS_TEST_TICKETS");
        if (!keep.isEmpty()) img.save(keep + "/etiqueta-fondo.png");
        QCOMPARE(img.pixelColor(1, 1), QColor(Qt::black));
        QCOMPARE(img.pixelColor(img.width() - 2, img.height() - 2), QColor(Qt::black));
        const QRectF box = LabelPrinter::usable(QRectF(img.rect()), mm);
        QCOMPARE(img.pixelColor(int(box.left() + box.width() * 0.1), int(box.top() + box.height() * 0.1)), QColor(Qt::red));
        const QImage gray = img.convertToFormat(QImage::Format_Grayscale8);
        const ZXing::ImageView view(gray.constBits(), gray.width(), gray.height(), ZXing::ImageFormat::Lum, int(gray.bytesPerLine()));
        const auto result = ZXing::ReadBarcode(view, ZXing::ReaderOptions().setFormats(ZXing::BarcodeFormat::Code39));
        QVERIFY(result.isValid());
        QVERIFY(QString::fromStdString(result.text()).contains(p.barcode));
    }

    // Arrastrar, cambiar de tamaño, el teclado y restablecer; nada se sale de la etiqueta.
    void labelDesignIsDragged() {
        Product p;
        p.title = "Pan";
        p.price = 3;
        p.barcode = "75012345678";
        QImage photo(200, 200, QImage::Format_RGB32);
        photo.fill(QColor("#d9a05b"));
        QBuffer buffer(&p.image);
        QVERIFY(buffer.open(QIODevice::WriteOnly) && photo.save(&buffer, "PNG"));
        QSettings settings;
        for (const char *key : {"bars", "number"}) settings.setValue(QString("labels/") + key, false);
        settings.setValue("labels/image", true);
        QImage start, dragged, sideways, outside, keyed, restored;
        int left = -1, right = -1, startLeft = -1, startRight = -1;
        QTimer::singleShot(500, qApp, [&] {
            QWidget *dlg = QApplication::activeModalWidget();
            if (!dlg) return;
            auto *editor = dlg->findChild<QWidget *>("labelEditor");
            const QPoint c = editor->rect().center();
            const auto drag = [&](QPoint from, QPoint to) {
                QTest::mousePress(editor, Qt::LeftButton, {}, from);
                QTest::mouseMove(editor, to);
                QTest::mouseRelease(editor, Qt::LeftButton, {}, to);
            };
            const QPoint onPhoto(c.x(), c.y() - editor->height() / 4);
            start = editor->grab().toImage();
            drag(onPhoto, onPhoto + QPoint(0, 50));
            dragged = editor->grab().toImage();
            drag(onPhoto + QPoint(0, 50), onPhoto + QPoint(-5000, 0)); // hasta la izquierda, sin achicarse
            sideways = editor->grab().toImage();
            for (int x = 0; x < sideways.width(); ++x)
                if (sideways.pixelColor(x, onPhoto.y()) == QColor("#d9a05b")) (left < 0 ? left : right) = x;
            for (int x = 0; x < start.width(); ++x)
                if (start.pixelColor(x, onPhoto.y()) == QColor("#d9a05b")) (startLeft < 0 ? startLeft : startRight) = x;
            const QString keep = qEnvironmentVariable("OPENPOS_TEST_TICKETS");
            if (!keep.isEmpty()) dlg->grab().save(keep + "/etiquetas-diseno.png");
            drag(QPoint((left + right) / 2, onPhoto.y()), QPoint((left + right) / 2, 5000));
            outside = editor->grab().toImage();
            QTest::keyClick(editor, Qt::Key_Up, Qt::ShiftModifier);
            keyed = editor->grab().toImage();
            dlg->findChild<QPushButton *>("resetDesign")->click();
            QTest::mouseClick(editor, Qt::LeftButton, {}, QPoint(1, 1)); // quita la selección
            restored = editor->grab().toImage();
            static_cast<QDialog *>(dlg)->reject();
        });
        showLabelDialog({p}, "Tienda", nullptr);
        settings.remove("labels");
        QVERIFY(!start.isNull());
        QVERIFY(left >= 0 && left < startLeft - 50);
        QVERIFY(qAbs((right - left) - (startRight - startLeft)) <= 3); // mismo tamaño
        QVERIFY(dragged != start && outside != sideways && keyed != outside);
        QCOMPARE(restored, start);
    }

    // Las ya hechas se aplican completas; una propia se guarda, se reconoce al volver a abrir y se borra.
    void labelTemplates() {
        Product p;
        p.title = "Pan de muerto";
        p.price = 1234.5;
        p.barcode = "75012345678";
        QImage photo(200, 200, QImage::Format_RGB32);
        photo.fill(QColor("#d9a05b"));
        QBuffer buffer(&p.image);
        QVERIFY(buffer.open(QIODevice::WriteOnly) && photo.save(&buffer, "PNG"));
        const QString keep = qEnvironmentVariable("OPENPOS_TEST_TICKETS");
        const auto withDialog = [&](const std::function<void(QWidget *, QComboBox *)> &steps) {
            bool ran = false;
            QTimer::singleShot(500, qApp, [&] {
                QWidget *dlg = QApplication::activeModalWidget();
                if (!dlg) return;
                steps(dlg, dlg->findChild<QComboBox *>("templates"));
                ran = true;
                static_cast<QDialog *>(dlg)->reject();
            });
            showLabelDialog({p}, "Tienda", nullptr);
            return ran;
        };
        const auto choose = [](QComboBox *box, int i) {
            box->setCurrentIndex(i);
            emit box->activated(i);
        };
        const auto answer = [](const std::function<void(QWidget *)> &reply) { // la ventana que se abre encima
            QTimer::singleShot(200, qApp, [reply] { reply(QApplication::activeModalWidget()); });
        };
        QStringList failed;
        int ready = 0;
        QString opened, saved, edited, reopened, afterDelete;
        bool canDeleteReady = true;
        double size = 0;
        QVERIFY(withDialog([&](QWidget *dlg, QComboBox *box) {
            opened = box->currentText();
            ready = box->count();
            for (int i = 0; i < ready; ++i) {
                choose(box, i);
                if (box->currentIndex() != i) failed << box->itemText(i);
                if (!keep.isEmpty()) dlg->findChild<QWidget *>("labelEditor")->grab().save(QString("%1/plantilla-%2.png").arg(keep).arg(i));
            }
            if (!keep.isEmpty()) dlg->grab().save(keep + "/plantillas.png");
            canDeleteReady = dlg->findChild<QPushButton *>("deleteTemplate")->isEnabled();
            dlg->findChild<QDoubleSpinBox *>("width")->setValue(72.5);
            answer([](QWidget *w) {
                w->findChild<QLineEdit *>()->setText("Panadería / 1");
                static_cast<QDialog *>(w)->accept();
            });
            dlg->findChild<QPushButton *>("saveTemplate")->click();
            saved = box->currentText();
            dlg->findChild<QCheckBox *>("price")->click();
            edited = box->currentText();
        }));
        QVERIFY(withDialog([&](QWidget *dlg, QComboBox *box) {
            choose(box, box->findText("Panadería / 1"));
            reopened = box->currentText();
            size = dlg->findChild<QDoubleSpinBox *>("width")->value();
            answer([](QWidget *w) { static_cast<QMessageBox *>(w)->button(QMessageBox::Yes)->click(); });
            dlg->findChild<QPushButton *>("deleteTemplate")->click();
            afterDelete = QString::number(box->count());
        }));
        QSettings().remove("labels");
        QCOMPARE(opened, QString("Código de barras")); // lo de fábrica
        QVERIFY(ready >= 5);
        QVERIFY2(failed.isEmpty(), qPrintable(failed.join(", ")));
        QVERIFY(!canDeleteReady);
        QCOMPARE(saved, QString("Panadería / 1"));
        QVERIFY(edited.isEmpty());
        QCOMPARE(reopened, saved);
        QCOMPARE(size, 72.5);
        QCOMPARE(afterDelete, QString::number(ready));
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
        int firstRow = -1, clickedRow = -1; // el resaltado en la lista: el que se ve en el diseño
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
            auto *table = dlg->findChild<QTableWidget *>();
            const auto highlighted = [&] {
                const QModelIndexList rows = table->selectionModel()->selectedRows();
                return rows.size() == 1 ? rows.first().row() : -1;
            };
            firstRow = highlighted();
            QTest::mouseClick(table->viewport(), Qt::LeftButton, {}, table->visualItemRect(table->item(1, 0)).center());
            clickedRow = highlighted();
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
        QCOMPARE(firstRow, 0);
        QCOMPARE(clickedRow, 1);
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

    // Buscar impresoras no detiene la pantalla, y si la ventana se cierra antes no se le avisa a nadie.
    void printersAreFoundWithoutFreezing() {
        int answers = 0, late = 0;
        QWidget window;
        QElapsedTimer call;
        call.start();
        TicketPrinter::findPrinters(&window, [&](const QStringList &) { ++answers; QCOMPARE(QThread::currentThread(), qApp->thread()); });
        {
            QWidget closed;
            TicketPrinter::findPrinters(&closed, [&](const QStringList &) { ++late; });
        }
        QVERIFY(call.elapsed() < 200);
        QTRY_COMPARE_WITH_TIMEOUT(answers, 1, 30000);
        QTest::qWait(1500);
        QCOMPARE(late, 0);

        // Con una lista abierta espera a que se cierre.
        QComboBox combo(&window);
        combo.addItem("una");
        window.show();
        combo.showPopup();
        QVERIFY(QApplication::activePopupWidget());
        TicketPrinter::findPrinters(&window, [&](const QStringList &) { ++answers; });
        QTest::qWait(2000);
        QCOMPARE(answers, 1);
        combo.hidePopup();
        QTRY_COMPARE(answers, 2);
    }

    // La ventana de imprimir se abre sin esperar a que se busquen las impresoras, y al terminar trae las del sistema.
    void printDialogOpensAtOnce() {
        bool searched = false;
        QWidget window;
        TicketPrinter::findPrinters(&window, [&](const QStringList &) { searched = true; });
        QTRY_VERIFY_WITH_TIMEOUT(searched, 30000);
        const QStringList names = TicketPrinter::knownPrinters();
        if (names.isEmpty()) QSKIP("sin impresoras instaladas");
        QSettings().remove("print/prueba");
        int width = 80;
        qint64 opened = -1;
        QStringList listed;
        QString chosen;
        QElapsedTimer clock;
        clock.start();
        QTimer::singleShot(0, qApp, [&] {
            opened = clock.elapsed();
            QTimer::singleShot(2000, qApp, [&] {
                auto *dlg = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                auto *printers = dlg->findChild<QComboBox *>("printers");
                for (int i = 0; i < printers->count(); ++i) listed << printers->itemData(i).toString();
                chosen = printers->currentData().toString();
                printers->setCurrentIndex(printers->count() - 1); // a PDF y de vuelta, sin buscar otra vez
                clock.restart();
                printers->setCurrentIndex(0);
                dlg->reject();
            });
        });
        const auto printer = TicketPrinter::createPrinter("prueba");
        showPrintDialog(*printer, "Imprimir", "prueba", &width, [](QPrinter &p) { return QPainter(&p).isActive(); }, nullptr);
        QVERIFY2(opened < 500, qPrintable(QString::number(opened)));
        QVERIFY2(clock.elapsed() < 500, qPrintable(QString::number(clock.elapsed())));
        QCOMPARE(listed.takeLast(), QString()); // Guardar como PDF, al final
        QCOMPARE(QSet<QString>(listed.cbegin(), listed.cend()), QSet<QString>(names.cbegin(), names.cend()));
        QVERIFY(!chosen.isEmpty());
        QCOMPARE(printer->printerName(), names.contains(printer->printerName()) ? printer->printerName() : names.first());
    }
};

QTEST_MAIN(TicketPrinterTest)
#include "TicketPrinterTest.moc"
