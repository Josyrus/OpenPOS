#pragma once
#include <QObject>
#include <QString>
#include <QStringList>

// Textos propios de OpenPOS que se guardan en la base. Se guardan siempre igual (en español), sin importar el idioma:
// así cada caja los ve en el suyo y las estadísticas los cuentan juntos. show*: de la base a la pantalla; save*: al revés.
// Lo que escribe la gente no está en estas listas y pasa sin cambios.
namespace StoredText {
struct Phrase {
    const char *saved; // no cambiar: es lo que ya está en las bases
    const char *key;
};
inline constexpr Phrase Roles[] = {
    {"Gerente", QT_TRANSLATE_NOOP("QObject", "perm_manager")},
    {"Vendedor", QT_TRANSLATE_NOOP("QObject", "common_cashier")},
    {"Mesero", QT_TRANSLATE_NOOP("QObject", "perm_waiter")},
    {"Recepcionista", QT_TRANSLATE_NOOP("QObject", "perm_host")},
    {"Cocinero", QT_TRANSLATE_NOOP("QObject", "perm_cook")},
};
inline constexpr Phrase Reasons[] = {
    {"Caducado", QT_TRANSLATE_NOOP("QObject", "returns_expired")},
    {"Dañado", QT_TRANSLATE_NOOP("QObject", "returns_damaged")},
    {"Error de cobro", QT_TRANSLATE_NOOP("QObject", "returns_charge_error")},
    {"Otro", QT_TRANSLATE_NOOP("QObject", "common_other")},
    {"Ticket cancelado completo", QT_TRANSLATE_NOOP("QObject", "returns_whole_receipt_canceled")},
    {"Merma o producto dañado", QT_TRANSLATE_NOOP("QObject", "stock_waste_damaged_product")},
    {"Producto caducado", QT_TRANSLATE_NOOP("QObject", "stock_expired_product")},
    {"Uso interno", QT_TRANSLATE_NOOP("QObject", "stock_internal_use")},
    {"Traspaso a otra tienda", QT_TRANSLATE_NOOP("QObject", "stock_transfer_another_store")},
    {"Robo o faltante", QT_TRANSLATE_NOOP("QObject", "stock_theft_shortage")},
    {"Compra a proveedor", QT_TRANSLATE_NOOP("QObject", "stock_purchase_supplier")},
    {"Traspaso de otra tienda", QT_TRANSLATE_NOOP("QObject", "stock_transfer_from_store")},
    {"Sobrante en el conteo", QT_TRANSLATE_NOOP("QObject", "stock_surplus_found_count")},
    {"Ajuste al editar el producto", QT_TRANSLATE_NOOP("QObject", "products_adjustment_editing_product")},
    {"Importación de productos", QT_TRANSLATE_NOOP("QObject", "products_product_import")},
};
// Con esto empieza un motivo que lleva algo más detrás; la clave tiene %1.
inline constexpr const char *Defect = "Falla: ", *Policy = "Política de la tienda: ";
inline constexpr const char *ComponentOf = "Componente de ", *ReturnOfSale = "Devolución de la venta #";
inline constexpr const char *PaymentOf = "Abono de ";
inline constexpr Phrase Prefixes[] = {
    {Defect, QT_TRANSLATE_NOOP("QObject", "returns_reason_defect")},
    {Policy, QT_TRANSLATE_NOOP("QObject", "returns_reason_policy")},
    {ComponentOf, QT_TRANSLATE_NOOP("QObject", "products_component")},
    {ReturnOfSale, QT_TRANSLATE_NOOP("QObject", "returns_cash_out_reason")},
    {PaymentOf, QT_TRANSLATE_NOOP("QObject", "credit_cash_in_reason")},
};

template <size_t N> QString show(const Phrase (&list)[N], const QString &saved) {
    for (const Phrase &p : list)
        if (saved == QString::fromUtf8(p.saved)) return QObject::tr(p.key);
    return saved;
}
template <size_t N> QString save(const Phrase (&list)[N], const QString &shown) {
    for (const Phrase &p : list)
        if (shown == QObject::tr(p.key)) return QString::fromUtf8(p.saved);
    return shown;
}

inline QString showRole(const QString &saved) { return show(Roles, saved); }
inline QString saveRole(const QString &shown) { return save(Roles, shown.simplified()); }
inline QString saveReason(const QString &shown) { return save(Reasons, shown); }
// Un motivo puede traer varias partes: "Falla: Dañado — se rompió", "Uso interno · Componente de Combo".
inline QString showReason(const QString &saved) {
    for (const Phrase &p : Prefixes)
        if (const QString prefix = QString::fromUtf8(p.saved); saved.startsWith(prefix))
            return QObject::tr(p.key).arg(showReason(saved.mid(prefix.size())));
    for (const QString &separator : {QStringLiteral(" — "), QStringLiteral(" · ")})
        if (const qsizetype at = saved.indexOf(separator); at >= 0)
            return showReason(saved.left(at)) + separator + showReason(saved.mid(at + separator.size()));
    return show(Reasons, saved);
}
}
