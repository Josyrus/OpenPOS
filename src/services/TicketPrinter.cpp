#include "include/TicketPrinter.h"
#include <QPrinter>
#include <QPrintDialog>
#include <QPrintPreviewDialog>
#include <QPainter>
#include <QImage>
#include <QFont>
#include <QPageSize>

namespace {

void drawTicket(QPainter &painter, QPrinter *printer, const Sale &sale, const StoreConfig &config) {
    painter.save();
    // Las medidas de abajo están en px de pantalla (96 por pulgada); la impresora usa ~1200 dpi.
    const qreal k = printer->resolution() / 96.0;
    painter.scale(k, k);
    int y = 10;
    int width = int(printer->pageRect(QPrinter::DevicePixel).width() / k);

    // Logo en blanco y negro (si existe)
    if (!config.logoPath.isEmpty()) {
        QImage logo(config.logoPath);
        if (!logo.isNull()) {
            QImage bw = logo.convertToFormat(QImage::Format_Grayscale8);
            int logoW = qMin(width - 20, 200);
            int logoH = bw.height() * logoW / qMax(1, bw.width());
            painter.drawImage(QRect((width - logoW) / 2, y, logoW, logoH), bw);
            y += logoH + 10;
        }
    }

    // En píxeles, no puntos: un tamaño en puntos ya crece con los dpi y se escalaría dos veces.
    QFont titleFont("Monospace"), normalFont("Monospace"), smallFont("Monospace");
    titleFont.setPixelSize(16);
    titleFont.setBold(true);
    normalFont.setPixelSize(12);
    smallFont.setPixelSize(11);

    painter.setFont(titleFont);
    painter.drawText(QRect(0, y, width, 20), Qt::AlignCenter, config.storeName);
    y += 22;

    painter.setFont(smallFont);
    if (!config.contactInfo.isEmpty()) {
        painter.drawText(QRect(0, y, width, 16), Qt::AlignCenter, config.contactInfo);
        y += 16;
    }
    painter.drawText(QRect(0, y, width, 16), Qt::AlignCenter,
                      sale.timestamp.toString("dd/MM/yyyy HH:mm"));
    y += 16;
    painter.drawText(QRect(0, y, width, 16), Qt::AlignCenter,
                      QString("Vendedor: %1").arg(sale.sellerName));
    y += 16;
    if (!sale.customerName.isEmpty()) {
        painter.drawText(QRect(0, y, width, 16), Qt::AlignCenter, QString("Cliente: %1").arg(sale.customerName));
        y += 16;
        if (!sale.customerRfc.isEmpty()) {
            painter.drawText(QRect(0, y, width, 16), Qt::AlignCenter, QString("RFC: %1").arg(sale.customerRfc));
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
        QString qtyStr = item.byWeight ? QString::number(item.quantity / 1000, 'f', 3) + " kg"
                         : item.quantity == qRound(item.quantity) ? QString::number(item.quantity, 'f', 0)
                                                                  : QString::number(item.quantity, 'f', 3);
        QString priceStr = item.byWeight ? QString::number(item.unitPrice * 1000, 'f', 2) + "/kg"
                                         : QString::number(item.unitPrice, 'f', 2);
        QString line2 = QString("  %1 x $%2 = $%3")
                             .arg(qtyStr, priceStr)
                             .arg(item.quantity * item.unitPrice, 0, 'f', 2); // sin descuento: va abajo en "Descuento"
        painter.drawText(QRect(0, y, width, 16), Qt::AlignLeft, line2);
        y += 16;
    }

    painter.drawText(QRect(0, y, width, 16), Qt::AlignCenter, "----------------------------------------");
    y += 18;

    if (sale.totalDiscount > 0) {
        painter.drawText(QRect(0, y, width, 16), Qt::AlignRight,
                          QString("Descuento: -$%1").arg(sale.totalDiscount, 0, 'f', 2));
        y += 16;
    }

    painter.setFont(titleFont);
    painter.drawText(QRect(0, y, width, 20), Qt::AlignRight,
                      QString("TOTAL: $%1").arg(sale.total(), 0, 'f', 2));
    y += 22;
    painter.setFont(smallFont);
    if (sale.paymentMethod == "mixto") {
        painter.drawText(QRect(0, y, width, 16), Qt::AlignRight,
                          QString("Efectivo: $%1").arg(sale.total() - sale.cardAmount, 0, 'f', 2));
        y += 16;
        painter.drawText(QRect(0, y, width, 16), Qt::AlignRight, QString("Tarjeta: $%1").arg(sale.cardAmount, 0, 'f', 2));
    } else {
        painter.drawText(QRect(0, y, width, 16), Qt::AlignRight,
                          sale.paymentMethod == "tarjeta" ? "Pagado con tarjeta" : "Pagado en efectivo");
    }
    const double cashPart = sale.total() - sale.cardAmount;
    if (sale.cashReceived - cashPart >= 0.005) {
        y += 16;
        painter.drawText(QRect(0, y, width, 16), Qt::AlignRight, QString("Recibido: $%1").arg(sale.cashReceived, 0, 'f', 2));
        y += 16;
        painter.drawText(QRect(0, y, width, 16), Qt::AlignRight,
                          QString("Cambio: $%1").arg(sale.cashReceived - cashPart, 0, 'f', 2));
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
    line(small, "COMPROBANTE DE PAGO CON TARJETA");
    line(small, "(copia del vendedor)");
    line(small, sale.timestamp.toString("dd/MM/yyyy HH:mm") + (sale.id > 0 ? QString("  Venta #%1").arg(sale.id) : QString()));
    line(small, "Vendedor: " + sale.sellerName);
    if (!sale.customerName.isEmpty()) line(small, "Cliente: " + sale.customerName);
    y += 4;
    line(bold, QString("PAGADO CON TARJETA: $%1").arg(sale.cardAmount, 0, 'f', 2), 22);
    if (sale.paymentMethod == "mixto")
        line(small, QString("Total de la venta $%1 (efectivo $%2)").arg(sale.total(), 0, 'f', 2).arg(sale.total() - sale.cardAmount, 0, 'f', 2));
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
                                     QPageSize::Millimeter, "Comprobante"));
            p->newPage();
            drawCardReceipt(painter, p, sale, config);
            p->setPageLayout(ticketLayout); // la siguiente vista previa vuelve a empezar con el ticket
        }
    });
    preview.exec();
}

} // namespace TicketPrinter
