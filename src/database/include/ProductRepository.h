#pragma once
#include <QMap>
#include <QHash>
#include <QSet>
#include "../models/Product.h"
#include "../models/User.h"
#include <QVector>
#include <optional>

class QImage;
class QSqlDatabase;

class ProductRepository {
public:
    // all() y search() no traen la foto, solo imageSize: lo que devuelven no se guarda con update(), la borraría.
    static QVector<Product> all(bool onlyActive = true);
    static QByteArray image(int id);
    static std::optional<Product> findById(int id);
    static std::optional<Product> findByBarcode(const QString &barcode);
    static QVector<Product> search(const QString &term);
    static bool create(Product &product);
    // Catálogo precargado (resources/catalog, de scripts/build_catalog.py): agrega los que falten, todo o nada. Entran sin precio y
    // desactivados; al ponerles precio se activan solos (update y updateBasics).
    static bool addCatalog(const QStringList &files);
    // recalc = false: quien guarda muchos llama al final a recalcCompositePrices, una sola vez.
    static bool update(const Product &product, bool recalc = true);
    // Desde el teléfono, sin tocar lo demás: con todo el renglón se perdería lo que otra caja vendió mientras tanto.
    static bool updateBasics(const Product &product); // título, categoría, precio y activo
    static bool setImage(int id, const QByteArray &image);
    static bool setActive(int id, bool active);
    // Borra el producto con su receta, modelo 3D y promociones, y lo anota en Borrados. Falla (con error) si tiene
    // historial o es componente de otro: esos solo se desactivan.
    static bool remove(int id, const User &by, QString *error);
    static bool adjustStock(int id, double deltaQuantity); // sin trackStock no cambia nada, como en las ventas

    // Compuestos. Vacío = deja de ser compuesto. Falla (con error) si un componente es compuesto, es él mismo, o si
    // este producto es componente de otro: así no hay compuestos anidados ni ciclos.
    static bool setComposite(int productId, const QVector<ProductComponent> &components, double extra, QString *error);
    static QVector<ProductComponent> components(int productId);
    static QSet<int> compositeIds();   // productos que tienen componentes
    static QSet<int> componentIds();   // productos que son componente de alguno
    // Mueve las existencias de los componentes: delta = piezas del compuesto (negativo al vender).
    static bool adjustComponentStock(QSqlDatabase &db, int productId, double delta);
    // Precio de cada compuesto = suma de (cantidad × precio del componente) + extra. Tras cambiar cualquier precio.
    static bool recalcCompositePrices(QSqlDatabase &db);
    // Suma existencias y deja el registro a nombre de user, todo o nada.
    static bool addStock(const Product &product, double quantity, const User &user);
    // Entradas (cantidad positiva) y salidas (negativa) de varios productos con un mismo folio, todo o nada. -1 si falló.
    // Un compuesto mueve también sus componentes, como en una venta.
    static int moveStock(const QVector<StockEntry> &items, const QString &reason, const User &user);
    // Los mismos movimientos, con los componentes de cada compuesto enseguida de él.
    static QVector<StockEntry> withComponents(const QVector<StockEntry> &items);
    // Anota que las existencias cambiaron de before a product.stock al editar el producto; no las mueve. Va en la
    // transacción de quien llama.
    static bool logStockEdit(const Product &product, double before, const QString &reason, const User &user);
    static QVector<StockEntry> stockEntries(); // más recientes primero
    // Bytes para Product::image: reducida a 400 px para que la BD no crezca de más.
    static QByteArray encodeImage(QImage img);
    // Modelo 3D (glTF binario, .glb) para el menú web; vacío = sin modelo. setModel con vacío lo quita.
    static QByteArray model(int productId);
    static bool setModel(int productId, const QByteArray &glb);
    static QSet<int> withModel(); // ids de productos que tienen modelo
    static QStringList categories(); // las que usa algún producto
    static bool renameCategory(const QString &from, const QString &to); // to vacío = quitarla de sus productos
    static bool removeCustomField(const QString &name); // lo borra, con su valor y su tipo, de todos los productos
    static bool renameCustomField(const QString &from, const QString &to); // en todos los productos, con su tipo
    static QMap<QString, QString> customFieldTypes();    // nombre -> tipo (ProductCsv::CustomTypes)
    static bool setCustomFieldType(const QString &name, const QString &type);
    // Cambia el tipo y, en la misma transacción, los valores ya convertidos: id -> valor nuevo (vacío = quitarlo).
    static bool changeCustomFieldType(const QString &name, const QString &type, const QHash<int, QString> &values);

    // Genera un código de barras único tipo "PROD" + 8 dígitos si el producto no trae uno
    static QString generateUniqueBarcode();
};
