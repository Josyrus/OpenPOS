#pragma once
#include "../models/Sale.h"
#include "../models/StoreConfig.h"
#include "../models/Restaurant.h"
#include "../models/Promotion.h"
#include "../models/Order.h"
#include "../models/Customer.h"
#include <QWidget>
#include <functional>
#include <memory>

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
    // Comprobante de un abono: customer ya trae el saldo que quedó; method es el texto que se muestra.
    void printCustomerPayment(const Customer &customer, double amount, const QString &method, const QString &userName, const StoreConfig &config,
                              QWidget *parentWidget = nullptr);
    // Abre el cajón de dinero conectado a la impresora del ticket (ESC/POS). false si no hay impresora elegida o no se
    // pudo enviar; que el cajón abrió de verdad no se puede saber. [pin] 2 o 5; 0 = el de Configuración (QSettings
    // ticket/drawerPin; sin elegir, los dos).
    bool openDrawer(int pin = 0);
    // Lo mismo y el ticket, en un solo trabajo y sin el controlador: como dos trabajos, el ticket espera a que termine el del
    // cajón. Solo ESC/POS. false si no se pudo enviar (ni cajón ni ticket).
    bool openDrawerAndPrint(const Sale &sale, const StoreConfig &config);
    // El mismo ticket sobre [printer] ya elegida, sin diálogos. false si no se pudo.
    bool paintSaleTicket(QPrinter &printer, const Sale &sale, const StoreConfig &config);
    // El ticket dibujado como saldría en el rollo, a 203 ppp (la resolución de las térmicas), sin buscar impresoras.
    QImage previewSaleTicket(const Sale &sale, const StoreConfig &config);
    // "Cincuenta y cinco pesos 00/100 M.N."; sale bajo el total cuando la app está en español.
    QString amountInWords(double amount);
    // Corte de caja con lo de SaleRepository::loadShift y dónde firmar. blind: sin lo que deje deducir el efectivo esperado.
    void printCashCut(const CashCut &cut, const StoreConfig &config, bool blind, QWidget *parentWidget = nullptr);
    bool paintCashCut(QPrinter &printer, const CashCut &cut, const StoreConfig &config, bool blind);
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
    // Restaurante: la misma comanda con todo lo de una venta de mostrador, a la impresora de cocina (como printKitchenOrder).
    bool printCounterOrder(const Sale &sale);
    // Busca las impresoras y prepara la impresión directa por adelantado, sin detener la pantalla, para que el primer ticket o comanda no haga esperar.
    void preparePrinter(QWidget *context);
    // Un QPrinter listo sin buscar en la red: el último de ese tipo de documento (QSettings print/<kind>), la predeterminada o una de las encontradas.
    std::unique_ptr<QPrinter> createPrinter(const QString &kind = QString());
    QStringList knownPrinters(); // las de la última búsqueda; vacío si aún no termina la primera
    // Busca las impresoras instaladas en otro hilo (tarda ~1 s) y se las da a [done] en el de la pantalla. Si [context] se cierra antes, no la llama.
    void findPrinters(QWidget *context, const std::function<void(const QStringList &)> &done);
    // Tarjeta para cada mesa: QR del wifi de clientes y QR de su menú (urls en el mismo orden que tables).
    void printTableCards(const QVector<DiningTable> &tables, const QStringList &urls, const StoreConfig &config, QWidget *parentWidget);
    // Vales de despensa, uno por hoja, con su código de barras para escanearlo en Ventas.
    void printVouchers(const QVector<Voucher> &vouchers, const StoreConfig &config, QWidget *parentWidget);
    // Una de esas tarjetas, del tamaño de una hoja A6 a 300 ppp.
    QImage tableCard(const DiningTable &table, const QString &url, const StoreConfig &config);
}
