#pragma once
#include "../models/Sale.h"
#include <QVector>
#include <QDate>
#include <optional>
#include <QHash>

class SaleRepository {
public:
    // Sin conexión con la base central, la venta queda pendiente en la copia de esta caja.
    // Con sale.orderId o sale.tableSession, cierra también el pedido o la cuenta de la mesa: todo o nada. *closeFailed = true si
    // fue eso lo que falló (p. ej. ya se cobró en otra caja). Sin conexión no se pueden cerrar: solo queda la venta pendiente.
    static bool create(Sale &sale, bool *closeFailed = nullptr);
    // Ventas de otro programa, todas o ninguna: no mueven existencias ni entran en los cortes. Devuelve cuántas agregó
    // (las que ya estaban, por su uuid, no cuentan), o -1 con el motivo en error.
    static int importHistory(QVector<Sale> &sales, QString *error);
    // Sube a la central las ventas hechas sin conexión, una por una; devuelve cuántas subió.
    static int uploadPending(QString *error); // una que falla no detiene a las demás; *error es el de la última que falló
    static QVector<Sale> salesForDay(const QDate &day, int userId = -1);
    // Lo cobrado en esta caja desde una fecha, por usuario.
    static QVector<SellerTotals> salesBySeller(const QDateTime &since);
    // Por producto, de todas las cajas, el que más dejó primero. Los dos días cuentan completos.
    static QVector<ProductProfit> profits(const QDate &from, const QDate &to);

    // Devoluciones
    static bool exists(const QString &uuid); // también entre las que faltan subir
    static std::optional<Sale> findSale(int saleId); // con sus renglones y cómo se pagó; sin ella, nullopt
    // Con sus renglones, la más reciente primero: desde since y, si se da, antes de until. Como mucho MaxSales.
    static constexpr int MaxSales = 2000;
    static QVector<Sale> salesSince(const QDateTime &since, const QDateTime &until = {});
    static void loadComponents(QVector<SaleItem> &items); // llena SaleItem::components con los de hoy; lo ya buscado no se repite
    static QHash<int, double> returnedQuantities(int saleId); // por producto, lo ya devuelto de esa venta
    // Solo de lo que hubo en esa venta y no se ha devuelto; calcula refund. Si el producto entró en un NxM, registra
    // la promoción completa (all: cada producto, el escaneado primero). Si no se puede, false y el motivo en error.
    static bool createReturn(ReturnRecord &ret, QString *error = nullptr, QVector<ReturnRecord> *all = nullptr);
    static bool previewReturn(const ReturnRecord &ret, QVector<ReturnRecord> *rows, QString *error); // lo mismo, sin guardar
    // Cancelar el ticket: devuelve de una vez todo lo que le queda, también lo cobrado como "Varios", todo o nada.
    // De ret se usan la venta, el tipo, el destino, el motivo y el reembolso. rows: lo que se registró, por producto.
    static bool cancelSale(const ReturnRecord &ret, QVector<ReturnRecord> *rows, QString *error);
    static bool previewCancel(const ReturnRecord &ret, QVector<ReturnRecord> *rows, QString *error); // lo mismo, sin guardar
    static QVector<ReturnRecord> allReturns(bool onlyUnnotified = false, int saleId = 0); // saleId: solo las de esa venta
    // Los productos de la venta, en el orden del ticket, con lo devuelto en returns (que deben ser de esa venta).
    static QVector<TicketLine> compareWithReturns(const Sale &sale, const QVector<ReturnRecord> &returns);
    // Si ya se devolvió todo lo de sale, llena cancelledAt, cancelledBy y refunded, para que su ticket salga cancelado.
    static void loadCancellation(Sale &sale);
    static bool markReturnNotified(int returnId);

    // Cortes de caja
    static bool createCashCut(CashCut &cut);
    static QVector<CashCut> allCashCuts(int limit = -1, int offset = 0); // el más reciente primero; limit -1 = todos
    static void loadShift(CashCut &cut); // para el corte impreso: cuándo se abrió la caja y sus ventas hasta el corte
    static int cashCutCount();
    static bool addCashMovement(CashMovement &m);
    static QVector<CashMovement> cashMovementsSince(const QDateTime &since); // de esta caja
    static QVector<CashMovement> allCashMovements(); // de todos los vendedores, el más reciente primero
    // Cuándo se abrió esta caja (contando el fondo) después de su último corte; sin valor = cerrada. Es de la
    // computadora, no del usuario: sigue abierta aunque cambie quien cobra.
    static std::optional<QDateTime> drawerOpenedAt();
    static bool isDrawerOpen(); // sin conexión con la central no se sabe: true, para poder vender
};
