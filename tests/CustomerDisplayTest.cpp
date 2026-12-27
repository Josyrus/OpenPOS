#include <QTest>
#include "SpanishTexts.h"
#include <QDir>
#include <QSettings>
#include <QStandardPaths>
#include "../src/ui/include/CustomerDisplay.h"
#include "../src/ui/include/Theme.h"

// Qué muestra la pantalla del cliente en cada momento del cobro. Con OPENPOS_SHOTS=carpeta guarda cada pantalla en PNG.
class CustomerDisplayTest : public QObject {
    Q_OBJECT
    QWidget m_cashier;
    CustomerDisplay &d() { return CustomerDisplay::instance(); }

    static QVector<SaleItem> items(int n) {
        QVector<SaleItem> list;
        for (int i = 1; i <= n; ++i) {
            SaleItem it;
            it.title = i % 4 ? QString("Producto %1").arg(i) : QString("Un producto con un nombre bastante largo que no cabe en su renglón %1").arg(i);
            it.byWeight = i % 5 == 0;
            it.quantity = it.byWeight ? 347 : i;
            it.unitPrice = it.byWeight ? 0.0235 : 12.5;
            it.discount = i == 2 ? 5 : 0;
            list << it;
        }
        return list;
    }
    QImage shot(const QString &name, const QSize &size = {960, 540}) {
        d().resize(size);
        const QImage image = d().grab().toImage();
        if (const QString dir = qEnvironmentVariable("OPENPOS_SHOTS"); !dir.isEmpty()) image.save(QDir(dir).filePath(name + ".png"));
        return image;
    }

private slots:
    void initTestCase() {
        installSpanishTexts();
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName("OpenPOSTest");
        QCoreApplication::setApplicationName("CustomerDisplayTest");
        QSettings().clear();
        m_cashier.show();
    }
    void cleanupTestCase() { QSettings().clear(); }

    void onlyShowsWhereItShould() {
        CustomerDisplay::open(&m_cashier, "Abarrotes Lupita");
        QVERIFY(!d().isVisible()); // apagada de fábrica
        for (const QString &where : {m_cashier.screen()->name(), QString("no-conectado")}) { // taparía al cajero, o no está
            QSettings().setValue("display/screen", where);
            CustomerDisplay::reload();
            QVERIFY(!d().isVisible());
        }
        QSettings().setValue("display/screen", "window");
        CustomerDisplay::reload();
        QVERIFY(d().isVisible());
        QVERIFY(!d().testAttribute(Qt::WA_QuitOnClose));
    }

    void ticket() {
        CustomerDisplay::showTicket({});
        const QImage welcome = shot("bienvenida");
        CustomerDisplay::showTicket(items(4));
        QCOMPARE(d().page(), CustomerDisplay::Ticket);
        QVERIFY(shot("ticket") != welcome);
        CustomerDisplay::showTicket(items(30));
        shot("ticket_largo");
        shot("ticket_vertical", {540, 960});
        Theme::setDark(true);
        shot("ticket_oscuro");
        Theme::setDark(false);
    }

    void imageShowsOnlyTheTotal() {
        const QString path = QDir::temp().filePath("openpos_display_test.png");
        QImage picture(4000, 1000, QImage::Format_RGB32);
        picture.fill(QColor("#336699"));
        QVERIFY(picture.save(path));
        QSettings().setValue("display/mode", "image");
        QSettings().setValue("display/image", path);
        CustomerDisplay::reload();
        CustomerDisplay::showTicket(items(4));
        const QImage four = shot("imagen");
        QCOMPARE(four.pixelColor(480, 210), QColor("#336699"));
        QFile::remove(path);
        CustomerDisplay::reload(); // la imagen ya no está: el nombre de la tienda, no los productos
        QVERIFY(shot("imagen_borrada") != four);
        QSettings().remove("display/mode");
        CustomerDisplay::reload();
    }

    void transferShowsQrAndAccount() {
        StoreConfig cfg;
        CustomerDisplay::showTransfer(350.5, cfg);
        shot("transferencia_sin_datos");
        cfg.transferInfo = "012345678901234567";
        cfg.transferHolder = "Guadalupe Hernández López";
        cfg.transferBank = "BBVA";
        CustomerDisplay::showTransfer(350.5, cfg);
        const QImage noQr = shot("transferencia");
        cfg.codiPayload = QString(R"({"TYP":20,"v":{"DEV":"%1"},"ic":{"IDC":"abc","SER":1}})").arg(QString(80, 'x'));
        CustomerDisplay::showTransfer(350.5, cfg);
        QCOMPARE(d().page(), CustomerDisplay::Transfer);
        QVERIFY(shot("transferencia_qr") != noQr);
        shot("transferencia_qr_vertical", {540, 960});
        CustomerDisplay::endPayment();
        QCOMPARE(d().page(), CustomerDisplay::Ticket);
    }

    void messages() {
        CustomerDisplay::showTerminal(1250, "Acerca tu tarjeta a la terminal");
        shot("terminal");
        CustomerDisplay::showTicket({}); // el carrito se vacía al cobrar: el cobro sigue a la vista
        QCOMPARE(d().page(), CustomerDisplay::Terminal);
        CustomerDisplay::showError("Tu pago fue rechazado. Prueba con otra tarjeta u otro medio de pago.");
        CustomerDisplay::endPayment();
        CustomerDisplay::showTicket(items(2)); // el ticket regresa, pero el error se alcanza a leer
        QCOMPARE(d().page(), CustomerDisplay::Error);
        shot("error");
        CustomerDisplay::showThanks(37.5);
        CustomerDisplay::showTicket({});
        QCOMPARE(d().page(), CustomerDisplay::Thanks);
        shot("gracias");
        CustomerDisplay::showTicket(items(1)); // el siguiente cliente
        QCOMPARE(d().page(), CustomerDisplay::Ticket);
    }
};

QTEST_MAIN(CustomerDisplayTest)
#include "CustomerDisplayTest.moc"
