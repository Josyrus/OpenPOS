#include "include/TicketPrinter.h"
#include <QPrinter>
#include <QPrintDialog>
#include <QPrintPreviewDialog>
#include <QPainter>
#include <QImage>
#include <QFont>
#include <QPageSize>
#include "include/BarcodeGenerator.h"
#include <QDateTime>
#include <utility>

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

void drawTicket(QPainter &painter, QPrinter *printer, const Sale &sale, const StoreConfig &config) {
    painter.save();
    // Las medidas de abajo están en px de pantalla (96 por pulgada); la impresora usa ~1200 dpi.
    const qreal k = printer->resolution() / 96.0;
    painter.scale(k, k);
    int y = 10;
    int width = int(printer->pageRect(QPrinter::DevicePixel).width() / k);

    // Logo en blanco y negro (si hay): arriba, en una caja de 160×70 (a 200 px de ancho uno cuadrado llenaba medio ticket).
    const QImage bw = TicketPrinter::logo(config.logoPath);
    if (!bw.isNull() && !config.logoCorner) {
        const QSize s = bw.size().scaled(qMin(width - 20, 160), 70, Qt::KeepAspectRatio);
        painter.drawImage(QRect((width - s.width()) / 2, y, s.width(), s.height()), dithered(bw, s));
        y += s.height() + 10;
    }

    // En píxeles, no puntos: un tamaño en puntos ya crece con los dpi y se escalaría dos veces.
    QFont titleFont("Monospace"), normalFont("Monospace"), smallFont("Monospace");
    titleFont.setPixelSize(16);
    titleFont.setBold(true);
    normalFont.setPixelSize(12);
    smallFont.setPixelSize(11);

    painter.setFont(titleFont);
    if (!bw.isNull() && config.logoCorner) { // en la esquina: chico, con el nombre a su lado
        const QSize s = bw.size().scaled(40, 40, Qt::KeepAspectRatio);
        painter.drawImage(QRect(4, y, s.width(), s.height()), dithered(bw, s));
        painter.drawText(QRect(s.width() + 10, y, width - s.width() - 14, qMax(s.height(), 20)),
                         Qt::AlignLeft | Qt::AlignVCenter | Qt::TextWordWrap, config.storeName);
        y += qMax(s.height(), 20) + 4;
    } else {
        painter.drawText(QRect(0, y, width, 20), Qt::AlignCenter, config.storeName);
        y += 22;
    }

    painter.setFont(smallFont);
    if (!config.contactInfo.isEmpty()) {
        painter.drawText(QRect(0, y, width, 16), Qt::AlignCenter, config.contactInfo);
        y += 16;
    }
    painter.drawText(QRect(0, y, width, 16), Qt::AlignCenter,
                      sale.timestamp.toString("dd/MM/yyyy HH:mm"));
    y += 16;
    painter.drawText(QRect(0, y, width, 16), Qt::AlignCenter,
                      QObject::tr("Vendedor: %1").arg(sale.sellerName));
    y += 16;
    if (!sale.customerName.isEmpty()) {
        painter.drawText(QRect(0, y, width, 16), Qt::AlignCenter, QObject::tr("Cliente: %1").arg(customerLine(sale)));
        y += 16;
        if (!sale.customerRfc.isEmpty()) {
            painter.drawText(QRect(0, y, width, 16), Qt::AlignCenter, QObject::tr("RFC: %1").arg(sale.customerRfc));
            y += 16;
        }
    }
    painter.drawText(QRect(0, y, width, 16), Qt::AlignCenter, "----------------------------------------");
    y += 18;

    painter.setFont(normalFont);
    for (const auto &item : sale.items) {
        QString line1 = item.title;
        painter.drawText(QRect(0, y, width, 16), Qt::AlignLeft, line1);
        y += 14;
        QString qtyStr = item.byWeight ? QString::number(item.quantity / 1000, 'f', 3) + QObject::tr(" kg")
                         : item.quantity == qRound(item.quantity) ? QString::number(item.quantity, 'f', 0)
                                                                  : QString::number(item.quantity, 'f', 3);
        QString priceStr = item.byWeight ? QString::number(item.unitPrice * 1000, 'f', 2) + "/kg"
                                         : QString::number(item.unitPrice, 'f', 2);
        QString line2 = QObject::tr("  %1 x $%2 = $%3")
                             .arg(qtyStr, priceStr)
                             .arg(item.quantity * item.unitPrice, 0, 'f', 2); // sin descuento: va abajo en "Descuento"
        painter.drawText(QRect(0, y, width, 16), Qt::AlignLeft, line2);
        y += 16;
    }

    painter.drawText(QRect(0, y, width, 16), Qt::AlignCenter, "----------------------------------------");
    y += 18;

    if (sale.totalDiscount > 0) {
        painter.drawText(QRect(0, y, width, 16), Qt::AlignRight,
                          QObject::tr("Descuento: -$%1").arg(sale.totalDiscount, 0, 'f', 2));
        y += 16;
    }

    painter.setFont(titleFont);
    painter.drawText(QRect(0, y, width, 20), Qt::AlignRight,
                      QObject::tr("TOTAL: $%1").arg(sale.total(), 0, 'f', 2));
    y += 22;
    painter.setFont(smallFont);
    if (!sale.voucherCode.isEmpty()) {
        painter.drawText(QRect(0, y, width, 16), Qt::AlignRight, QObject::tr("Vale aplicado: %1").arg(sale.voucherCode));
        y += 16;
    }
    const double cashPart = sale.total() - sale.cardAmount - sale.valeAmount - sale.transferAmount;
    if (sale.paymentMethod == "mixto") {
        bool first = true;
        for (const auto &[text, amount] : {std::pair{QObject::tr("Efectivo: $%1"), cashPart}, {QObject::tr("Tarjeta: $%1"), sale.cardAmount},
                                           {QObject::tr("Transferencia: $%1"), sale.transferAmount}, {QObject::tr("Vales: $%1"), sale.valeAmount}}) {
            if (amount < 0.005) continue;
            if (!std::exchange(first, false)) y += 16;
            painter.drawText(QRect(0, y, width, 16), Qt::AlignRight, text.arg(amount, 0, 'f', 2));
        }
    } else if (sale.paymentMethod == "vales") {
        painter.drawText(QRect(0, y, width, 16), Qt::AlignRight, QObject::tr("Vales: $%1").arg(sale.valeAmount, 0, 'f', 2));
        if (sale.total() - sale.valeAmount >= 0.005) {
            y += 16;
            painter.drawText(QRect(0, y, width, 16), Qt::AlignRight,
                              QObject::tr("Efectivo: $%1").arg(sale.total() - sale.valeAmount, 0, 'f', 2));
        }
    } else {
        painter.drawText(QRect(0, y, width, 16), Qt::AlignRight,
                          sale.paymentMethod == "tarjeta"         ? QObject::tr("Pagado con tarjeta")
                          : sale.paymentMethod == "transferencia" ? QObject::tr("Pagado por transferencia")
                                                                  : QObject::tr("Pagado en efectivo"));
    }
    if (sale.cashReceived - cashPart >= 0.005) {
        y += 16;
        painter.drawText(QRect(0, y, width, 16), Qt::AlignRight, QObject::tr("Recibido: $%1").arg(sale.cashReceived, 0, 'f', 2));
        y += 16;
        painter.drawText(QRect(0, y, width, 16), Qt::AlignRight,
                          QObject::tr("Cambio: $%1").arg(sale.cashReceived - cashPart, 0, 'f', 2));
    }
    y += 22;

    painter.setFont(smallFont);
    if (!sale.storeDescription.isEmpty()) {
        painter.drawText(QRect(10, y, width - 20, 60), Qt::AlignCenter | Qt::TextWordWrap,
                          sale.storeDescription);
    }

    painter.restore();
}

// Comprobante del vendedor en pagos con tarjeta: solo lo necesario para cuadrar con el voucher de la terminal.
void drawCardReceipt(QPainter &painter, QPrinter *printer, const Sale &sale, const StoreConfig &config) {
    painter.save();
    const qreal k = printer->resolution() / 96.0;
    painter.scale(k, k);
    const int width = int(printer->pageRect(QPrinter::DevicePixel).width() / k);
    QFont bold("Monospace"), small("Monospace");
    bold.setPixelSize(14);
    bold.setBold(true);
    small.setPixelSize(11);
    int y = 10;
    auto line = [&](const QFont &font, const QString &text, int height = 16) {
        painter.setFont(font);
        painter.drawText(QRect(0, y, width, height), Qt::AlignCenter, text);
        y += height;
    };
    line(bold, config.storeName, 20);
    line(small, QObject::tr("COMPROBANTE DE PAGO CON TARJETA"));
    line(small, QObject::tr("(copia del vendedor)"));
    line(small, sale.timestamp.toString("dd/MM/yyyy HH:mm") + (sale.id > 0 ? QObject::tr("  Venta #%1").arg(sale.id) : QString()));
    line(small, QObject::tr("Vendedor: ") + sale.sellerName);
    if (!sale.customerName.isEmpty()) line(small, QObject::tr("Cliente: ") + customerLine(sale));
    y += 4;
    line(bold, QObject::tr("PAGADO CON TARJETA: $%1").arg(sale.cardAmount, 0, 'f', 2), 22);
    if (sale.paymentMethod == "mixto")
        line(small, QObject::tr("Total de la venta $%1 (otros medios $%2)").arg(sale.total(), 0, 'f', 2).arg(sale.total() - sale.cardAmount, 0, 'f', 2));
    painter.restore();
}

} // namespace

namespace TicketPrinter {

void printSaleTicket(const Sale &sale, const StoreConfig &config, QWidget *parentWidget) {
    QPrinter printer(QPrinter::HighResolution);
    // Ancho típico de rollo térmico 58/80mm; se puede ajustar en la config de impresora del SO.
    printer.setPageSize(QPageSize(QPageSize::A6));

    QPrintPreviewDialog preview(&printer, parentWidget);
    QObject::connect(&preview, &QPrintPreviewDialog::paintRequested, [&](QPrinter *p) {
        QPainter painter(p);
        drawTicket(painter, p, sale, config);
        if (sale.cardAmount > 0) { // tarjeta o mixto
            // Hoja corta aparte: el cliente se lleva el ticket, el vendedor solo el total pagado.
            const QPageLayout ticketLayout = p->pageLayout();
            p->setPageSize(QPageSize(QSizeF(ticketLayout.pageSize().size(QPageSize::Millimeter).width(), 45),
                                     QPageSize::Millimeter, QObject::tr("Comprobante")));
            p->newPage();
            drawCardReceipt(painter, p, sale, config);
            p->setPageLayout(ticketLayout); // la siguiente vista previa vuelve a empezar con el ticket
        }
    });
    preview.exec();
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
    QPrintPreviewDialog preview(&printer, parentWidget);
    QObject::connect(&preview, &QPrintPreviewDialog::paintRequested, [&](QPrinter *p) {
        QPainter painter(p);
        for (int i = 0; i < tables.size(); ++i) {
            if (i > 0) p->newPage();
            const QImage card = tableCard(tables[i], urls[i], config);
            QRect page = p->paperRect(QPrinter::DevicePixel).toRect();
            painter.drawImage(QRect(page.topLeft(), card.size().scaled(page.size(), Qt::KeepAspectRatio)), card);
        }
    });
    preview.exec();
}

void printVouchers(const QVector<Voucher> &vouchers, const StoreConfig &config, QWidget *parentWidget) {
    QPrinter printer(QPrinter::HighResolution);
    printer.setPageSize(QPageSize(QPageSize::A6)); // como el ticket; un vale por hoja
    QPrintPreviewDialog preview(&printer, parentWidget);
    QObject::connect(&preview, &QPrintPreviewDialog::paintRequested, [&](QPrinter *p) {
        QPainter painter(p);
        const qreal k = p->resolution() / 96.0;
        painter.scale(k, k);
        const int width = int(p->pageRect(QPrinter::DevicePixel).width() / k);
        QFont title("Monospace"), big("Monospace"), small("Monospace");
        title.setPixelSize(16);
        title.setBold(true);
        big.setPixelSize(26);
        big.setBold(true);
        small.setPixelSize(11);
        for (int n = 0; n < vouchers.size(); ++n) {
            const Voucher &v = vouchers[n];
            if (n > 0) p->newPage();
            int y = 10;
            auto line = [&](const QFont &font, const QString &text, int height) {
                painter.setFont(font);
                painter.drawText(QRect(0, y, width, height), Qt::AlignCenter | Qt::TextWordWrap, text);
                y += height;
            };
            line(title, config.storeName, 22);
            line(small, QObject::tr("VALE DE DESPENSA"), 18);
            line(big, v.percent ? QObject::tr("%1 % de descuento").arg(v.value, 0, 'g', 4) : QObject::tr("$%1").arg(v.value, 0, 'f', 2), 36);
            line(small, v.stackable ? QObject::tr("Acumulable con otras ofertas") : QObject::tr("Solo en productos sin oferta"), 16);
            line(small, QObject::tr("Un solo uso. No da cambio."), 22);
            const QImage barcode = BarcodeGenerator::generateCode39(v.code, 60, 2);
            const int w = qMin(width - 20, barcode.width());
            painter.drawImage(QRect((width - w) / 2, y, w, barcode.height() * w / barcode.width()), barcode);
        }
    });
    preview.exec();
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
    QPrinter &printer = kitchenPrinter();
    if (!printer.isValid()) return false; // no hay impresora instalada
    printer.setPageSize(QPageSize(QPageSize::A6));
    QPainter painter;
    if (!painter.begin(&printer)) return false;
    const qreal k = printer.resolution() / 96.0;
    painter.scale(k, k);
    const int width = int(printer.pageRect(QPrinter::DevicePixel).width() / k);
    QFont big("Monospace"), normal("Monospace");
    big.setPixelSize(18);
    big.setBold(true);
    normal.setPixelSize(13);
    int y = 10;
    auto line = [&](const QFont &font, const QString &text, int flags = Qt::AlignLeft) {
        painter.setFont(font);
        const QRect r = painter.boundingRect(QRect(0, y, width, 1000), flags | Qt::TextWordWrap, text);
        painter.drawText(r, flags | Qt::TextWordWrap, text);
        y += r.height() + 2;
    };
    line(big, QObject::tr("%1 · %2 comensales").arg(table.name).arg(table.guests), Qt::AlignCenter);
    line(normal, QObject::tr("Mesero: %1   %2").arg(table.waiterName, QDateTime::currentDateTime().toString("HH:mm")), Qt::AlignCenter);
    line(normal, "----------------------------------------", Qt::AlignCenter);
    if (items.isEmpty()) line(big, QObject::tr("MESA ABIERTA: preparar servicio"), Qt::AlignCenter);
    for (const TableItem &it : items) {
        line(big, QString("%1  %2").arg(it.quantity, 0, 'g', 6).arg(it.title));
        if (!it.note.isEmpty()) line(normal, "   -> " + it.note);
    }
    return painter.end();
}

} // namespace TicketPrinter
