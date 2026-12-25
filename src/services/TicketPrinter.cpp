#include "include/TicketPrinter.h"
#include <QPrinter>
#include <QPainter>
#include <QImage>
#include <QFont>
#include <QPageSize>
#include "include/BarcodeGenerator.h"
#include "../ui/include/PrintDialog.h"
#include <QDateTime>
#include <QBuffer>
#include <QMessageBox>
#include <QPdfWriter>
#include <QPrinterInfo>
#include <QSettings>
#include <functional>
#include <utility>
#ifdef Q_OS_WIN
#include <windows.h>
#include <winspool.h>
#undef small // windows.h lo define como char
#else
#include <QProcess>
#endif

namespace {

QString customerLine(const Sale &sale) {
    return sale.customerNumber.isEmpty() ? sale.customerName : QObject::tr("%1 (No. %2)").arg(sale.customerName, sale.customerNumber);
}

// Texto del QR de wifi; \ ; , : " van escapados.
QString wifiQr(const QString &ssid, const QString &password) {
    auto esc = [](QString s) {
        for (const QString c : {"\\", ";", ",", ":", "\""}) s.replace(c, "\\" + c);
        return s;
    };
    return QString("WIFI:T:WPA;S:%1;P:%2;;").arg(esc(ssid), esc(password));
}

// Logo tramado (Floyd–Steinberg) al tamaño en que se dibuja, [size] en px de 96 dpi: los grises salen como puntos.
// Se trama a 203 dpi, la resolución de las térmicas: más fino, el controlador lo reescala y el patrón se pierde.
static QImage dithered(const QImage &gray, QSize size) {
    return gray.scaled(size * 203 / 96, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
        .convertToFormat(QImage::Format_Mono, Qt::DiffuseDither);
}

// Ancho del rollo en mm. Por computadora (QSettings): cada caja tiene su impresora.
int paperWidth() {
    const int mm = QSettings().value("ticket/paper").toInt();
    return mm < TicketPrinter::MinPaper || mm > TicketPrinter::MaxPaper ? 80 : mm;
}

QFont mono(int px, bool bold = false) {
    QFont f("Monospace");
    f.setPixelSize(px); // en píxeles, no puntos: un tamaño en puntos ya crece con los dpi y se escalaría dos veces
    f.setBold(bold);
    return f;
}

// Lo que se va dibujando hacia abajo en el rollo. Medidas en px de pantalla (96 por pulgada).
struct Roll {
    QPainter &painter;
    int width;
    int y = 10;

    // Ajusta en varias líneas lo que no cabe a lo ancho.
    void text(const QFont &font, const QString &s, int flags = Qt::AlignHCenter, int x = 0) {
        flags |= Qt::TextWordWrap;
        painter.setFont(font);
        const int h = painter.boundingRect(QRect(x, y, width - x, 1000), flags, s).height();
        painter.drawText(QRect(x, y, width - x, h), flags, s);
        y += h + 2;
    }
    void rule() {
        painter.drawLine(0, y + 6, width, y + 6);
        y += 14;
    }
};
using Section = std::function<void(Roll &)>; // un papel: el ticket, el comprobante, un vale...

// Dibuja [section] y devuelve el alto que ocupó, en px de 96 dpi. El cabezal imprime 72 mm en papel de 80 y 48 en el de 58.
int drawSection(QPainter &painter, int resolution, const Section &section, int paper) {
    const int printable = paper - (paper <= 58 ? 10 : 8);
    painter.save();
    const qreal k = resolution / 96.0;
    painter.scale(k, k);
    painter.translate((paper - printable) / 2.0 / 25.4 * 96, 0);
    Roll roll{painter, int(printable / 25.4 * 96)};
    section(roll);
    painter.restore();
    return roll.y;
}

// Una hoja por sección, del ancho del rollo y del largo de lo que lleva: así un ticket largo no pierde el total.
bool paintRoll(QPrinter &printer, const QVector<Section> &sections, int paper = paperWidth()) {
    int height = 0;
    for (const Section &section : sections) { // se mide en un PDF en memoria: mismas letras que al imprimir
        QBuffer buffer;
        buffer.open(QIODevice::WriteOnly);
        QPdfWriter pdf(&buffer);
        pdf.setResolution(printer.resolution());
        QPainter painter(&pdf);
        height = qMax(height, drawSection(painter, pdf.resolution(), section, paper));
    }
    // Nunca más ancha que larga: algunos controladores la girarían.
    const QSizeF size(paper, qMax<qreal>(paper, (height + 10) / 96.0 * 25.4));
    printer.setFullPage(true); // los márgenes ya van en drawSection
    printer.setPageSize(QPageSize(size, QPageSize::Millimeter, QString(), QPageSize::ExactMatch));
    QPainter painter;
    if (!painter.begin(&printer)) return false;
    for (int i = 0; i < sections.size(); ++i) {
        if (i > 0) printer.newPage();
        drawSection(painter, printer.resolution(), sections[i], paper);
    }
    return painter.end();
}

// Directo a la impresora elegida en Configuración; sin elegir, o si no está disponible, con vista previa.
void printRoll(QVector<Section> sections, QWidget *parentWidget) {
    const QString name = QSettings().value("ticket/printer").toString();
    if (!name.isEmpty()) {
        if (!QPrinterInfo::printerInfo(name).isNull()) {
            QPrinter printer(QPrinter::HighResolution);
            printer.setPrinterName(name);
            // Un trabajo por papel: cada uno sale de su largo y la impresora corta entre ellos.
            while (!sections.isEmpty() && paintRoll(printer, {sections.first()})) sections.removeFirst();
        }
        if (sections.isEmpty()) return;
        QMessageBox::warning(parentWidget, QObject::tr("Impresora"),
                             QObject::tr("No se pudo imprimir en \"%1\". Revisa que esté conectada, o elige otra en la vista previa.").arg(name));
    }
    QPrinter printer(QPrinter::HighResolution);
    int width = paperWidth();
    showPrintDialog(printer, QObject::tr("Imprimir"), "ticket", &width, [&](QPrinter &p) { return paintRoll(p, sections, width); }, parentWidget);
}

void drawTicket(Roll &roll, const Sale &sale, const StoreConfig &config) {
    const QFont title = mono(16, true), normal = mono(12), small = mono(11);

    // Logo en blanco y negro (si hay): arriba, en una caja de 160×70 (a 200 px de ancho uno cuadrado llenaba medio ticket).
    const QImage bw = TicketPrinter::logo(config.logoPath);
    if (!bw.isNull() && config.logoCorner) { // en la esquina: chico, con el nombre a su lado
        const QSize s = bw.size().scaled(40, 40, Qt::KeepAspectRatio);
        const int top = roll.y;
        roll.painter.drawImage(QRect(4, top, s.width(), s.height()), dithered(bw, s));
        roll.text(title, config.storeName, Qt::AlignLeft, s.width() + 10);
        roll.y = qMax(roll.y, top + s.height() + 4);
    } else {
        if (!bw.isNull()) {
            const QSize s = bw.size().scaled(qMin(roll.width - 20, 160), 70, Qt::KeepAspectRatio);
            roll.painter.drawImage(QRect((roll.width - s.width()) / 2, roll.y, s.width(), s.height()), dithered(bw, s));
            roll.y += s.height() + 10;
        }
        roll.text(title, config.storeName);
    }

    if (!config.contactInfo.isEmpty()) roll.text(small, config.contactInfo);
    if (sale.reprint) roll.text(normal, QObject::tr("REIMPRESIÓN"));
    // El número de una venta sin conexión no es el definitivo: impreso, llevaría a otra venta en una devolución.
    if (sale.pending) roll.text(small, QObject::tr("Venta sin conexión: número pendiente"));
    else if (sale.id > 0) roll.text(normal, QObject::tr("Venta #%1").arg(sale.id));
    roll.text(small, sale.timestamp.toString("dd/MM/yyyy HH:mm"));
    roll.text(small, QObject::tr("Vendedor: %1").arg(sale.sellerName));
    if (!sale.customerName.isEmpty()) {
        roll.text(small, QObject::tr("Cliente: %1").arg(customerLine(sale)));
        if (!sale.customerRfc.isEmpty()) roll.text(small, QObject::tr("RFC: %1").arg(sale.customerRfc));
    }
    roll.rule();

    for (const auto &item : sale.items) {
        roll.text(normal, item.title, Qt::AlignLeft);
        const QString qtyStr = item.byWeight ? QString::number(item.quantity / 1000, 'f', 3) + QObject::tr(" kg")
                               : item.quantity == qRound(item.quantity) ? QString::number(item.quantity, 'f', 0)
                                                                        : QString::number(item.quantity, 'f', 3);
        const QString priceStr = item.byWeight ? QString::number(item.unitPrice * 1000, 'f', 2) + "/kg"
                                               : QString::number(item.unitPrice, 'f', 2);
        roll.text(normal, QObject::tr("  %1 x $%2 = $%3")
                              .arg(qtyStr, priceStr)
                              .arg(item.quantity * item.unitPrice, 0, 'f', 2), Qt::AlignLeft); // sin descuento: va abajo en "Descuento"
    }
    roll.rule();

    if (sale.totalDiscount > 0) roll.text(normal, QObject::tr("Descuento: -$%1").arg(sale.totalDiscount, 0, 'f', 2), Qt::AlignRight);
    roll.text(title, QObject::tr("TOTAL: $%1").arg(sale.total(), 0, 'f', 2), Qt::AlignRight);
    const auto right = [&](const QString &s) { roll.text(small, s, Qt::AlignRight); };
    if (!sale.voucherCode.isEmpty()) right(QObject::tr("Vale aplicado: %1").arg(sale.voucherCode));
    const double cashPart = sale.total() - sale.cardAmount - sale.valeAmount - sale.transferAmount;
    if (sale.paymentMethod == "mixto") {
        for (const auto &[text, amount] : {std::pair{QObject::tr("Efectivo: $%1"), cashPart}, {QObject::tr("Tarjeta: $%1"), sale.cardAmount},
                                           {QObject::tr("Transferencia: $%1"), sale.transferAmount}, {QObject::tr("Vales: $%1"), sale.valeAmount}})
            if (amount >= 0.005) right(text.arg(amount, 0, 'f', 2));
    } else if (sale.paymentMethod == "vales") {
        right(QObject::tr("Vales: $%1").arg(sale.valeAmount, 0, 'f', 2));
        if (sale.total() - sale.valeAmount >= 0.005) right(QObject::tr("Efectivo: $%1").arg(sale.total() - sale.valeAmount, 0, 'f', 2));
    } else {
        right(sale.paymentMethod == "tarjeta"         ? QObject::tr("Pagado con tarjeta")
              : sale.paymentMethod == "transferencia" ? QObject::tr("Pagado por transferencia")
                                                      : QObject::tr("Pagado en efectivo"));
    }
    if (sale.cashReceived - cashPart >= 0.005) {
        right(QObject::tr("Recibido: $%1").arg(sale.cashReceived, 0, 'f', 2));
        right(QObject::tr("Cambio: $%1").arg(sale.cashReceived - cashPart, 0, 'f', 2));
    }
    roll.y += 6;
    if (!sale.storeDescription.isEmpty()) roll.text(small, sale.storeDescription);
}

// Comprobante del vendedor en pagos con tarjeta: solo lo necesario para cuadrar con el voucher de la terminal.
void drawCardReceipt(Roll &roll, const Sale &sale, const StoreConfig &config) {
    const QFont bold = mono(14, true), small = mono(11);
    roll.text(bold, config.storeName);
    roll.text(small, QObject::tr("COMPROBANTE DE PAGO CON TARJETA"));
    roll.text(small, QObject::tr("(copia del vendedor)"));
    if (sale.reprint) roll.text(small, QObject::tr("REIMPRESIÓN"));
    roll.text(small, sale.timestamp.toString("dd/MM/yyyy HH:mm") + (sale.id > 0 && !sale.pending ? QObject::tr("  Venta #%1").arg(sale.id) : QString()));
    roll.text(small, QObject::tr("Vendedor: ") + sale.sellerName);
    if (!sale.customerName.isEmpty()) roll.text(small, QObject::tr("Cliente: ") + customerLine(sale));
    roll.y += 4;
    roll.text(bold, QObject::tr("PAGADO CON TARJETA: $%1").arg(sale.cardAmount, 0, 'f', 2));
    if (sale.paymentMethod == "mixto")
        roll.text(small, QObject::tr("Total de la venta $%1 (otros medios $%2)").arg(sale.total(), 0, 'f', 2).arg(sale.total() - sale.cardAmount, 0, 'f', 2));
}

// Pedido o cotización: como el ticket, pero sin pago; los requerimientos de lo personalizado van debajo de su línea.
void drawOrder(Roll &roll, const Order &order, const StoreConfig &config) {
    const QFont title = mono(16, true), normal = mono(12), small = mono(11);
    const auto text = [&](const QFont &font, const QString &s, int flags = Qt::AlignHCenter) { roll.text(font, s, flags); };
    text(title, config.storeName);
    if (!config.contactInfo.isEmpty()) text(small, config.contactInfo);
    roll.y += 4;
    text(title, order.isQuote() ? QObject::tr("COTIZACIÓN") : QObject::tr("PEDIDO"));
    text(small, QObject::tr("Folio %1 · %2").arg(order.id).arg(order.createdAt.toString("dd/MM/yyyy HH:mm")));
    text(small, QObject::tr("Cliente: %1").arg(order.customerName));
    if (!order.customerPhone.isEmpty()) text(small, QObject::tr("Teléfono: %1").arg(order.customerPhone));
    text(small, QObject::tr("Atendió: %1").arg(order.sellerName));
    roll.rule();
    double discount = 0;
    for (const OrderItem &it : order.items) {
        discount += it.discount;
        text(normal, it.title, Qt::AlignLeft);
        if (!it.details.isEmpty()) text(small, "  " + it.details, Qt::AlignLeft);
        const QString qty = it.byWeight ? QString::number(it.quantity / 1000, 'f', 3) + QObject::tr(" kg")
                            : it.quantity == qRound(it.quantity) ? QString::number(it.quantity, 'f', 0)
                                                                 : QString::number(it.quantity, 'f', 3);
        text(normal, it.pricePending() ? QObject::tr("  %1 x precio por acordar").arg(qty)
                                       : QObject::tr("  %1 x $%2 = $%3").arg(qty, it.byWeight ? QString::number(it.unitPrice * 1000, 'f', 2) + "/kg"
                                                                                              : QString::number(it.unitPrice, 'f', 2))
                                             .arg(it.quantity * it.unitPrice, 0, 'f', 2),
             Qt::AlignLeft);
    }
    roll.rule();
    if (discount > 0) text(normal, QObject::tr("Descuento: -$%1").arg(discount, 0, 'f', 2), Qt::AlignRight);
    text(title, (order.isQuote() ? QObject::tr("TOTAL ESTIMADO: $%1") : QObject::tr("TOTAL: $%1")).arg(order.total(), 0, 'f', 2), Qt::AlignRight);
    roll.y += 6;
    text(small, order.isQuote() ? QObject::tr("Cotización: hay precios por acordar; el total puede cambiar. No es un comprobante de pago.")
                                : QObject::tr("Pedido pendiente de pago. No es un comprobante de pago."));
}

} // namespace

namespace TicketPrinter {

void printOrder(const Order &order, const StoreConfig &config, QWidget *parentWidget) {
    printRoll({[&](Roll &roll) { drawOrder(roll, order, config); }}, parentWidget);
}

static QVector<Section> saleSections(const Sale &sale, const StoreConfig &config) {
    QVector<Section> sections{[&](Roll &roll) { drawTicket(roll, sale, config); }};
    // Tarjeta o mixto: papel aparte; el cliente se lleva el ticket, el vendedor solo el total pagado.
    if (sale.cardAmount > 0) sections << [&](Roll &roll) { drawCardReceipt(roll, sale, config); };
    return sections;
}

void printSaleTicket(const Sale &sale, const StoreConfig &config, QWidget *parentWidget) {
    printRoll(saleSections(sale, config), parentWidget);
}

bool openDrawer() {
    // ESC p: pulso a las dos salidas del conector (pines 2 y 5), porque cada cajón usa una. Va crudo, sin controlador.
    static const QByteArray pulse = QByteArray::fromHex("1b700019fa" "1b700119fa");
    const QString name = QSettings().value("ticket/printer").toString();
    if (name.isEmpty()) return false;
#ifdef Q_OS_WIN
    HANDLE printer = nullptr;
    std::wstring wname = name.toStdWString();
    if (!OpenPrinterW(wname.data(), &printer, nullptr)) return false;
    wchar_t doc[] = L"OpenPOS", raw[] = L"RAW";
    DOC_INFO_1W info{doc, nullptr, raw};
    bool ok = false;
    if (StartDocPrinterW(printer, 1, reinterpret_cast<LPBYTE>(&info))) {
        DWORD written = 0;
        ok = WritePrinter(printer, const_cast<char *>(pulse.constData()), DWORD(pulse.size()), &written) && written == DWORD(pulse.size());
        ok = EndDocPrinter(printer) && ok;
    }
    ClosePrinter(printer);
    return ok;
#else
    QProcess lp;
    lp.start("lp", {"-d", name, "-o", "raw"});
    lp.write(pulse);
    lp.closeWriteChannel();
    return lp.waitForFinished(5000) && lp.exitStatus() == QProcess::NormalExit && lp.exitCode() == 0;
#endif
}

bool paintSaleTicket(QPrinter &printer, const Sale &sale, const StoreConfig &config) {
    return paintRoll(printer, saleSections(sale, config));
}

QImage previewSaleTicket(const Sale &sale, const StoreConfig &config) {
    constexpr int Dpi = 203;
    const auto section = [&](Roll &roll) { drawTicket(roll, sale, config); };
    QImage img(1, 1, QImage::Format_RGB32); // primero solo para medir el alto
    {
        QPainter painter(&img);
        const int height = drawSection(painter, Dpi, section, paperWidth());
        painter.end();
        img = QImage(qRound(paperWidth() / 25.4 * Dpi), (height + 10) * Dpi / 96, QImage::Format_RGB32);
    }
    img.fill(Qt::white);
    QPainter painter(&img);
    drawSection(painter, Dpi, section, paperWidth());
    return img;
}

QImage tableCard(const DiningTable &table, const QString &url, const StoreConfig &config) {
    // Se dibuja en una imagen con medidas fijas (A6 = 105 x 148 mm, 1 unidad = 0.1 mm a 300 ppp): el texto mide lo mismo
    // en la vista previa y en cualquier impresora, y nunca se encima con los códigos.
    constexpr int W = 1240, H = 1748, Margin = 70;
    QImage img(W, H, QImage::Format_RGB32);
    img.fill(Qt::white);
    img.setDotsPerMeterX(11811); // 300 ppp
    img.setDotsPerMeterY(11811);
    QPainter painter(&img);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::black);
    QFont big("Sans"), bold("Sans"), normal("Sans");
    big.setPixelSize(70);
    big.setBold(true);
    bold.setPixelSize(48);
    bold.setBold(true);
    normal.setPixelSize(40);
    int y = Margin;
    auto text = [&](const QFont &font, const QString &s, const QRect &box) { // devuelve la altura que ocupó
        painter.setFont(font);
        const QRect r = painter.boundingRect(box, Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, s);
        painter.drawText(box.adjusted(0, 0, 0, r.height() - box.height()), Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, s);
        return r.height();
    };
    y += text(big, config.storeName, QRect(Margin, y, W - 2 * Margin, 400)) + 10;
    y += text(big, table.name, QRect(Margin, y, W - 2 * Margin, 400)) + 60;

    // Dos columnas: título arriba, código, y su dato debajo, cada una centrada sobre su propio QR.
    const int gap = 60, col = (W - 2 * Margin - gap) / 2, side = col - 20;
    const QRect left(Margin, y, col, 400), right(Margin + col + gap, y, col, 400);
    const int titles = qMax(text(bold, QObject::tr("1. Conéctate al wifi"), left), text(bold, QObject::tr("2. Abre el menú"), right));
    y += titles + 30;
    painter.drawImage(QRect(left.x() + (col - side) / 2, y, side, side), BarcodeGenerator::qrCode(wifiQr(config.wifiSsid, config.wifiPassword)));
    painter.drawImage(QRect(right.x() + (col - side) / 2, y, side, side), BarcodeGenerator::qrCode(url));
    y += side + 30;
    const int below = qMax(text(normal, QObject::tr("Red: %1\nContraseña: %2").arg(config.wifiSsid, config.wifiPassword), QRect(left.x(), y, col, 400)),
                           text(normal, QObject::tr("Escanéalo ya conectado"), QRect(right.x(), y, col, 400)));
    y += below + 70;
    text(normal, QObject::tr("Pide desde tu teléfono; tu mesero lo confirma contigo."), QRect(Margin, y, W - 2 * Margin, 400));
    return img;
}

void printTableCards(const QVector<DiningTable> &tables, const QStringList &urls, const StoreConfig &config, QWidget *parentWidget) {
    QPrinter printer(QPrinter::HighResolution);
    printer.setPageSize(QPageSize(QPageSize::A6));
    printer.setFullPage(true); // la tarjeta ya trae sus márgenes
    showPrintDialog(printer, QObject::tr("Imprimir"), "tarjetas", nullptr, [&](QPrinter &p) {
        QPainter painter;
        if (!painter.begin(&p)) return false;
        for (int i = 0; i < tables.size(); ++i) {
            if (i > 0) p.newPage();
            const QImage card = tableCard(tables[i], urls[i], config);
            QRect page = p.paperRect(QPrinter::DevicePixel).toRect();
            painter.drawImage(QRect(page.topLeft(), card.size().scaled(page.size(), Qt::KeepAspectRatio)), card);
        }
        return painter.end();
    }, parentWidget);
}

void printVouchers(const QVector<Voucher> &vouchers, const StoreConfig &config, QWidget *parentWidget) {
    QVector<Section> sections;
    for (const Voucher &v : vouchers)
        sections << [&](Roll &roll) {
            const QFont small = mono(11);
            roll.text(mono(16, true), config.storeName);
            roll.text(small, QObject::tr("VALE DE DESPENSA"));
            roll.text(mono(26, true), v.percent ? QObject::tr("%1 % de descuento").arg(v.value, 0, 'g', 4) : QObject::tr("$%1").arg(v.value, 0, 'f', 2));
            roll.text(small, v.stackable ? QObject::tr("Acumulable con otras ofertas") : QObject::tr("Solo en productos sin oferta"));
            roll.text(small, QObject::tr("Un solo uso. No da cambio."));
            roll.y += 6;
            // Un px de la imagen = un punto de la térmica (203 dpi): reescalado, las barras se deforman y el lector falla.
            constexpr int barHeight = 100;
            QImage code;
            for (int bar = 3; bar > 0; --bar) { // las barras más gruesas que quepan
                code = BarcodeGenerator::generateCode39(v.code, barHeight, 2, bar);
                if (code.width() * 96 <= roll.width * 203) break;
            }
            const QImage bars = code.copy(0, 0, code.width(), barHeight + 10); // sin su texto: a esta escala no se lee
            const QSizeF size = QSizeF(bars.size()) * 96 / 203;
            roll.painter.drawImage(QRectF(QPointF((roll.width - size.width()) / 2, roll.y), size), bars);
            roll.y += qRound(size.height()) + 4;
            roll.text(mono(12), v.code);
        };
    printRoll(sections, parentWidget);
}

// Buscar la impresora tarda ~1 s (lo pregunta al sistema): se busca una vez y se reusa, así el teléfono no espera en cada comanda.
// shortcut: si cambian la impresora predeterminada con el POS abierto, se nota al volver a iniciar sesión.
static QPrinter &kitchenPrinter() {
    static QPrinter printer(QPrinter::HighResolution);
    return printer;
}
void prepareKitchenPrinter() { kitchenPrinter(); }

QImage logo(const QString &path) {
    const QImage img(path);
    if (img.isNull()) return {};
    // A grises directo se pierde el alfa y lo transparente (casi siempre negro con alfa 0) sale negro: primero sobre blanco.
    QImage paper(img.size(), QImage::Format_RGB32);
    paper.fill(Qt::white);
    QPainter(&paper).drawImage(0, 0, img);
    return paper.convertToFormat(QImage::Format_Grayscale8);
}

bool printKitchenOrder(const DiningTable &table, const QVector<TableItem> &items) {
    if (!kitchenPrinter().isValid()) return false; // no hay impresora instalada
    return paintRoll(kitchenPrinter(), {[&](Roll &roll) {
        const QFont big = mono(18, true), normal = mono(13);
        roll.text(big, QObject::tr("%1 · %2 comensales").arg(table.name).arg(table.guests));
        roll.text(normal, QObject::tr("Mesero: %1   %2").arg(table.waiterName, QDateTime::currentDateTime().toString("HH:mm")));
        roll.rule();
        if (items.isEmpty()) roll.text(big, QObject::tr("MESA ABIERTA: preparar servicio"));
        for (const TableItem &it : items) {
            roll.text(big, QString("%1  %2").arg(it.quantity, 0, 'g', 6).arg(it.title), Qt::AlignLeft);
            if (!it.note.isEmpty()) roll.text(normal, "   -> " + it.note, Qt::AlignLeft);
        }
    }});
}

} // namespace TicketPrinter
