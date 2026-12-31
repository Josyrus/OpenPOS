#pragma once
#include "../models/Product.h"
#include <QVector>
#include <optional>

class QSqlDatabase;

// Lotes de los productos que caducan (Product::expiryDays). Lo que queda de cada uno se calcula de las existencias,
// suponiendo que primero sale lo que vence antes; las ventas y devoluciones solo los tocan si se escaneó la etiqueta de un lote.
class LotRepository {
public:
    static QVector<ProductLot> all(); // con existencias, lo que vence antes primero; al final lo que no tiene fecha
    static QVector<ProductLot> expiring(const QDate &today); // vencidos, o que vencen dentro de los días de aviso de su producto
    // Corrige fecha, número o cantidad de un lote; sin id le pone fecha a lo que no tenía. Cantidad 0 = ya no queda.
    static bool save(const ProductLot &lot);

    // Etiqueta propia de un lote: ProductRepository::findByBarcode la encuentra y deja el lote en Product::scannedLot.
    static QString labelCode(int lotId) { return "LOTE" + QString::number(lotId); }
    static int fromLabel(const QString &code); // -1 = no es de un lote
    static std::optional<ProductLot> find(int id); // aunque ya no quede nada de él; quantity viene sin calcular

    // Para los otros repositorios, en su transacción. Antes de que suban las existencias o de mover un lote en particular: deja
    // anotado en cada lote lo que queda; si no, lo que entra sin fecha se contaría como de un lote que ya se vendió.
    // stock: las de antes; vacío = las de ahora.
    static bool settle(QSqlDatabase &db, int productId, std::optional<double> stock = std::nullopt);
    static bool add(int productId, const QString &code, const QDate &expires, double quantity);
    static bool take(QSqlDatabase &db, int lotId, double quantity); // negativo = regresa; nunca baja de 0

    // true una sola vez al día entre todas las cajas: la que avisa por Telegram.
    static bool claimNotice(const QDate &today);
};
