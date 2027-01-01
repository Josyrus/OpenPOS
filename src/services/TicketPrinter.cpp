#include "include/TicketPrinter.h"
#include "../models/StoredText.h"
#include <QApplication>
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
#include <QThread>
#include <QTimer>
#include <functional>
#include <memory>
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

    // Ajusta en varias líneas lo que no cabe a lo ancho. [x] y [right]: lo que se deja libre a cada lado.
    void text(const QFont &font, const QString &s, int flags = Qt::AlignHCenter, int x = 0, int right = 0) {
        const int width = this->width - right;
        flags |= Qt::TextWordWrap;
        painter.setFont(font);
        const int h = painter.boundingRect(QRect(x, y, width - x, 1000), flags, s).height();
        painter.drawText(QRect(x, y, width - x, h), flags, s);
        y += h + 2;
    }
    int textWidth(const QFont &font, const QString &s) {
        painter.setFont(font);
        return painter.fontMetrics().horizontalAdvance(s);
    }
    // Uno a cada orilla del mismo renglón; si no caben, uno debajo del otro.
    void pair(const QFont &font, const QString &left, const QString &right) {
        const int top = y;
        text(font, left, Qt::AlignLeft);
        if (textWidth(font, left) + textWidth(font, right) + 8 <= width) y = top;
        text(font, right, Qt::AlignRight);
    }
    void rule() {
        painter.drawLine(0, y + 6, width, y + 6);
        y += 14;
    }
};
using Section = std::function<void(Roll &)>; // un papel: el ticket, el comprobante, un vale...

constexpr int Dpi = 203; // la resolución de las térmicas

// Lo que alcanza el cabezal, en mm: 72 en papel de 80 y 48 en el de 58.
int printableWidth(int paper) { return paper - (paper <= 58 ? 10 : 8); }

// Dibuja [section] y devuelve el alto que ocupó, en px de 96 dpi.
int drawSection(QPainter &painter, int resolution, const Section &section, int paper) {
    const int printable = printableWidth(paper);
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

// Uno solo para todo lo que sale sin ventana.
// [name] vacío = la predeterminada del sistema. nullptr si no está disponible.
// shortcut: si cambian la predeterminada o las opciones del controlador con el POS abierto, se nota al reiniciarlo.
QPrinter *directPrinter(QString name) {
    static auto printer = TicketPrinter::createPrinter();
    static const QString systemDefault = printer->printerName();
    if (name.isEmpty()) name = systemDefault;
    if (name.isEmpty() || QPrinterInfo::printerInfo(name).isNull()) return nullptr;
    if (!printer->isValid()) printer = TicketPrinter::createPrinter(); // al crearlo no había ninguna instalada
    if (printer->printerName() != name) printer->setPrinterName(name); // si falla, Qt pone otra: se compara abajo
    return printer->isValid() && printer->printerName() == name ? printer.get() : nullptr;
}

// Directo a la impresora elegida en Configuración; sin elegir, o si no está disponible, con vista previa.
void printRoll(QVector<Section> sections, QWidget *parentWidget) {
    const QString name = QSettings().value("ticket/printer").toString();
    if (!name.isEmpty()) {
        if (QPrinter *printer = directPrinter(name)) {
            // Un trabajo por papel: cada uno sale de su largo y la impresora corta entre ellos.
            while (!sections.isEmpty() && paintRoll(*printer, {sections.first()})) sections.removeFirst();
        }
        if (sections.isEmpty()) return;
        QMessageBox::warning(parentWidget, QObject::tr("common_printer"),
                             QObject::tr("ticket_could_not_print_check_connected").arg(name));
    }
    const auto printer = TicketPrinter::createPrinter("ticket");
    int width = paperWidth();
    showPrintDialog(*printer, QObject::tr("common_print"), "ticket", &width, [&](QPrinter &p) { return paintRoll(p, sections, width); }, parentWidget);
}

QString paymentMethodLine(const Sale &sale) {
    return QObject::tr("ticket_payment_method").arg(sale.paymentMethod == "mixto"           ? QObject::tr("common_mixed")
                                                    : sale.paymentMethod == "tarjeta"       ? QObject::tr("common_card")
                                                    : sale.paymentMethod == "transferencia" ? QObject::tr("settings_transfer")
                                                    : sale.paymentMethod == "vales"         ? QObject::tr("common_vouchers")
                                                    : sale.paymentMethod == "fiado"         ? QObject::tr("common_credit")
                                                                                            : QObject::tr("common_cash_method"));
}

// Lo pagado por medios que no son efectivo: texto con %1 para el monto, y el monto.
QVector<std::pair<QString, double>> otherPayments(const Sale &sale) {
    QVector<std::pair<QString, double>> result;
    if (sale.cardAmount >= 0.005) result.append({QObject::tr("ticket_card"), sale.cardAmount});
    const double transfer = sale.paymentMethod == "transferencia" ? sale.total() : sale.transferAmount; // las ventas viejas no lo guardaban
    if (transfer >= 0.005) result.append({QObject::tr("ticket_transfer"), transfer});
    if (sale.valeAmount >= 0.005) result.append({QObject::tr("ticket_vouchers"), sale.valeAmount});
    if (sale.creditAmount >= 0.005) result.append({QObject::tr("ticket_credit"), sale.creditAmount});
    return result;
}

// Bajo el nombre de la tienda: RFC, dirección y contacto, los que haya.
void drawStoreDetails(Roll &roll, const StoreConfig &config) {
    if (!config.taxId.isEmpty()) roll.text(mono(11), QObject::tr("ticket_tax_id").arg(config.taxId));
    for (const QString &s : {config.address, config.contactInfo}) if (!s.isEmpty()) roll.text(mono(11), s);
}

// Los renglones de la venta: cantidad, descripción e importe en columnas. El importe va sin descuento: ese sale abajo.
void drawItems(Roll &roll, const QVector<SaleItem> &items) {
    const QFont normal = mono(12), small = mono(11);
    const auto quantity = [](const SaleItem &it) {
        return it.byWeight ? QString::number(it.quantity / 1000, 'f', 3)
               : it.quantity == qRound(it.quantity) ? QString::number(it.quantity, 'f', 0) : QString::number(it.quantity, 'f', 3);
    };
    const auto price = [](const SaleItem &it) {
        return it.byWeight ? QString::number(it.unitPrice * 1000, 'f', 2) + "/" + unitName(it.byWeight) : QString::number(it.unitPrice, 'f', 2);
    };
    const auto amount = [](const SaleItem &it) { return QString("$%1").arg(it.quantity * it.unitPrice, 0, 'f', 2); };
    const bool showComponents = QSettings().value("ticket/components").toBool();
    const auto components = [&](const SaleItem &it, int x) { // lo que lleva un compuesto, bajo su renglón
        if (showComponents && !it.components.isEmpty())
            roll.text(small, QObject::tr("common_each_includes").arg(it.components), Qt::AlignLeft, x);
    };
    const QString qtyTitle = QObject::tr("returns_qty").toUpper(), itemTitle = QObject::tr("products_description").toUpper(),
                  amountTitle = QObject::tr("orders_amount").toUpper();
    int left = roll.textWidth(small, qtyTitle), right = roll.textWidth(small, amountTitle);
    for (const SaleItem &it : items) {
        left = qMax(left, roll.textWidth(normal, quantity(it)));
        right = qMax(right, roll.textWidth(normal, amount(it)));
    }
    left += 6;
    right += 6;
    // En un rollo muy angosto no queda lugar para la descripción: el nombre arriba y la cuenta debajo.
    if (roll.width - left - right < qMax(roll.textWidth(small, itemTitle), roll.textWidth(normal, "00000000"))) {
        for (const SaleItem &it : items) {
            roll.text(normal, it.title, Qt::AlignLeft);
            roll.text(normal, QObject::tr("ticket_item_line").arg(quantity(it) + unitSuffix(it.byWeight), price(it))
                                  .arg(it.quantity * it.unitPrice, 0, 'f', 2), Qt::AlignLeft);
            components(it, 0);
        }
        return;
    }
    const auto row = [&](const QFont &font, const QString &qty, const QString &title, const QString &total) {
        const int top = roll.y;
        roll.text(font, qty, Qt::AlignLeft);
        const int end = std::exchange(roll.y, top);
        roll.text(font, total, Qt::AlignRight);
        roll.y = top;
        roll.text(font, title, Qt::AlignLeft, left, right);
        roll.y = qMax(roll.y, end);
    };
    row(small, qtyTitle, itemTitle, amountTitle);
    for (const SaleItem &it : items) {
        row(normal, quantity(it), it.title, amount(it));
        if (it.byWeight || it.quantity != 1) // con una pieza, el importe ya es el precio
            roll.text(small, it.byWeight ? "$" + price(it) : QObject::tr("ticket_unit_price").arg(price(it)), Qt::AlignLeft, left);
        components(it, left);
    }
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

    drawStoreDetails(roll, config);
    if (sale.cancelledAt.isValid()) {
        roll.text(title, QObject::tr("ticket_receipt_canceled"));
        roll.text(small, QObject::tr("ticket_canceled").arg(sale.cancelledAt.toString("dd/MM/yyyy HH:mm"), sale.cancelledBy));
    }
    if (sale.reprint) roll.text(normal, QObject::tr("ticket_reprint"));
    // El número de una venta sin conexión no es el definitivo: impreso, llevaría a otra venta en una devolución.
    if (sale.pending) roll.text(small, QObject::tr("ticket_offline_sale_number_pending"));
    roll.rule();
    const QString date = sale.timestamp.toString("dd/MM/yyyy HH:mm");
    if (sale.id > 0 && !sale.pending) roll.pair(normal, date, QObject::tr("returns_notice_sale").arg(sale.id));
    else roll.text(normal, date, Qt::AlignLeft);
    const auto left = [&](const QString &s) { roll.text(small, s, Qt::AlignLeft); };
    if (!sale.tableName.isEmpty()) {
        left(QObject::tr("ticket_guests").arg(sale.tableName).arg(sale.guests));
        left(QObject::tr("ticket_waiter").arg(sale.waiterName));
    }
    if (sale.delivery.isSet()) left(QObject::tr("ticket_delivery"));
    left(QObject::tr("ticket_cashier_value").arg(sale.sellerName));
    if (!sale.customerName.isEmpty()) {
        left(QObject::tr("ticket_customer_value").arg(customerLine(sale)));
        if (!sale.customerRfc.isEmpty()) left(QObject::tr("ticket_tax_id").arg(sale.customerRfc));
    }
    roll.rule();

    drawItems(roll, sale.items);
    roll.rule();

    roll.text(normal, QObject::tr("ticket_subtotal").arg(sale.total() + sale.totalDiscount, 0, 'f', 2), Qt::AlignRight);
    if (sale.totalDiscount > 0) roll.text(normal, QObject::tr("ticket_discount").arg(sale.totalDiscount, 0, 'f', 2), Qt::AlignRight);
    if (sale.cancelledAt.isValid()) {
        roll.text(normal, QObject::tr("ticket_original_total").arg(sale.total(), 0, 'f', 2), Qt::AlignRight);
        roll.text(normal, QObject::tr("ticket_refunded").arg(sale.refunded, 0, 'f', 2), Qt::AlignRight);
        roll.text(title, QObject::tr("ticket_total").arg(qMax(0.0, sale.total() - sale.refunded), 0, 'f', 2), Qt::AlignRight);
    } else {
        roll.text(title, QObject::tr("ticket_total").arg(sale.total(), 0, 'f', 2), Qt::AlignRight);
    }
    // Solo en español: en otro idioma los números se escriben con otras reglas.
    if (QSettings().value("ui/language", "es").toString() == "es")
        roll.text(small, TicketPrinter::amountInWords(qMax(0.0, sale.total() - (sale.cancelledAt.isValid() ? sale.refunded : 0))));
    const auto right = [&](const QString &s) { roll.text(small, s, Qt::AlignRight); };
    if (!sale.voucherCode.isEmpty()) right(QObject::tr("ticket_voucher_applied").arg(sale.voucherCode));
    const double cashPart = sale.total() - sale.cardAmount - sale.valeAmount - sale.transferAmount - sale.creditAmount;
    roll.text(mono(12, true), paymentMethodLine(sale), Qt::AlignRight);
    if (sale.paymentMethod == "mixto" || sale.paymentMethod == "vales" || sale.paymentMethod == "fiado") { // cuánto con cada medio
        for (const auto &[text, amount] : otherPayments(sale)) right(text.arg(amount, 0, 'f', 2));
        if (cashPart >= 0.005) right(QObject::tr("ticket_cash").arg(cashPart, 0, 'f', 2));
    }
    if (sale.cashReceived - cashPart >= 0.005) {
        right(QObject::tr("ticket_received").arg(sale.cashReceived, 0, 'f', 2));
        right(QObject::tr("ticket_change").arg(sale.cashReceived - cashPart, 0, 'f', 2));
    }
    if (sale.customerBalance >= 0.005) right(QObject::tr("ticket_balance_due").arg(sale.customerBalance, 0, 'f', 2));
    roll.y += 6;
    if (!sale.storeDescription.isEmpty()) roll.text(small, sale.storeDescription);
    if (QSettings().value("ticket/openpos").toBool()) {
        roll.y += 6;
        roll.text(small, QObject::tr("ticket_powered_by") + "\ngithub.com/Josyrus/OpenPOS\nhttps://josyrus.github.io/OpenPOS-Page/");
    }
}

// Para el repartidor: a quién y a dónde, qué lleva y cómo se pagó.
void drawDriverCopy(Roll &roll, const Sale &sale, const StoreConfig &config) {
    const QFont title = mono(16, true), bold = mono(14, true), normal = mono(12), small = mono(11);
    roll.text(bold, config.storeName);
    roll.text(title, QObject::tr("ticket_driver_copy").toUpper());
    if (sale.reprint) roll.text(normal, QObject::tr("ticket_reprint"));
    const QString date = sale.timestamp.toString("dd/MM/yyyy HH:mm");
    if (sale.id > 0 && !sale.pending) roll.pair(normal, date, QObject::tr("returns_notice_sale").arg(sale.id));
    else roll.text(normal, date, Qt::AlignLeft);
    roll.rule();
    if (!sale.orderName.isEmpty()) roll.text(bold, QObject::tr("ticket_customer_value").arg(sale.orderName), Qt::AlignLeft);
    roll.text(bold, QObject::tr("ticket_phone").arg(sale.delivery.phone), Qt::AlignLeft);
    roll.text(bold, QObject::tr("ticket_address").arg(sale.delivery.address), Qt::AlignLeft);
    if (!sale.delivery.coords.isEmpty()) {
        roll.text(normal, QObject::tr("ticket_coordinates").arg(sale.delivery.coords), Qt::AlignLeft);
        roll.y += 4;
        const QImage qr = BarcodeGenerator::qrCode("https://www.google.com/maps/search/?api=1&query=" + sale.delivery.coords);
        const qreal side = qr.width() * 5 * 96.0 / Dpi; // cada cuadrito, 5 puntos exactos de la térmica
        roll.painter.drawImage(QRectF((roll.width - side) / 2, roll.y, side, side), qr);
        roll.y += qRound(side) + 2;
        roll.text(small, QObject::tr("ticket_scan_maps"));
    }
    roll.rule();
    for (const SaleItem &it : sale.items) {
        roll.text(normal, QString("%1  %2").arg(Product::quantityText(it.quantity, it.byWeight), it.title), Qt::AlignLeft);
        if (!it.note.isEmpty()) roll.text(small, "   -> " + it.note, Qt::AlignLeft);
    }
    roll.rule();
    roll.text(bold, QObject::tr("ticket_total").arg(sale.total(), 0, 'f', 2), Qt::AlignRight);
    roll.text(normal, paymentMethodLine(sale), Qt::AlignRight);
    const double cashPart = sale.total() - sale.cardAmount - sale.valeAmount - sale.transferAmount - sale.creditAmount;
    if (sale.cashReceived - cashPart >= 0.005) { // el cambio que lleva
        roll.text(small, QObject::tr("ticket_received").arg(sale.cashReceived, 0, 'f', 2), Qt::AlignRight);
        roll.text(small, QObject::tr("ticket_change").arg(sale.cashReceived - cashPart, 0, 'f', 2), Qt::AlignRight);
    }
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
    if (sale.creditAmount < 0.005) return;
    roll.y += 50; // lugar para que firme quien debe
    roll.rule();
    roll.text(small, sale.customerName);
}

// Comprobante de un abono, para el cliente.
void drawCustomerPayment(Roll &roll, const Customer &customer, double amount, const QString &method, const QString &userName, const StoreConfig &config) {
    const QFont title = mono(16, true), normal = mono(12), small = mono(11);
    const auto money = [](double v) { return QString("$%1").arg(v, 0, 'f', 2); };
    roll.text(title, config.storeName);
    drawStoreDetails(roll, config);
    roll.y += 4;
    roll.text(title, QObject::tr("ticket_payment_receipt"));
    roll.text(small, QDateTime::currentDateTime().toString("dd/MM/yyyy HH:mm"));
    roll.text(small, QObject::tr("ticket_cashier_value").arg(userName));
    roll.text(small, QObject::tr("ticket_customer_value").arg(customer.name));
    roll.rule();
    roll.pair(normal, QObject::tr("credit_previous_balance"), money(customer.balance + amount));
    roll.pair(normal, method, "-" + money(amount));
    roll.pair(mono(12, true), QObject::tr("credit_new_balance"), money(customer.balance));
}

void drawCashCut(Roll &roll, const CashCut &cut, const StoreConfig &config, bool blind) {
    const QFont title = mono(16, true), bold = mono(12, true), normal = mono(12), small = mono(11);
    const auto money = [&](const QString &caption, double v, bool strong = false) {
        roll.pair(strong ? bold : normal, caption, QString("$%1").arg(v, 0, 'f', 2));
    };
    const auto when = [](const QDateTime &t) { return t.toString("dd/MM/yyyy HH:mm"); };
    roll.text(title, config.storeName);
    drawStoreDetails(roll, config);
    roll.y += 4;
    roll.text(title, QObject::tr("common_cash_count"));
    roll.pair(small, QObject::tr("common_folio"), QString::number(cut.id));
    if (cut.openedAt.isValid()) roll.pair(small, QObject::tr("cut_since"), when(cut.openedAt));
    roll.pair(small, QObject::tr("cut_until"), when(cut.timestamp));
    if (!cut.registerName.isEmpty()) roll.pair(small, QObject::tr("common_register"), cut.registerName);
    roll.pair(small, QObject::tr("common_closed"), cut.sellerName);
    roll.rule();

    roll.text(bold, QObject::tr("common_cash_method"));
    money(QObject::tr("common_float"), cut.openingTotal);
    if (!blind) money("+ " + QObject::tr("common_cash_sales"), cut.systemTotal);
    money("+ " + QObject::tr("cut_ins"), cut.cashIn);
    money("- " + QObject::tr("cut_outs"), cut.cashOut);
    if (!blind) money("= " + QObject::tr("common_expected"), cut.expectedCash(), true);
    money(QObject::tr("common_counted"), cut.countedTotal, true);
    if (!blind)
        roll.pair(bold, QObject::tr("cut_difference_label"),
                  qAbs(cut.difference) < 0.005 ? QString("$0.00")
                                               : (cut.difference > 0 ? QObject::tr("cut_over") : QObject::tr("cut_short")).arg(qAbs(cut.difference), 0, 'f', 2));
    roll.rule();

    roll.text(bold, QObject::tr("returns_sales"));
    if (!blind) money(QObject::tr("common_cash_method"), cut.systemTotal);
    money(QObject::tr("common_card"), cut.cardTotal);
    money(QObject::tr("settings_transfer"), cut.transferTotal);
    money(QObject::tr("common_vouchers"), cut.valeTotal);
    money(QObject::tr("common_credit"), cut.creditTotal);
    if (!blind) {
        money(QObject::tr("cut_total_sold"), cut.total(), true);
        if (cut.openedAt.isValid()) {
            roll.y += 6;
            roll.pair(normal, QObject::tr("cut_sales_count"), QString::number(cut.salesCount));
            if (cut.salesCount > 0) {
                roll.pair(normal, QObject::tr("cut_first_sale"), QString::number(cut.firstSale));
                roll.pair(normal, QObject::tr("cut_last_sale"), QString::number(cut.lastSale));
                money(QObject::tr("cut_average_sale"), cut.total() / cut.salesCount);
            }
            money(QObject::tr("cut_discounts"), cut.discounts);
        }
        if (cut.paidCard + cut.paidTransfer >= 0.005) { // no son ventas, pero están en la terminal y en el banco
            roll.rule();
            money(QObject::tr("credit_paid_card"), cut.paidCard);
            money(QObject::tr("credit_paid_transfer"), cut.paidTransfer);
        }
        if (!cut.sellers.isEmpty()) {
            roll.rule();
            roll.text(bold, QObject::tr("common_sold_user"));
            roll.text(normal, QString(cut.sellers).replace(" · ", "\n"), Qt::AlignLeft);
        }
    }
    if (!cut.notes.isEmpty()) {
        roll.rule();
        roll.text(small, QObject::tr("logs_notes") + ": " + cut.notes, Qt::AlignLeft);
    }

    roll.y += 50; // lugar para firmar
    const int half = (roll.width - 16) / 2, top = roll.y + 4;
    roll.painter.drawLine(0, roll.y, half, roll.y);
    roll.painter.drawLine(roll.width - half, roll.y, roll.width, roll.y);
    roll.y = top;
    roll.text(small, QObject::tr("perm_manager"), Qt::AlignHCenter, 0, roll.width - half);
    roll.y = top; // el de la derecha es más alto: lleva el nombre
    roll.text(small, QObject::tr("common_cashier") + "\n" + cut.sellerName, Qt::AlignHCenter, roll.width - half);
}

// Pedido o cotización: como el ticket, pero sin pago; los requerimientos de lo personalizado van debajo de su línea.
void drawOrder(Roll &roll, const Order &order, const StoreConfig &config) {
    const QFont title = mono(16, true), normal = mono(12), small = mono(11);
    const auto text = [&](const QFont &font, const QString &s, int flags = Qt::AlignHCenter) { roll.text(font, s, flags); };
    text(title, config.storeName);
    drawStoreDetails(roll, config);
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
        const QString qty = it.byWeight ? QString::number(it.quantity / 1000, 'f', 3) + unitSuffix(it.byWeight)
                            : it.quantity == qRound(it.quantity) ? QString::number(it.quantity, 'f', 0)
                                                                 : QString::number(it.quantity, 'f', 3);
        text(normal, it.pricePending() ? QObject::tr("ticket_item_line_price_agreed").arg(qty)
                                       : QObject::tr("ticket_item_line").arg(qty, it.byWeight ? QString::number(it.unitPrice * 1000, 'f', 2) + "/" + unitName(it.byWeight)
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

// ESC p: pulso de 50 ms al pin del cajón (2 o 5; 0 = a los dos). La pausa que sigue es de 200 ms (0x64): hay impresoras
// que no imprimen hasta que termina.
QByteArray drawerPulse(int pin) {
    QByteArray pulse;
    if (pin != 5) pulse += QByteArray::fromHex("1b70001964");
    if (pin != 2) pulse += QByteArray::fromHex("1b70011964");
    return pulse;
}
int drawerPin() { return QSettings().value("ticket/drawerPin").toInt(); }

// Manda [bytes] a la impresora del ticket tal cual, sin controlador, en un solo trabajo.
bool sendRaw(const QByteArray &bytes) {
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
        ok = WritePrinter(printer, const_cast<char *>(bytes.constData()), DWORD(bytes.size()), &written) && written == DWORD(bytes.size());
        ok = EndDocPrinter(printer) && ok;
    }
    ClosePrinter(printer);
    return ok;
#else
    QProcess lp;
    lp.start("lp", {"-d", name, "-o", "raw"});
    lp.write(bytes);
    lp.closeWriteChannel();
    return lp.waitForFinished(5000) && lp.exitStatus() == QProcess::NormalExit && lp.exitCode() == 0;
#endif
}

// [section] dibujada como saldría en el rollo, a 203 ppp.
QImage rollImage(const Section &section, int paper) {
    QImage img(1, 1, QImage::Format_RGB32); // primero solo para medir el alto
    {
        QPainter painter(&img);
        const int height = drawSection(painter, Dpi, section, paper);
        painter.end();
        img = QImage(qRound(paper / 25.4 * Dpi), (height + 10) * Dpi / 96, QImage::Format_RGB32);
    }
    img.fill(Qt::white);
    QPainter painter(&img);
    drawSection(painter, Dpi, section, paper);
    return img;
}

// [img] en ESC/POS (GS v 0), sin los márgenes que el cabezal no alcanza, y al final el corte.
QByteArray escPos(const QImage &img, int paper) {
    const int left = qRound((paper - printableWidth(paper)) / 2.0 / 25.4 * Dpi);
    const int bytesPerRow = (qRound(printableWidth(paper) / 25.4 * Dpi) + 7) / 8;
    // Por franjas: una imagen larga no cabe en la memoria de algunas impresoras. De 3 mm: si se pierde el encabezado de una, sus
    // datos salen como texto hasta la siguiente.
    constexpr int Band = 24;
    QByteArray out;
    for (int top = 0; top < img.height(); top += Band) {
        const int rows = qMin(Band, img.height() - top);
        out += QByteArray::fromHex("1d763000") + char(bytesPerRow & 0xff) + char(bytesPerRow >> 8) + char(rows) + char(0);
        for (int y = top; y < top + rows; ++y) {
            QByteArray line(bytesPerRow, 0);
            for (int x = 0; x < bytesPerRow * 8 && left + x < img.width(); ++x)
                if (qGray(img.pixel(left + x, y)) < 128) line[x / 8] = char(line[x / 8] | (0x80 >> (x % 8)));
            out += line;
        }
    }
    return out + QByteArray::fromHex("1b6405" "1d5601"); // avanza 5 renglones, para que el corte no toque lo impreso
}

} // namespace

namespace TicketPrinter {

// Menos de un billón. "un", "veintiún": siempre va antes de "pesos", "mil" o "millones".
static QString numberInWords(qint64 n) {
    static const char *const Small[] = {"cero", "un", "dos", "tres", "cuatro", "cinco", "seis", "siete", "ocho", "nueve", "diez",
        "once", "doce", "trece", "catorce", "quince", "dieciséis", "diecisiete", "dieciocho", "diecinueve", "veinte",
        "veintiún", "veintidós", "veintitrés", "veinticuatro", "veinticinco", "veintiséis", "veintisiete", "veintiocho", "veintinueve"};
    static const char *const Tens[] = {"", "", "", "treinta", "cuarenta", "cincuenta", "sesenta", "setenta", "ochenta", "noventa"};
    static const char *const Hundreds[] = {"", "ciento", "doscientos", "trescientos", "cuatrocientos", "quinientos", "seiscientos",
        "setecientos", "ochocientos", "novecientos"};
    const auto rest = [](qint64 r, const char *join = " ") { return r ? join + numberInWords(r) : QString(); };
    if (n >= 1000000) return (n < 2000000 ? QString("un millón") : numberInWords(n / 1000000) + " millones") + rest(n % 1000000);
    if (n >= 1000) return (n < 2000 ? QString("mil") : numberInWords(n / 1000) + " mil") + rest(n % 1000);
    if (n == 100) return "cien";
    if (n > 100) return Hundreds[n / 100] + rest(n % 100);
    if (n >= 30) return Tens[n / 10] + rest(n % 10, " y ");
    return Small[n];
}

QString amountInWords(double amount) {
    const qint64 cents = qRound64(amount * 100), pesos = cents / 100;
    QString words = numberInWords(pesos);
    words[0] = words[0].toUpper();
    return words + (pesos == 1 ? " peso" : pesos >= 1000000 && pesos % 1000000 == 0 ? " de pesos" : " pesos")
           + QString(" %1/100 M.N.").arg(cents % 100, 2, 10, QChar('0'));
}

void printCashCut(const CashCut &cut, const StoreConfig &config, bool blind, QWidget *parentWidget) {
    printRoll({[&](Roll &roll) { drawCashCut(roll, cut, config, blind); }}, parentWidget);
}

bool paintCashCut(QPrinter &printer, const CashCut &cut, const StoreConfig &config, bool blind) {
    return paintRoll(printer, {[&](Roll &roll) { drawCashCut(roll, cut, config, blind); }});
}

void printStockEntries(const QVector<StockEntry> &entries, const StoreConfig &config, QWidget *parentWidget) {
    printRoll({[&](Roll &roll) { drawStockEntries(roll, entries, config); }}, parentWidget);
}

void printOrder(const Order &order, const StoreConfig &config, QWidget *parentWidget) {
    printRoll({[&](Roll &roll) { drawOrder(roll, order, config); }}, parentWidget);
}

static QVector<Section> saleSections(const Sale &sale, const StoreConfig &config) {
    QVector<Section> sections{[&](Roll &roll) { drawTicket(roll, sale, config); }};
    if (sale.delivery.isSet() && !sale.cancelledAt.isValid()) // cancelado: no hay nada que entregar
        sections << [&](Roll &roll) { drawDriverCopy(roll, sale, config); };
    // Papel aparte para el negocio, si así está en Configuración → Pagos. Cancelado no: ese papel diría que está pagado.
    if (config.paymentCopy && !otherPayments(sale).isEmpty() && !sale.cancelledAt.isValid())
        sections << [&](Roll &roll) { drawPaymentCopy(roll, sale, config); };
    return sections;
}

void printSaleTicket(const Sale &sale, const StoreConfig &config, QWidget *parentWidget) {
    printRoll(saleSections(sale, config), parentWidget);
}

void printCustomerPayment(const Customer &customer, double amount, const QString &method, const QString &userName, const StoreConfig &config,
                          QWidget *parentWidget) {
    printRoll({[&](Roll &roll) { drawCustomerPayment(roll, customer, amount, method, userName, config); }}, parentWidget);
}

bool openDrawer(int pin) { return sendRaw(drawerPulse(pin > 0 ? pin : drawerPin())); }

bool openDrawerAndPrint(const Sale &sale, const StoreConfig &config) {
    const int paper = paperWidth();
    // Ceros, que no imprimen nada: si la impresora pierde el principio o aún espera datos de una franja anterior (hasta 1728 bytes),
    // se gastan ellos y no los comandos. ESC @: sin lo que haya dejado el trabajo anterior.
    QByteArray bytes = QByteArray(2048, '\0') + QByteArray::fromHex("1b40") + drawerPulse(drawerPin());
    for (const Section &section : saleSections(sale, config)) bytes += escPos(rollImage(section, paper), paper);
    return sendRaw(bytes);
}

bool paintSaleTicket(QPrinter &printer, const Sale &sale, const StoreConfig &config) {
    return paintRoll(printer, saleSections(sale, config));
}

QImage previewSaleTicket(const Sale &sale, const StoreConfig &config) {
    return rollImage([&](Roll &roll) { drawTicket(roll, sale, config); }, paperWidth());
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
    const auto printer = createPrinter("tarjetas");
    printer->setPageSize(QPageSize(QPageSize::A6));
    printer->setFullPage(true); // la tarjeta ya trae sus márgenes
    showPrintDialog(*printer, QObject::tr("common_print"), "tarjetas", nullptr, [&](QPrinter &p) {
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

void preparePrinter(QWidget *context) {
    findPrinters(context, [](const QStringList &names) { if (!names.isEmpty()) directPrinter({}); });
}

static QStringList &found() { static QStringList names; return names; } // las de la última búsqueda; solo en el hilo de la pantalla
QStringList knownPrinters() { return found(); }

std::unique_ptr<QPrinter> createPrinter(const QString &kind) {
    // Sin decirle cuál, Qt busca en la red si no hay predeterminada (~1 s); por su nombre es inmediato.
    for (const QString &name : {kind.isEmpty() ? QString() : QSettings().value("print/" + kind).toString(), QPrinterInfo::defaultPrinterName(), found().value(0)})
        if (!name.isEmpty())
            if (const QPrinterInfo info = QPrinterInfo::printerInfo(name); !info.isNull()) return std::make_unique<QPrinter>(info, QPrinter::HighResolution);
    return std::make_unique<QPrinter>(QPrinter::HighResolution);
}

// Con una lista abierta se espera a que la cierren: cambiarla en ese momento la vaciaría bajo el mouse.
static void whenNoPopup(QWidget *context, const std::function<void()> &run) {
    if (!QApplication::activePopupWidget()) return run();
    QTimer::singleShot(200, context, [context, run] { whenNoPopup(context, run); });
}

void findPrinters(QWidget *context, const std::function<void(const QStringList &)> &done) {
    auto names = std::make_shared<QStringList>();
    QThread *thread = QThread::create([names] { *names = QPrinterInfo::availablePrinterNames(); });
    QObject::connect(thread, &QThread::finished, qApp, [names] { found() = *names; });
    QObject::connect(thread, &QThread::finished, context, [context, names, done] { whenNoPopup(context, [names, done] { done(*names); }); });
    QObject::connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    QObject::connect(qApp, &QCoreApplication::aboutToQuit, thread, [thread] { thread->wait(3000); }); // que no siga buscando mientras se cierra la app
    thread->start();
}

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
    QPrinter *printer = directPrinter(QSettings().value("kitchen/printer").toString());
    return printer && paintRoll(*printer, {[&](Roll &roll) {
        const QFont big = mono(18, true), normal = mono(13);
        roll.text(big, QObject::tr("ticket_guests").arg(table.name).arg(table.guests));
        // "#12-2": la visita 12 y su segundo pedido; el aviso de mesa abierta, solo la visita.
        roll.text(big, QObject::tr("ticket_bar_order").arg(table.orderNumber > 0 ? QString("#%1-%2").arg(table.sessionId).arg(table.orderNumber)
                                                                                : QString("#%1").arg(table.sessionId)));
        roll.text(normal, QDateTime::currentDateTime().toString("dd/MM/yyyy HH:mm"));
        roll.text(normal, QObject::tr("ticket_waiter").arg(table.waiterName));
        if (!items.isEmpty()) roll.text(big, QObject::tr("ticket_eat_here").toUpper()); // lo de una mesa siempre es para aquí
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
    if (toPrepare(sale, categories).isEmpty()) return true;
    QString name = QSettings().value("bar/printer").toString();
    if (name.isEmpty()) name = QSettings().value("ticket/printer").toString();
    if (name.isEmpty()) {
        const auto printer = createPrinter("bar");
        int width = paperWidth();
        showPrintDialog(*printer, QObject::tr("settings_bar_order"), "bar", &width,
                        [&](QPrinter &p) { return paintBarOrder(p, sale, categories, width); }, parentWidget);
        return true; // cerrarla sin imprimir es decisión del cajero, no una falla
    }
    QPrinter *printer = directPrinter(name);
    return printer && paintBarOrder(*printer, sale, categories);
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
        roll.text(big, (sale.delivery.isSet() ? QObject::tr("ticket_delivery") : sale.takeaway ? QObject::tr("ticket_takeaway") : QObject::tr("ticket_eat_here")).toUpper());
        roll.text(normal, sale.timestamp.toString("dd/MM/yyyy HH:mm"));
        roll.rule();
        for (const SaleItem &it : items) {
            roll.text(big, QString("%1  %2").arg(Product::quantityText(it.quantity, it.byWeight), it.title), Qt::AlignLeft);
            if (!it.note.isEmpty()) roll.text(normal, "   -> " + it.note, Qt::AlignLeft);
        }
    }}, paper > 0 ? paper : QSettings().value("bar/printer").toString().isEmpty() ? paperWidth() : paperWidth("bar/paper"));
}

bool printCounterOrder(const Sale &sale) {
    QStringList all;
    for (const SaleItem &it : sale.items) all << it.category;
    QPrinter *printer = directPrinter(QSettings().value("kitchen/printer").toString());
    return printer && paintBarOrder(*printer, sale, all, paperWidth("kitchen/paper"));
}

} // namespace TicketPrinter
