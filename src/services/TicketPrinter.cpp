#include "include/TicketPrinter.h"
#include "../models/StoredText.h"
#include <QPrinter>
#include <QPainter>
#include <QImage>
#include <QFont>
#include <QPageSize>
#include "include/BarcodeGenerator.h"
#include "../ui/include/PrintDialog.h"
#include "../models/Product.h"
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
    return sale.customerNumber.isEmpty() ? sale.customerName : QObject::tr("ticket_no").arg(sale.customerName, sale.customerNumber);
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
// El de otra impresora (bar/paper, kitchen/paper); sin elegir, el del ticket.
int paperWidth(const QString &key) {
    const int mm = QSettings().value(key).toInt();
    return mm < TicketPrinter::MinPaper || mm > TicketPrinter::MaxPaper ? paperWidth() : mm;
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
        QMessageBox::warning(parentWidget, QObject::tr("common_printer"),
                             QObject::tr("ticket_could_not_print_check_connected").arg(name));
    }
    QPrinter printer(QPrinter::HighResolution);
    int width = paperWidth();
    showPrintDialog(printer, QObject::tr("common_print"), "ticket", &width, [&](QPrinter &p) { return paintRoll(p, sections, width); }, parentWidget);
}

// Lo pagado por medios que no son efectivo: texto con %1 para el monto, y el monto.
QVector<std::pair<QString, double>> otherPayments(const Sale &sale) {
    QVector<std::pair<QString, double>> result;
    if (sale.cardAmount >= 0.005) result.append({QObject::tr("ticket_card"), sale.cardAmount});
    const double transfer = sale.paymentMethod == "transferencia" ? sale.total() : sale.transferAmount; // las ventas viejas no lo guardaban
    if (transfer >= 0.005) result.append({QObject::tr("ticket_transfer"), transfer});
    if (sale.valeAmount >= 0.005) result.append({QObject::tr("ticket_vouchers"), sale.valeAmount});
    return result;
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
    if (sale.cancelledAt.isValid()) {
        roll.text(title, QObject::tr("ticket_receipt_canceled"));
        roll.text(small, QObject::tr("ticket_canceled").arg(sale.cancelledAt.toString("dd/MM/yyyy HH:mm"), sale.cancelledBy));
    }
    if (sale.reprint) roll.text(normal, QObject::tr("ticket_reprint"));
    // El número de una venta sin conexión no es el definitivo: impreso, llevaría a otra venta en una devolución.
    if (sale.pending) roll.text(small, QObject::tr("ticket_offline_sale_number_pending"));
    else if (sale.id > 0) roll.text(normal, QObject::tr("returns_notice_sale").arg(sale.id));
    roll.text(small, sale.timestamp.toString("dd/MM/yyyy HH:mm"));
    roll.text(small, QObject::tr("ticket_cashier_value").arg(sale.sellerName));
    if (!sale.customerName.isEmpty()) {
        roll.text(small, QObject::tr("ticket_customer_value").arg(customerLine(sale)));
        if (!sale.customerRfc.isEmpty()) roll.text(small, QObject::tr("ticket_tax_id").arg(sale.customerRfc));
    }
    roll.rule();

    for (const auto &item : sale.items) {
        roll.text(normal, item.title, Qt::AlignLeft);
        const QString qtyStr = item.byWeight ? QString::number(item.quantity / 1000, 'f', 3) + QObject::tr("common_kg")
                               : item.quantity == qRound(item.quantity) ? QString::number(item.quantity, 'f', 0)
                                                                        : QString::number(item.quantity, 'f', 3);
        const QString priceStr = item.byWeight ? QString::number(item.unitPrice * 1000, 'f', 2) + "/kg"
                                               : QString::number(item.unitPrice, 'f', 2);
        roll.text(normal, QObject::tr("ticket_item_line")
                              .arg(qtyStr, priceStr)
                              .arg(item.quantity * item.unitPrice, 0, 'f', 2), Qt::AlignLeft); // sin descuento: va abajo en "Descuento"
    }
    roll.rule();

    if (sale.totalDiscount > 0) roll.text(normal, QObject::tr("ticket_discount").arg(sale.totalDiscount, 0, 'f', 2), Qt::AlignRight);
    if (sale.cancelledAt.isValid()) {
        roll.text(normal, QObject::tr("ticket_original_total").arg(sale.total(), 0, 'f', 2), Qt::AlignRight);
        roll.text(normal, QObject::tr("ticket_refunded").arg(sale.refunded, 0, 'f', 2), Qt::AlignRight);
        roll.text(title, QObject::tr("ticket_total").arg(qMax(0.0, sale.total() - sale.refunded), 0, 'f', 2), Qt::AlignRight);
    } else {
        roll.text(title, QObject::tr("ticket_total").arg(sale.total(), 0, 'f', 2), Qt::AlignRight);
    }
    const auto right = [&](const QString &s) { roll.text(small, s, Qt::AlignRight); };
    if (!sale.voucherCode.isEmpty()) right(QObject::tr("ticket_voucher_applied").arg(sale.voucherCode));
    const double cashPart = sale.total() - sale.cardAmount - sale.valeAmount - sale.transferAmount;
    roll.text(mono(12, true), QObject::tr("ticket_payment_method").arg(sale.paymentMethod == "mixto"           ? QObject::tr("common_mixed")
                                                                    : sale.paymentMethod == "tarjeta"       ? QObject::tr("common_card")
                                                                    : sale.paymentMethod == "transferencia" ? QObject::tr("settings_transfer")
                                                                    : sale.paymentMethod == "vales"         ? QObject::tr("common_vouchers")
                                                                                                            : QObject::tr("common_cash_method")), Qt::AlignRight);
    if (sale.paymentMethod == "mixto" || sale.paymentMethod == "vales") { // cuánto con cada medio
        for (const auto &[text, amount] : otherPayments(sale)) right(text.arg(amount, 0, 'f', 2));
        if (cashPart >= 0.005) right(QObject::tr("ticket_cash").arg(cashPart, 0, 'f', 2));
    }
    if (sale.cashReceived - cashPart >= 0.005) {
        right(QObject::tr("ticket_received").arg(sale.cashReceived, 0, 'f', 2));
        right(QObject::tr("ticket_change").arg(sale.cashReceived - cashPart, 0, 'f', 2));
    }
    roll.y += 6;
    if (!sale.storeDescription.isEmpty()) roll.text(small, sale.storeDescription);
}

// Comprobante para el negocio: solo lo necesario para cuadrar con la terminal, el banco o los vales; sin productos.
void drawPaymentCopy(Roll &roll, const Sale &sale, const StoreConfig &config) {
    const QFont bold = mono(14, true), small = mono(11);
    roll.text(bold, config.storeName);
    roll.text(small, QObject::tr("ticket_proof_payment"));
    roll.text(small, QObject::tr("ticket_business_copy"));
    if (sale.reprint) roll.text(small, QObject::tr("ticket_reprint"));
    roll.text(small, sale.timestamp.toString("dd/MM/yyyy HH:mm") + (sale.id > 0 && !sale.pending ? QObject::tr("ticket_sale").arg(sale.id) : QString()));
    roll.text(small, QObject::tr("ticket_cashier") + sale.sellerName);
    if (!sale.customerName.isEmpty()) roll.text(small, QObject::tr("ticket_customer") + customerLine(sale));
    roll.y += 4;
    double other = 0;
    for (const auto &[text, amount] : otherPayments(sale)) {
        roll.text(bold, text.arg(amount, 0, 'f', 2));
        other += amount;
    }
    if (!sale.cardReference.isEmpty()) roll.text(small, QObject::tr("ticket_card_reference").arg(sale.cardReference));
    if (sale.total() - other >= 0.005) roll.text(small, QObject::tr("ticket_cash").arg(sale.total() - other, 0, 'f', 2));
    roll.text(small, QObject::tr("ticket_sale_total").arg(sale.total(), 0, 'f', 2));
}

// Pedido o cotización: como el ticket, pero sin pago; los requerimientos de lo personalizado van debajo de su línea.
void drawOrder(Roll &roll, const Order &order, const StoreConfig &config) {
    const QFont title = mono(16, true), normal = mono(12), small = mono(11);
    const auto text = [&](const QFont &font, const QString &s, int flags = Qt::AlignHCenter) { roll.text(font, s, flags); };
    text(title, config.storeName);
    if (!config.contactInfo.isEmpty()) text(small, config.contactInfo);
    roll.y += 4;
    text(title, order.isQuote() ? QObject::tr("ticket_quote") : QObject::tr("ticket_order"));
    text(small, QObject::tr("common_no_value").arg(order.id).arg(order.createdAt.toString("dd/MM/yyyy HH:mm")));
    text(small, QObject::tr("ticket_customer_value").arg(order.customerName));
    if (!order.customerPhone.isEmpty()) text(small, QObject::tr("ticket_phone").arg(order.customerPhone));
    text(small, QObject::tr("ticket_served").arg(order.sellerName));
    roll.rule();
    double discount = 0;
    for (const OrderItem &it : order.items) {
        discount += it.discount;
        text(normal, it.title, Qt::AlignLeft);
        if (!it.details.isEmpty()) text(small, "  " + it.details, Qt::AlignLeft);
        const QString qty = it.byWeight ? QString::number(it.quantity / 1000, 'f', 3) + QObject::tr("common_kg")
                            : it.quantity == qRound(it.quantity) ? QString::number(it.quantity, 'f', 0)
                                                                 : QString::number(it.quantity, 'f', 3);
        text(normal, it.pricePending() ? QObject::tr("ticket_item_line_price_agreed").arg(qty)
                                       : QObject::tr("ticket_item_line").arg(qty, it.byWeight ? QString::number(it.unitPrice * 1000, 'f', 2) + "/kg"
                                                                                              : QString::number(it.unitPrice, 'f', 2))
                                             .arg(it.quantity * it.unitPrice, 0, 'f', 2),
             Qt::AlignLeft);
    }
    roll.rule();
    if (discount > 0) text(normal, QObject::tr("ticket_discount").arg(discount, 0, 'f', 2), Qt::AlignRight);
    text(title, (order.isQuote() ? QObject::tr("ticket_estimated_total") : QObject::tr("ticket_total")).arg(order.total(), 0, 'f', 2), Qt::AlignRight);
    roll.y += 6;
    text(small, order.isQuote() ? QObject::tr("ticket_quote_some_prices_still_agreed")
                                : QObject::tr("ticket_order_awaiting_payment_not_payment"));
}

void drawStockEntries(Roll &roll, const QVector<StockEntry> &entries, const StoreConfig &config) {
    const QFont title = mono(16, true), normal = mono(12), small = mono(11);
    const StockEntry &first = entries.first();
    roll.text(title, config.storeName);
    roll.y += 4;
    roll.text(title, first.quantity < 0 ? QObject::tr("ticket_stock_out") : QObject::tr("ticket_stock"));
    roll.text(small, QObject::tr("common_no_value").arg(first.folio).arg(first.timestamp.toString("dd/MM/yyyy HH:mm")));
    roll.text(small, QObject::tr("ticket_recorded").arg(first.userName));
    if (!first.reason.isEmpty()) roll.text(small, QObject::tr("ticket_reason").arg(StoredText::showReason(first.reason)));
    roll.rule();
    for (const StockEntry &e : entries) {
        roll.text(normal, e.productTitle, Qt::AlignLeft);
        roll.text(normal, Product::quantityText(qAbs(e.quantity), e.byWeight), Qt::AlignRight);
    }
    roll.rule();
}

} // namespace

namespace TicketPrinter {

void printStockEntries(const QVector<StockEntry> &entries, const StoreConfig &config, QWidget *parentWidget) {
    printRoll({[&](Roll &roll) { drawStockEntries(roll, entries, config); }}, parentWidget);
}

void printOrder(const Order &order, const StoreConfig &config, QWidget *parentWidget) {
    printRoll({[&](Roll &roll) { drawOrder(roll, order, config); }}, parentWidget);
}

static QVector<Section> saleSections(const Sale &sale, const StoreConfig &config) {
    QVector<Section> sections{[&](Roll &roll) { drawTicket(roll, sale, config); }};
    // Papel aparte para el negocio, si así está en Configuración → Pagos. Cancelado no: ese papel diría que está pagado.
    if (config.paymentCopy && !otherPayments(sale).isEmpty() && !sale.cancelledAt.isValid())
        sections << [&](Roll &roll) { drawPaymentCopy(roll, sale, config); };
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
    const int titles = qMax(text(bold, QObject::tr("ticket_1_connect_wifi"), left), text(bold, QObject::tr("ticket_2_open_menu"), right));
    y += titles + 30;
    painter.drawImage(QRect(left.x() + (col - side) / 2, y, side, side), BarcodeGenerator::qrCode(wifiQr(config.wifiSsid, config.wifiPassword)));
    painter.drawImage(QRect(right.x() + (col - side) / 2, y, side, side), BarcodeGenerator::qrCode(url));
    y += side + 30;
    const int below = qMax(text(normal, QObject::tr("ticket_network_password").arg(config.wifiSsid, config.wifiPassword), QRect(left.x(), y, col, 400)),
                           text(normal, QObject::tr("ticket_scan_once_connected"), QRect(right.x(), y, col, 400)));
    y += below + 70;
    text(normal, config.restaurant ? QObject::tr("ticket_order_phone_waiter_confirms") : QObject::tr("ticket_order_at_counter"), QRect(Margin, y, W - 2 * Margin, 400));
    return img;
}

void printTableCards(const QVector<DiningTable> &tables, const QStringList &urls, const StoreConfig &config, QWidget *parentWidget) {
    QPrinter printer(QPrinter::HighResolution);
    printer.setPageSize(QPageSize(QPageSize::A6));
    printer.setFullPage(true); // la tarjeta ya trae sus márgenes
    showPrintDialog(printer, QObject::tr("common_print"), "tarjetas", nullptr, [&](QPrinter &p) {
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
            roll.text(small, QObject::tr("ticket_grocery_voucher"));
            roll.text(mono(26, true), v.percent ? QObject::tr("ticket_off").arg(v.value, 0, 'g', 4) : QObject::tr("ticket_amount").arg(v.value, 0, 'f', 2));
            roll.text(small, v.stackable ? QObject::tr("ticket_stackable_other_offers") : QObject::tr("ticket_items_without_offer"));
            roll.text(small, QObject::tr("ticket_single_use_no_change_given"));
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
// shortcut: si cambian la predeterminada del sistema con el POS abierto, se nota al volver a iniciar sesión.
static QPrinter &kitchenPrinter() {
    static QPrinter printer(QPrinter::HighResolution);
    return printer;
}
// Pone la elegida en Configuración (kitchen/printer); sin elegir, la predeterminada. false si no está disponible.
static bool useKitchenPrinter() {
    QPrinter &printer = kitchenPrinter();
    static const QString systemDefault = printer.printerName();
    const QString chosen = QSettings().value("kitchen/printer").toString(), name = chosen.isEmpty() ? systemDefault : chosen;
    if (printer.printerName() != name) printer.setPrinterName(name); // si ya no existe, Qt pone otra: se compara abajo
    return printer.isValid() && printer.printerName() == name;
}
void prepareKitchenPrinter() { useKitchenPrinter(); }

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
    if (!useKitchenPrinter()) return false;
    return paintRoll(kitchenPrinter(), {[&](Roll &roll) {
        const QFont big = mono(18, true), normal = mono(13);
        roll.text(big, QObject::tr("ticket_guests").arg(table.name).arg(table.guests));
        roll.text(normal, QObject::tr("ticket_waiter").arg(table.waiterName, QDateTime::currentDateTime().toString("HH:mm")));
        roll.rule();
        if (items.isEmpty()) roll.text(big, QObject::tr("ticket_table_open_prepare_service"));
        for (const TableItem &it : items) {
            roll.text(big, QString("%1  %2").arg(it.quantity, 0, 'g', 6).arg(it.title), Qt::AlignLeft);
            if (!it.note.isEmpty()) roll.text(normal, "   -> " + it.note, Qt::AlignLeft);
        }
    }}, paperWidth("kitchen/paper"));
}

static QVector<SaleItem> toPrepare(const Sale &sale, const QStringList &categories) {
    QVector<SaleItem> items;
    for (const SaleItem &it : sale.items) if (categories.contains(it.category)) items << it;
    return items;
}

bool printBarOrder(const Sale &sale, const QStringList &categories, QWidget *parentWidget) {
    if (toPrepare(sale, categories).isEmpty()) return true; // antes de buscar la impresora, que tarda
    QString name = QSettings().value("bar/printer").toString();
    if (name.isEmpty()) name = QSettings().value("ticket/printer").toString();
    QPrinter printer(QPrinter::HighResolution);
    if (name.isEmpty()) {
        int width = paperWidth();
        showPrintDialog(printer, QObject::tr("settings_bar_order"), "bar", &width,
                        [&](QPrinter &p) { return paintBarOrder(p, sale, categories, width); }, parentWidget);
        return true; // cerrarla sin imprimir es decisión del cajero, no una falla
    }
    if (QPrinterInfo::printerInfo(name).isNull()) return false;
    printer.setPrinterName(name);
    return printer.isValid() && paintBarOrder(printer, sale, categories);
}

bool paintBarOrder(QPrinter &printer, const Sale &sale, const QStringList &categories, int paper) {
    const QVector<SaleItem> items = toPrepare(sale, categories);
    if (items.isEmpty()) return true;
    return paintRoll(printer, {[&](Roll &roll) {
        const QFont big = mono(18, true), normal = mono(13);
        const QString time = sale.timestamp.toString("HH:mm");
        // Sin conexión aún no hay número definitivo (tampoco en el ticket del cliente): se identifica por la hora.
        if (sale.reprint) roll.text(big, QObject::tr("ticket_reprint")); // que no se prepare dos veces
        roll.text(big, QObject::tr("ticket_bar_order").arg(sale.pending ? time : QString("#%1").arg(sale.id)));
        if (!sale.orderName.isEmpty()) roll.text(big, sale.orderName);
        roll.text(normal, time);
        roll.rule();
        for (const SaleItem &it : items) {
            roll.text(big, QString("%1  %2").arg(Product::quantityText(it.quantity, it.byWeight), it.title), Qt::AlignLeft);
            if (!it.note.isEmpty()) roll.text(normal, "   -> " + it.note, Qt::AlignLeft);
        }
    }}, paper > 0 ? paper : QSettings().value("bar/printer").toString().isEmpty() ? paperWidth() : paperWidth("bar/paper"));
}

} // namespace TicketPrinter
