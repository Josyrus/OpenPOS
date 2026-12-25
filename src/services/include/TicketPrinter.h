#pragma once
#include "../models/Sale.h"
#include "../models/StoreConfig.h"
#include "../models/Restaurant.h"
#include "../models/Promotion.h"
#include "../models/Order.h"
#include <QWidget>

class QPrinter;
struct StockEntry; // sin incluir Product.h: su nombre choca con la columna Product de OrdersWidget

// Genera e imprime el ticket de venta en una impresora térmica (o cualquier
// impresora del sistema/PDF). El logo se dibuja en blanco y negro, igual que
// en el resto del POS.
namespace TicketPrinter {
    // El logo como sale en el ticket: en grises y lo transparente en blanco (como el papel). Nulo si no se puede leer.
    QImage logo(const QString &path);
    // Los tickets, pedidos, vales y comandas salen en rollo de 80 mm, 58 u otro ancho (QSettings ticket/paper), del largo
    // de su contenido.
    inline constexpr int MinPaper = 40, MaxPaper = 210;
    // Directo a la impresora elegida en Configuración (QSettings ticket/printer); sin elegir, con la ventana de imprimir (PrintDialog).
    void printSaleTicket(const Sale &sale, const StoreConfig &config, QWidget *parentWidget = nullptr);
    // Abre el cajón de dinero conectado a la impresora del ticket (ESC/POS). false si no hay impresora elegida o no se
    // pudo enviar; que el cajón abrió de verdad no se puede saber.
    bool openDrawer();
    // El mismo ticket sobre [printer] ya elegida, sin diálogos. false si no se pudo.
    bool paintSaleTicket(QPrinter &printer, const Sale &sale, const StoreConfig &config);
    // El ticket dibujado como saldría en el rollo, a 203 ppp (la resolución de las térmicas), sin buscar impresoras.
    QImage previewSaleTicket(const Sale &sale, const StoreConfig &config);
    // Pedido de un cliente: sale como COTIZACIÓN si algún precio sigue por acordar, si no como PEDIDO.
    void printOrder(const Order &order, const StoreConfig &config, QWidget *parentWidget = nullptr);
    // Comprobante de una entrada o salida de inventario: los movimientos de un mismo folio.
    void printStockEntries(const QVector<StockEntry> &entries, const StoreConfig &config, QWidget *parentWidget = nullptr);
    // Comanda para cocina, directo a la de Configuración (QSettings kitchen/printer) o la predeterminada (sin diálogo: llega desde el teléfono del mesero).
    // Sin productos es el aviso de mesa abierta con sus comensales. false si no hay impresora o falló.
    bool printKitchenOrder(const DiningTable &table, const QVector<TableItem> &items);
    // Comanda de la barra (modo tienda): lo de la venta que está en esas categorías, con el número del ticket del cliente.
    // A la impresora de Configuración → Impresora (QSettings bar/printer); sin elegir, la del ticket; sin ninguna, con la ventana
    // de imprimir y su vista previa.
    // Sin nada que preparar no imprime. false si había algo y no se pudo.
    bool printBarOrder(const Sale &sale, const QStringList &categories, QWidget *parentWidget = nullptr);
    bool paintBarOrder(QPrinter &printer, const Sale &sale, const QStringList &categories, int paper = 0); // mm; 0 = el de Configuración
    // Busca la impresora de comandas por adelantado (tarda ~1 s), para que la primera comanda no haga esperar.
    void prepareKitchenPrinter();
    // Tarjeta para cada mesa: QR del wifi de clientes y QR de su menú (urls en el mismo orden que tables).
    void printTableCards(const QVector<DiningTable> &tables, const QStringList &urls, const StoreConfig &config, QWidget *parentWidget);
    // Vales de despensa, uno por hoja, con su código de barras para escanearlo en Ventas.
    void printVouchers(const QVector<Voucher> &vouchers, const StoreConfig &config, QWidget *parentWidget);
    // Una de esas tarjetas, del tamaño de una hoja A6 a 300 ppp.
    QImage tableCard(const DiningTable &table, const QString &url, const StoreConfig &config);
}
