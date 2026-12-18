#pragma once
#include "../models/Sale.h"
#include "../models/StoreConfig.h"
#include "../models/Restaurant.h"
#include "../models/Promotion.h"
#include <QWidget>

// Genera e imprime el ticket de venta en una impresora térmica (o cualquier
// impresora del sistema/PDF). El logo se dibuja en blanco y negro, igual que
// en el resto del POS.
namespace TicketPrinter {
    // El logo como sale en el ticket: en grises y lo transparente en blanco (como el papel). Nulo si no se puede leer.
    QImage logo(const QString &path);
    // Muestra un diálogo de vista previa de impresión y permite imprimir el ticket.
    void printSaleTicket(const Sale &sale, const StoreConfig &config, QWidget *parentWidget = nullptr);
    // Comanda para cocina, directo a la impresora predeterminada (sin diálogo: llega desde el teléfono del mesero).
    // Sin productos es el aviso de mesa abierta con sus comensales. false si no hay impresora o falló.
    bool printKitchenOrder(const DiningTable &table, const QVector<TableItem> &items);
    // Busca la impresora de comandas por adelantado (tarda ~1 s), para que la primera comanda no haga esperar.
    void prepareKitchenPrinter();
    // Tarjeta para cada mesa: QR del wifi de clientes y QR de su menú (urls en el mismo orden que tables).
    void printTableCards(const QVector<DiningTable> &tables, const QStringList &urls, const StoreConfig &config, QWidget *parentWidget);
    // Vales de despensa, uno por hoja, con su código de barras para escanearlo en Ventas.
    void printVouchers(const QVector<Voucher> &vouchers, const StoreConfig &config, QWidget *parentWidget);
    // Una de esas tarjetas, del tamaño de una hoja A6 a 300 ppp.
    QImage tableCard(const DiningTable &table, const QString &url, const StoreConfig &config);
}
