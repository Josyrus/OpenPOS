#pragma once
#include "../models/Sale.h"
#include <QVector>
#include <QDate>

class SaleRepository {
public:
    // Sin conexión con la base central, la venta queda pendiente en la copia de esta caja.
    static bool create(Sale &sale);
    // Sube a la central las ventas hechas sin conexión, una por una; devuelve cuántas subió.
    static int uploadPending(QString *error);
    static QVector<Sale> salesForDay(const QDate &day, int userId = -1);
    // Lo cobrado por un vendedor desde una fecha en "efectivo" (lo que debe haber en caja) o con "tarjeta"
    static double totalSalesSince(int userId, const QDateTime &since, const QString &paymentMethod = "efectivo");

    // Devoluciones
    static bool createReturn(ReturnRecord &ret);
    static QVector<ReturnRecord> allReturns(bool onlyUnnotified = false);
    static bool markReturnNotified(int returnId);

    // Cortes de caja
    static bool createCashCut(CashCut &cut);
    static QVector<CashCut> allCashCuts();
    // Última fecha/hora de corte de un vendedor (para calcular ventas desde el último corte)
    static QDateTime lastCutTimestamp(int userId);
};
