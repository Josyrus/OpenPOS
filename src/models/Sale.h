#pragma once
#include <cmath>
#include "SaleUnit.h"
#include "Delivery.h"
#include <QString>
#include <QMap>
#include <QDateTime>
#include <QVector>

struct SaleItem {
    int productId = -1;
    QString title;          // snapshot del título al momento de la venta
    double quantity = 0.0;  // piezas o gramos
    double unitPrice = 0.0;
    double discount = 0.0;  // descuento en monto aplicado a esta línea
    SaleUnit byWeight = ByPiece; // no se guarda (al leer una venta sale del producto): para mostrar kg o litros y su precio
    int tableItemId = -1;   // solo en memoria: línea de la cuenta de una mesa que se cobra con esta venta
    QString diner;          // solo en memoria: quién la pidió desde su teléfono (cuentas separadas)
    QString category;       // no se guarda (al leer una venta es la actual del producto): promociones y comanda de barra
    double manualDiscount = -1; // solo en memoria: descuento puesto a mano (F6); -1 = no hay, se calcula solo
    QString note;           // para quien lo prepara, sale en la comanda de barra ("leche de almendra")
    QString components;     // no se guarda: "2 Pan, 0.050 kg Jamón", lo que lleva cada pieza de un compuesto (SaleRepository::loadComponents)
    int lotId = -1;         // de qué lote es, si se escaneó su etiqueta (se guarda); -1 = no se sabe, se descuenta del que vence antes
    QDate lotExpires;       // solo en memoria: para mostrarlo en el ticket en pantalla
    int promotionId = -1;   // promoción NxM en la que entró (se guarda): en una devolución se regresa completa
    // Solo en memoria. Vacío = unitPrice fijo (sin mayoreo, cuenta de una mesa o pedido ya acordado).
    QMap<double, double> wholesale; // Product::wholesale
    double listPrice = 0.0;         // con mayoreo: el precio normal, porque unitPrice cambia con la cantidad
    // Precio llevando esa cantidad del producto: el más bajo de los que alcanza, nunca más que el normal.
    double priceFor(double total) const {
        if (wholesale.isEmpty()) return unitPrice;
        double price = listPrice;
        for (auto it = wholesale.cbegin(); it != wholesale.cend(); ++it)
            if (it.key() <= total + 1e-6) price = qMin(price, it.value()); // 1e-6: gramos calculados desde un importe
        return price;
    }
    double unitCost = 0.0; // costo al venderse. 0 = al guardar la venta se toma el del producto
    // A centavos: por peso (0.347 kg × $23.50) daría 8.1545 y el corte no cuadraría con los tickets.
    double subtotal() const { return std::round((quantity * unitPrice - discount) * 100) / 100; }
};

struct Sale {
    int id = -1;
    QDateTime timestamp;
    int userId = -1;
    QString sellerName;      // snapshot
    QString storeDescription; // snapshot de descripción de tienda al momento del ticket
    QVector<SaleItem> items;
    double totalDiscount = 0.0;
    QString uuid;            // identifica la venta: subir dos veces una hecha sin conexión no la duplica
    int customerId = -1;     // a quién se le cobra lo fiado; -1 = público en general
    QString customerName;    // snapshot; vacío = público en general
    QString customerRfc;     // solo para el ticket impreso: no se guarda
    QString customerNumber;  // solo para el ticket impreso: no se guarda
    QString paymentMethod = "efectivo"; // "efectivo", "tarjeta", "mixto" (varios medios), "transferencia" (QR o SPEI), "vales" o "fiado"
    double cardAmount = 0.0;  // lo pagado con tarjeta
    double valeAmount = 0.0;  // lo pagado con vales externos (despensa, gobierno, otras tiendas); no dan cambio
    double transferAmount = 0.0; // lo pagado por transferencia
    double creditAmount = 0.0; // lo fiado: se suma al saldo del cliente (Customer::balance)
                              // el resto (total - tarjeta - vales - transferencia - fiado) fue en efectivo y va a la caja
    double customerBalance = 0.0; // solo para el ticket recién cobrado: lo que el cliente queda debiendo
    QString cardReference;    // número de operación de lo cobrado en la terminal integrada; vacío = cobro manual
    double cashReceived = 0.0; // solo para el ticket: con cuánto pagó en efectivo (el cambio no se guarda)
    QString orderName;       // para la comanda de barra: a nombre de quién se entrega
    bool takeaway = false;   // para la comanda de barra: para llevar; si no, se consume aquí
    Delivery delivery;       // a domicilio: sale además el ticket del repartidor
    int orderId = -1;        // solo en memoria: pedido que se completa con esta venta
    int tableSession = -1;   // solo en memoria: visita (mesa) cuya cuenta paga; las líneas sin tableItemId se suman a esa cuenta
    bool pending = false;    // solo en memoria: hecha sin conexión y sin subir; su id es de la copia local y cambia al subirla
    // Solo para el ticket (SaleRepository::loadCancellation): cuándo y quién lo canceló por completo, y lo reembolsado.
    QDateTime cancelledAt;   // sin valor = no está cancelado
    QString cancelledBy;
    double refunded = 0.0;
    bool reprint = false;    // solo para el ticket: sale marcado como reimpresión
    // Solo para el ticket (RestaurantRepository::loadTable): la mesa cuya cuenta pagó. Vacío = no fue de una mesa.
    QString tableName;
    QString waiterName;
    int guests = 0;
    QString voucherCode;     // vale de un solo uso aplicado (ya repartido en los descuentos de las líneas); se marca usado al guardar

    double total() const {
        double t = 0.0;
        for (const auto &it : items) t += it.subtotal();
        return t;
    }
};

struct ReturnRecord {
    int id = -1;
    int saleId = -1;
    int productId = -1;
    QString productTitle;
    double quantity = 0.0;
    QString reason;
    int userId = -1;
    QString sellerName;
    QDateTime timestamp;
    bool adminNotified = false;
    int lotId = -1;      // solo en memoria: el lote de la etiqueta que se escaneó; -1 = el que diga la venta
    bool defect = true;  // solo en memoria: por falla (plazo de ley) o por la política de la tienda; va al inicio del motivo
    bool restock = true; // vuelve al inventario; false = merma (dañado, caducado)
    double credited = 0.0; // solo en memoria: de refund, lo que se le descontó de su saldo por ser una venta fiada; no se le entrega
    double refund = 0.0; // lo que se pagó por esas piezas en la venta (con descuentos, 2x1 y vale)
    // Solo en memoria: cómo se reembolsa. "efectivo" sale todo de la caja; "tarjeta", "transferencia" o "vales", nada.
    // Vacío: en efectivo la parte que se pagó en efectivo (el teléfono, que no pregunta).
    QString refundMethod;
};

// Un producto del ticket (sus renglones juntos) contra lo que se ha devuelto de él.
struct TicketLine {
    int productId = -1;
    QString title;
    SaleUnit byWeight = ByPiece;
    double sold = 0.0, returned = 0.0; // sold 0 = se devolvió algo que no está en el ticket
    double paid = 0.0, refunded = 0.0;
};

// Lo vendido de un producto en un periodo, ya sin lo devuelto. Sin producto ("Varios"), todos juntos con productId -1.
struct ProductProfit {
    int productId = -1;
    QString title;
    double sold = 0.0;     // de lo que se sabe el costo
    double cost = 0.0;
    double uncosted = 0.0; // vendido sin saber su costo: no entra en la ganancia
    double quantity = 0.0; // piezas o gramos
    double profit() const { return sold - cost; }
};

// Lo que cobró un usuario en el turno de una caja, por medio de pago.
struct SellerTotals {
    QString sellerName;
    double cash = 0.0, card = 0.0, transfer = 0.0, vale = 0.0, credit = 0.0;
    double total() const { return cash + card + transfer + vale + credit; }
};

// Corte de una caja (computadora): junta lo de todos los que cobraron en ella desde que se abrió.
struct CashCut {
    int id = -1;
    int userId = -1;            // quien hizo el corte
    QString sellerName;
    QString registerName;       // la caja; vacío en los cortes de antes, que eran por usuario
    QString sellers;            // "Ana: $500.00 · Beto: $120.00": lo vendido por cada quien, como quedó al cortar
    QDateTime timestamp;
    double systemTotal = 0.0;   // ventas en efectivo desde que se abrió la caja
    double openingTotal = 0.0;  // fondo contado al abrir la caja
    double cashIn = 0.0;        // entradas de efectivo registradas (con motivo)
    double cashOut = 0.0;       // salidas de efectivo registradas (con motivo)
    double countedTotal = 0.0;  // lo que se contó físicamente
    double difference = 0.0;    // countedTotal - expectedCash()
    double expectedCash() const { return openingTotal + systemTotal + cashIn - cashOut; } // lo que debe haber en la caja
    double cardTotal = 0.0;     // cobrado con tarjeta: no está en la caja
    double transferTotal = 0.0; // cobrado por transferencia: tampoco
    double valeTotal = 0.0;     // cobrado con vales externos: se cuentan aparte del efectivo
    double creditTotal = 0.0;   // vendido fiado: no se ha cobrado
    double total() const { return systemTotal + cardTotal + transferTotal + valeTotal + creditTotal; }
    QString notes;
    // Solo para el corte impreso (SaleRepository::loadShift). Sin openedAt no se sabe (cortes viejos, por usuario).
    QDateTime openedAt;
    int salesCount = 0;
    int firstSale = -1, lastSale = -1; // números de venta de esta caja
    double discounts = 0.0;
    double paidCard = 0.0, paidTransfer = 0.0; // abonos de clientes: no son ventas, pero están en la terminal y en el banco (los de efectivo son entradas)
};

// Dinero que entra o sale de la caja sin ser venta. "apertura": el fondo que se contó al abrirla tras un corte.
struct CashMovement {
    int id = -1;
    int userId = -1;
    QString sellerName;
    QDateTime timestamp;
    QString kind; // "apertura", "entrada" o "salida"
    double amount = 0.0;
    QString reason;
};
