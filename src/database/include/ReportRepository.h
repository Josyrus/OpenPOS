#pragma once
#include <QDate>
#include <QStringList>
#include <QVector>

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
    static QVector<QStringList> rows(Report report, const QDate &from, const QDate &to, QString *error); // vacío = falló
};
