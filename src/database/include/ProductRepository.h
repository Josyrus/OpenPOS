#pragma once
#include <QSet>
#include "../models/Product.h"
#include "../models/User.h"
#include <QVector>
#include <optional>

class QImage;

class ProductRepository {
public:
    static QVector<Product> all(bool onlyActive = true);
    static std::optional<Product> findById(int id);
    static std::optional<Product> findByBarcode(const QString &barcode);
    static QVector<Product> search(const QString &term);
    static bool create(Product &product);
    static bool update(const Product &product);
    static bool setActive(int id, bool active);
    static bool adjustStock(int id, double deltaQuantity);
    // Suma existencias y deja el registro a nombre de user, todo o nada.
    static bool addStock(const Product &product, double quantity, const User &user);
    static QVector<StockEntry> stockEntries(); // más recientes primero
    // Bytes para Product::image: reducida a 400 px para que la BD no crezca de más.
    static QByteArray encodeImage(QImage img);
    // Modelo 3D (glTF binario, .glb) para el menú web; vacío = sin modelo. setModel con vacío lo quita.
    static QByteArray model(int productId);
    static bool setModel(int productId, const QByteArray &glb);
    static QSet<int> withModel(); // ids de productos que tienen modelo
    static QStringList categories(); // las que usa algún producto
    static bool renameCategory(const QString &from, const QString &to); // to vacío = quitarla de sus productos
    static bool removeCustomField(const QString &name); // lo borra, con su valor, de todos los productos

    // Genera un código de barras único tipo "PROD" + 8 dígitos si el producto no trae uno
    static QString generateUniqueBarcode();
};
