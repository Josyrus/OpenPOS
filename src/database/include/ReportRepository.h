#pragma once
#include <QDate>
#include <QStringList>
#include <QVector>
#include "../../models/SaleUnit.h"

// Un producto que conviene resurtir. Cantidades en piezas, gramos o mililitros.
struct RestockItem {
    QString barcode, title, category;
    SaleUnit byWeight = ByPiece;
    double stock = 0, minStock = 0;
    double perDay = 0;    // lo vendido por día, ya sin lo devuelto; también lo que salió dentro de un compuesto
    double suggested = 0; // cuánto pedir
    double cost = 0;      // por unidad; 0 = no se sabe
    int supplierId = -1;  // -1 = sin proveedor
    QString supplier, supplierPhone, supplierNotes;
    double daysLeft() const { return perDay > 0 ? qMax(0.0, stock) / perDay : -1; } // -1 = no se vendió
};

// Reportes para el dueño, listos para un CSV: el primer renglón son los títulos, en el idioma de la pantalla.
// Montos con punto decimal y fechas aaaa-mm-dd: así Excel los suma y los ordena.
class ReportRepository {
public:
    enum Report {
        Daily,     // por día: tickets, vendido por medio de pago, devuelto y neto
        Products,  // cuánto se vendió y cuánto dejó cada producto, sin lo devuelto
        Customers, // quién compra más
        Sales,     // cada ticket
        Returns,
        Cuts,      // cortes de caja
        Inventory  // existencias de hoy y lo que valen; no usa las fechas
    };
    static QString title(Report report);
    static qint64 permission(Report report); // además de ver Estadísticas
    // Qué pedir para vender [days] días más al ritmo de esas fechas sin bajar del mínimo. Por proveedor: primero el del producto
    // que se acaba antes, y al final lo que no tiene; dentro de cada uno, lo que se acaba antes.
    // missing: también lo que está en 0 o en su mínimo aunque no haya con qué calcular cuánto pedir (suggested 0).
    static QVector<RestockItem> restock(const QDate &from, const QDate &to, int days, bool missing = false);
    // Lo que hay que pedirle a un proveedor (-1 = lo que no tiene), para mandárselo. Sin costos. Vacío = nada.
    static QString orderText(const QVector<RestockItem> &items, int supplierId, const QString &storeName);
    static QVector<QStringList> orderRows(const QVector<RestockItem> &items); // el pedido como tabla, sin costos
    static QVector<QStringList> restockRows(const QVector<RestockItem> &items); // para el CSV
    static QVector<QStringList> rows(Report report, const QDate &from, const QDate &to, QString *error); // vacío = falló
};
