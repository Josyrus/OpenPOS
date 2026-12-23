#pragma once
#include "../models/Sale.h"
#include <QVector>
#include <QDate>
#include <optional>
#include <QHash>

class SaleRepository {
public:
    // Sin conexión con la base central, la venta queda pendiente en la copia de esta caja.
    static bool create(Sale &sale);
    // Sube a la central las ventas hechas sin conexión, una por una; devuelve cuántas subió.
    static int uploadPending(QString *error);
    static QVector<Sale> salesForDay(const QDate &day, int userId = -1);
    // Lo cobrado en esta caja desde una fecha, por usuario.
    static QVector<SellerTotals> salesBySeller(const QDateTime &since);

    // Devoluciones
    static std::optional<Sale> findSale(int saleId); // con sus renglones y cómo se pagó; sin ella, nullopt
    // Con sus renglones, la más reciente primero: desde since y, si se da, antes de until. Como mucho MaxSales.
    static constexpr int MaxSales = 2000;
    static QVector<Sale> salesSince(const QDateTime &since, const QDateTime &until = {});
    static QHash<int, double> returnedQuantities(int saleId); // por producto, lo ya devuelto de esa venta
    // Solo de lo que hubo en esa venta y no se ha devuelto; calcula refund. Si el producto entró en un NxM, registra
    // la promoción completa (all: cada producto, el escaneado primero). Si no se puede, false y el motivo en error.
    static bool createReturn(ReturnRecord &ret, QString *error = nullptr, QVector<ReturnRecord> *all = nullptr);
    static bool previewReturn(const ReturnRecord &ret, QVector<ReturnRecord> *rows, QString *error); // lo mismo, sin guardar
    static QVector<ReturnRecord> allReturns(bool onlyUnnotified = false);
    static bool markReturnNotified(int returnId);

    // Cortes de caja
    static bool createCashCut(CashCut &cut);
    static QVector<CashCut> allCashCuts();
    static bool addCashMovement(CashMovement &m);
    static QVector<CashMovement> cashMovementsSince(const QDateTime &since); // de esta caja
    static QVector<CashMovement> allCashMovements(); // de todos los vendedores, el más reciente primero
    // Cuándo se abrió esta caja (contando el fondo) después de su último corte; sin valor = cerrada. Es de la
    // computadora, no del usuario: sigue abierta aunque cambie quien cobra.
    static std::optional<QDateTime> drawerOpenedAt();
    static bool isDrawerOpen(); // sin conexión con la central no se sabe: true, para poder vender
};
