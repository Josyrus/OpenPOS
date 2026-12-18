#pragma once
#include <optional>
#include "../models/Promotion.h"
#include "../models/Sale.h"
#include "../models/User.h"
#include <QVector>

class PromotionRepository {
public:
    static QVector<Promotion> all();                   // las más nuevas primero
    static QVector<Promotion> activeOn(const QDate &day);
    static QString validate(const Promotion &p);       // vacío si es válida, si no el motivo
    static bool save(Promotion &p);                    // id < 0 = nueva
    static bool remove(int id, const User &by);        // queda en la bitácora de borrados

    // Aplica las promociones y el vale sobre los descuentos que ya traen las líneas (los del cliente o puestos a mano).
    // Por línea gana el mayor descuento, no se suman. Devuelve lo que descontó el vale.
    static double apply(QVector<SaleItem> &items, const QVector<Promotion> &promos, const std::optional<Voucher> &voucher);

    static QVector<Voucher> createVouchers(int count, bool percent, double value, bool stackable); // vacío si falló
    static QVector<Voucher> allVouchers();             // los más nuevos primero
    static std::optional<Voucher> findVoucher(const QString &code);
};
