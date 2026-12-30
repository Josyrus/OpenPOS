#include <QTest>
#include <cmath>
#include "SpanishTexts.h"
#include <QDir>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include "../src/ui/include/CustomerDisplay.h"
#include "../src/ui/include/Theme.h"
#include "../src/ui/include/Motion.h"
#include "../src/ui/include/SlideBox.h"
#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>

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
            it.byWeight = i % 5 == 0 ? ByWeight : ByPiece;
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

    // Al terminar (o apagadas) no queda nada encima de la ventana, y el panel cambia al momento.
    void animationsLeaveNothingBehind() {
        QWidget window;
        auto *row = new QHBoxLayout(&window);
        auto *panel = new QLabel("Panel");
        row->addWidget(new QLabel("Tabla"), 1);
        row->addWidget(panel);
        window.resize(400, 200);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        const auto overlays = [&window] { return window.findChildren<QWidget *>("motionOverlay").size(); };
        for (const bool on : {true, false}) {
            Motion::setEnabled(on);
            for (const bool open : {false, true}) {
                Motion::setOpen(panel, open, Qt::RightEdge);
                QCOMPARE(panel->isVisible(), open);
                Motion::fade(&window); // enseguida de otra: la reemplaza
                QCOMPARE(overlays(), on ? 1 : 0);
                QTRY_COMPARE(overlays(), 0);
            }
        }
        // Lo que salta al ticket: varios a la vez (clics seguidos), y ninguno si están apagadas.
        QPixmap photo(40, 30);
        photo.fill(Qt::red);
        const auto flyers = [&window] { return window.findChildren<QWidget *>("motionFlyer").size(); };
        const auto jump = [&] { Motion::fly(photo, &window, {0, 0, 40, 30}, panel, {0, 0, 20, 15}); };
        jump();
        QCOMPARE(flyers(), 0);
        Motion::setEnabled(true);
        jump();
        jump();
        QCOMPARE(flyers(), 2);
        QTRY_COMPARE(flyers(), 0);
    }

    // El modo oscuro con Glassmorfismo: se va sin dejar hueco y vuelve completo, también si se arrepienten a medio camino.
    void slideBoxHidesContent() {
        QWidget window;
        auto *column = new QVBoxLayout(&window);
        auto *content = new QLabel("Modo oscuro");
        auto *box = new SlideBox(content, 10);
        column->addWidget(box);
        column->addStretch();
        window.resize(300, 200);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        const int full = content->sizeHint().height() + 10;
        QTRY_COMPARE(box->height(), full);
        for (const bool on : {true, false}) {
            Motion::setEnabled(on);
            box->setOpen(false);
            QVERIFY(!content->isEnabled());
            QTRY_COMPARE(box->height(), 0);
            QTRY_VERIFY(content->isHidden()); // un cuadro después: la altura llega a 0 por redondeo antes de terminar
            box->setOpen(true);
            QTRY_COMPARE(box->height(), full);
            QVERIFY(content->isVisible() && content->isEnabled());
        }
        Motion::setEnabled(true);
        box->setOpen(false);
        QTRY_VERIFY(box->height() < full);
        box->setOpen(true);
        QTRY_COMPARE(box->height(), full);
    }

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

        QVERIFY(!d().close()); // por accidente, con la caja abierta
        QVERIFY(d().isVisible());
        m_cashier.hide();
        QVERIFY(d().close()); // si no, OpenPOS no terminaría
        m_cashier.show();
        CustomerDisplay::reload();
        QVERIFY(d().isVisible());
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

    // Cada diseño, con cada color, en claro y en oscuro: el texto de la barra superior se lee y sus fichas existen.
    void designsAreReadable() {
        const auto luminance = [](const QColor &c) {
            const auto f = [](double x) { return x <= 0.03928 ? x / 12.92 : std::pow((x + 0.055) / 1.055, 2.4); };
            return 0.2126 * f(c.redF()) + 0.7152 * f(c.greenF()) + 0.0722 * f(c.blueF());
        };
        const auto contrast = [&](const char *a, const char *b) {
            const double x = luminance(Theme::color(a)), y = luminance(Theme::color(b));
            return (qMax(x, y) + 0.05) / (qMin(x, y) + 0.05);
        };
        for (const QString &design : Theme::designs()) {
            Theme::setDesign(design);
            QCOMPARE(Theme::design(), design);
            if (design != Theme::designs().first()) {
                QFile file(OPENPOS_SOURCE_DIR "/resources/designs/" + design + ".qss");
                QVERIFY2(file.open(QFile::ReadOnly), qPrintable(file.fileName()));
                const QString css = QString::fromUtf8(file.readAll());
                static const QRegularExpression token("@(?!success|customer|order)([a-z-]+)@"); // esos solo los trae el tema personalizado
                for (auto it = token.globalMatch(css); it.hasNext();) {
                    const QString name = it.next().captured(1);
                    QVERIFY2(Theme::color(name).isValid(), qPrintable(design + ": " + name));
                }
            }
            for (const QString &theme : Theme::names())
                for (const bool dark : {false, true}) {
                    Theme::apply(theme);
                    Theme::setDark(dark);
                    QVERIFY2(contrast("bar-text", "bar") >= 4.0, qPrintable(design + " " + theme));
                    QVERIFY2(contrast("bar-mark", "bar-selected") >= 3.0, qPrintable(design + " " + theme)); // en negritas
                    QVERIFY2(contrast("accent-text", "accent-pressed-bg") >= 3.0, qPrintable(design + " " + theme)); // botones de Material
                    if (design == "cristal") { // texto directo sobre la foto: lo peor es una blanca, que oscurecida queda en 97
                        const double photo = luminance(QColor(97, 97, 97));
                        for (const char *ink : {"text", "muted", "accent-text", "danger"})
                            QVERIFY2((luminance(Theme::color(ink)) + 0.05) / (photo + 0.05) >= 4.5, qPrintable(theme + " " + ink));
                    }
                }
        }
        Theme::setDark(false);
        Theme::apply(Theme::names().first());
        Theme::setDesign(Theme::designs().first());
    }

    // Glassmorfismo: lo que se abre encima lleva de fondo lo de atrás, y aun sobre blanco se lee el texto. En los demás diseños, nada.
    void frostShowsWhatIsBehind() {
        QWidget back;
        back.setStyleSheet("background: white;");
        back.resize(400, 300);
        back.show();
        QWidget popup(&back, Qt::Popup);
        popup.setGeometry(QRect(back.mapToGlobal(QPoint(50, 50)), QSize(200, 100)));
        Theme::frost(&popup);
        QVERIFY(popup.property("frost").value<QPixmap>().isNull());
        Theme::setDesign("cristal");
        Theme::frost(&popup);
        const QImage frost = popup.property("frost").value<QPixmap>().toImage();
        QCOMPARE(frost.size(), popup.size());
        QVERIFY(qAbs(frost.pixelColor(100, 50).lightness() - 97) <= 2);
        Theme::setDesign(Theme::designs().first());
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

    void carousel() {
        const QStringList colors = {"#336699", "#993333"};
        QStringList paths;
        for (const QString &color : colors) {
            paths << QDir::temp().filePath("openpos_display_test_" + color.mid(1) + ".png");
            QImage picture(1600, 720, QImage::Format_RGB32);
            picture.fill(QColor(color));
            QVERIFY(picture.save(paths.last()));
        }
        paths.insert(1, "no-existe.png"); // se la salta
        const auto shown = [this] { return shot("carrusel").pixelColor(480, 210).name(); };
        QSettings().setValue("display/image", paths);
        QSettings().setValue("display/seconds", 1);
        CustomerDisplay::reload();
        CustomerDisplay::showTicket({}); // sin productos en el ticket
        QCOMPARE(shown(), colors[0]);
        QTRY_COMPARE_WITH_TIMEOUT(shown(), colors[1], 3000);
        QTRY_COMPARE_WITH_TIMEOUT(shown(), colors[0], 3000); // da la vuelta

        CustomerDisplay::showTicket(items(2)); // con productos se ven ellos, y no avanza
        QVERIFY(!colors.contains(shown()));
        QTest::qWait(1500);
        CustomerDisplay::showThanks(5); // cada compra termina con la siguiente
        CustomerDisplay::showTicket({});
        QCOMPARE(d().page(), CustomerDisplay::Thanks);
        QCOMPARE(shown(), colors[1]);
        shot("gracias_imagen");

        QSettings().setValue("display/mode", "image"); // imagen y total: durante la venta se queda fija
        CustomerDisplay::reload();
        CustomerDisplay::showTicket(items(2));
        QTest::qWait(1500);
        QCOMPARE(shown(), colors[0]);

        QSettings().setValue("display/image", paths.last()); // como se guardaba cuando era una sola
        CustomerDisplay::reload();
        QCOMPARE(CustomerDisplay::images(), QStringList(paths.last()));
        QCOMPARE(shown(), colors[1]);
        for (const QString &path : paths) QFile::remove(path);
        for (const char *key : {"display/mode", "display/image", "display/seconds"}) QSettings().remove(key);
        CustomerDisplay::reload();
    }

    void imageFillsTheScreen() {
        const QString path = QDir::temp().filePath("openpos_display_fit.png"), blue = "#336699";
        QImage picture(4000, 1000, QImage::Format_RGB32); // muy ancha
        picture.fill(QColor(blue));
        QVERIFY(picture.save(path));
        QSettings().setValue("display/image", path);
        CustomerDisplay::reload();
        CustomerDisplay::showTicket(items(1)); // quita el "gracias"
        CustomerDisplay::showTicket({});
        const auto at = [](const QImage &image, double x, double y) { return image.pixelColor(int(image.width() * x), int(image.height() * y)).name(); };
        const QString bar = at(shot("completa"), 0.01, 0.98);
        QCOMPARE(at(shot("completa"), 0.5, 0.4), blue);
        QVERIFY(at(shot("completa"), 0.5, 0.02) != blue); // bordes
        QSettings().setValue("display/fit", "fill");
        CustomerDisplay::reload();
        QCOMPARE(at(shot("llena"), 0.5, 0.02), blue);
        QCOMPARE(at(shot("llena"), 0.01, 0.98), bar); // no tapa la bienvenida
        QSettings().setValue("display/showWelcome", false);
        QCOMPARE(at(shot("llena_sin_bienvenida"), 0.01, 0.98), blue);

        // La vista previa es igual, y no cambia lo que ve el cliente.
        CustomerDisplay::showTicket(items(2));
        const QImage ticket = shot("ticket_con_vista_previa");
        const QImage preview = CustomerDisplay::preview(path).toImage();
        QCOMPARE(at(preview, 0.5, 0.02), blue);
        QCOMPARE(at(preview, 0.01, 0.98), blue);
        QCOMPARE(shot("ticket_con_vista_previa"), ticket);
        QCOMPARE(at(ticket, 0.01, 0.98), bar); // en la venta, el total siempre
        QVERIFY(!CustomerDisplay::preview(QString()).isNull());
        QFile::remove(path);
        for (const char *key : {"display/image", "display/fit", "display/showWelcome"}) QSettings().remove(key);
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
