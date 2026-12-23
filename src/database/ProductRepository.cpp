#include "include/ProductRepository.h"
#include "include/DatabaseManager.h"
#include <QSqlQuery>
#include <QSqlError>
#include <QRandomGenerator>
#include <QJsonDocument>
#include <QJsonObject>
#include <QImage>
#include <QBuffer>

static Product fromQuery(QSqlQuery &q) {
    Product p;
    p.id = q.value("id").toInt();
    p.barcode = q.value("barcode").toString();
    p.title = q.value("title").toString();
    p.description = q.value("description").toString();
    p.category = q.value("category").toString();
    p.image = q.value("image").toByteArray();
    p.price = q.value("price").toDouble();
    p.soldByWeight = q.value("sold_by_weight").toBool();
    p.stock = q.value("stock").toDouble();
    p.trackStock = q.value("track_stock").toBool();
    p.minStock = q.value("min_stock").toDouble();
    p.active = q.value("active").toBool();
    p.custom = QJsonDocument::fromJson(q.value("custom_fields").toByteArray()).object().toVariantMap();
    p.compositeExtra = q.value("composite_extra").toDouble();
    p.warrantyDays = qMax(0, q.value("warranty_days").toInt());
    return p;
}

QVector<Product> ProductRepository::all(bool onlyActive) {
    QVector<Product> result;
    QString sql = "SELECT * FROM products";
    if (onlyActive) sql += " WHERE active = TRUE";
    sql += " ORDER BY title";
    QSqlQuery q(sql, DatabaseManager::instance().readDb());
    while (q.next()) result.append(fromQuery(q));
    return result;
}

std::optional<Product> ProductRepository::findById(int id) {
    QSqlQuery q(DatabaseManager::instance().readDb());
    q.prepare("SELECT * FROM products WHERE id = :id");
    q.bindValue(":id", id);
    if (q.exec() && q.next()) return fromQuery(q);
    return std::nullopt;
}

std::optional<Product> ProductRepository::findByBarcode(const QString &barcode) {
    QSqlQuery q(DatabaseManager::instance().readDb());
    q.prepare("SELECT * FROM products WHERE barcode = :b");
    q.bindValue(":b", barcode);
    if (q.exec() && q.next()) return fromQuery(q);
    return std::nullopt;
}

QVector<Product> ProductRepository::search(const QString &term) {
    QVector<Product> result;
    QSqlQuery q(DatabaseManager::instance().readDb());
    // Como en el teléfono: nombre, código o categoría ("vino" encuentra la categoría "Vinos y licores").
    q.prepare("SELECT * FROM products WHERE active = TRUE AND (lower(title) LIKE :t1 OR lower(barcode) LIKE :t2 OR lower(category) LIKE :t3) ORDER BY title");
    q.bindValue(":t1", "%" + term.toLower() + "%");
    q.bindValue(":t2", "%" + term.toLower() + "%");
    q.bindValue(":t3", "%" + term.toLower() + "%");
    if (q.exec()) {
        while (q.next()) result.append(fromQuery(q));
    }
    return result;
}

QString ProductRepository::generateUniqueBarcode() {
    QString candidate;
    do {
        quint32 n = QRandomGenerator::global()->bounded(10000000, 99999999);
        candidate = QString("750%1").arg(n); // prefijo simulando GS1 México (750)
    } while (findByBarcode(candidate).has_value());
    return candidate;
}

bool ProductRepository::create(Product &product) {
    if (product.barcode.trimmed().isEmpty()) {
        product.barcode = generateUniqueBarcode();
    }

    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare(R"(
        INSERT INTO products (barcode, title, description, image, price, sold_by_weight, stock, track_stock, min_stock, active, custom_fields, category, warranty_days)
        VALUES (:bc, :t, :d, :img, :p, :w, :s, :ts, :ms, :a, :cf, :cat, :wd) RETURNING id
    )");
    q.bindValue(":bc", product.barcode);
    q.bindValue(":t", product.title);
    q.bindValue(":d", product.description);
    q.bindValue(":cat", product.category.isNull() ? QString("") : product.category); // QString nula = NULL, y la columna es NOT NULL
    q.bindValue(":img", product.image);
    q.bindValue(":p", product.price);
    q.bindValue(":w", product.soldByWeight);
    q.bindValue(":s", product.stock);
    q.bindValue(":ts", product.trackStock);
    q.bindValue(":ms", product.minStock);
    q.bindValue(":a", product.active);
    q.bindValue(":wd", qMax(0, product.warrantyDays));
    q.bindValue(":cf", QString(QJsonDocument(QJsonObject::fromVariantMap(product.custom)).toJson(QJsonDocument::Compact)));

    const int newId = DatabaseManager::insertReturningId(q);
    if (newId < 0) return false;
    product.id = newId;
    return true; // uno nuevo aún no es componente de nada: no cambia el precio de ningún compuesto
}

bool ProductRepository::update(const Product &product) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare(R"(
        UPDATE products SET barcode=:bc, title=:t, description=:d, image=:img,
            price=:p, sold_by_weight=:w, stock=:s, track_stock=:ts, min_stock=:ms, active=:a, custom_fields=:cf, category=:cat, warranty_days=:wd
        WHERE id=:id
    )");
    q.bindValue(":bc", product.barcode);
    q.bindValue(":t", product.title);
    q.bindValue(":d", product.description);
    q.bindValue(":cat", product.category.isNull() ? QString("") : product.category); // QString nula = NULL, y la columna es NOT NULL
    q.bindValue(":img", product.image);
    q.bindValue(":p", product.price);
    q.bindValue(":w", product.soldByWeight);
    q.bindValue(":s", product.stock);
    q.bindValue(":ts", product.trackStock);
    q.bindValue(":ms", product.minStock);
    q.bindValue(":a", product.active);
    q.bindValue(":wd", qMax(0, product.warrantyDays));
    q.bindValue(":cf", QString(QJsonDocument(QJsonObject::fromVariantMap(product.custom)).toJson(QJsonDocument::Compact)));
    q.bindValue(":id", product.id);
    return q.exec() && recalcCompositePrices(DatabaseManager::instance().db()); // si es componente, cambia su compuesto
}

bool ProductRepository::setActive(int id, bool active) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("UPDATE products SET active = :a WHERE id = :id");
    q.bindValue(":a", active);
    q.bindValue(":id", id);
    return q.exec();
}

bool ProductRepository::remove(int id, const User &by, QString *error) {
    *error = QObject::tr("No se pudo eliminar el producto.");
    const QString history = QObject::tr("Este producto tiene ventas, devoluciones, pedidos, cuentas de mesa o entradas de inventario registrados.\n"
                                        "Desactívalo para que ya no aparezca en ventas; su historial se conserva.");
    for (const auto &[column, reason] : {std::pair{"sale_items WHERE product_id", history}, {"returns WHERE product_id", history},
                                         {"stock_entries WHERE product_id", history}, {"table_items WHERE product_id", history},
                                         {"order_items WHERE product_id", history},
                                         {"product_components WHERE component_id", QObject::tr("Este producto es componente de otro. Quítalo primero de ese producto compuesto.")}}) {
        QSqlQuery q(DatabaseManager::instance().db());
        q.prepare(QString("SELECT 1 FROM %1 = ? LIMIT 1").arg(column));
        q.addBindValue(id);
        if (!q.exec()) return false;
        if (q.next()) {
            *error = reason;
            return false;
        }
    }
    return DatabaseManager::instance().removeLogged("products", "title", id, by,
        {"DELETE FROM product_components WHERE product_id = ?", "DELETE FROM promotions WHERE product_id = ?"});
}

bool ProductRepository::adjustStock(int id, double deltaQuantity) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("UPDATE products SET stock = stock + :d WHERE id = :id");
    q.bindValue(":d", deltaQuantity);
    q.bindValue(":id", id);
    return q.exec();
}

QStringList ProductRepository::categories() {
    QStringList result;
    QSqlQuery q("SELECT category FROM products WHERE category <> '' GROUP BY category ORDER BY lower(category)",
                DatabaseManager::instance().readDb());
    while (q.next()) result << q.value(0).toString();
    return result;
}

bool ProductRepository::renameCategory(const QString &from, const QString &to) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("UPDATE products SET category = :to WHERE category = :from");
    q.bindValue(":to", to);
    q.bindValue(":from", from);
    return q.exec();
}

bool ProductRepository::removeCustomField(const QString &name) {
    auto &mgr = DatabaseManager::instance();
    if (!mgr.begin()) return false;
    for (Product p : all(false)) { // también los desactivados
        if (!p.custom.remove(name)) continue;
        QSqlQuery q(mgr.db());
        q.prepare("UPDATE products SET custom_fields = :cf WHERE id = :id"); // solo ese campo: no pisa existencias ni imagen
        q.bindValue(":cf", QString(QJsonDocument(QJsonObject::fromVariantMap(p.custom)).toJson(QJsonDocument::Compact)));
        q.bindValue(":id", p.id);
        if (!q.exec()) {
            mgr.rollback();
            return false;
        }
    }
    QSqlQuery type(mgr.db());
    type.prepare("DELETE FROM custom_fields WHERE name = :n");
    type.bindValue(":n", name);
    if (!type.exec()) {
        mgr.rollback();
        return false;
    }
    return mgr.commit();
}

bool ProductRepository::renameCustomField(const QString &from, const QString &to) {
    auto &mgr = DatabaseManager::instance();
    if (!mgr.begin()) return false;
    for (Product p : all(false)) { // también los desactivados
        if (!p.custom.contains(from)) continue;
        p.custom[to] = p.custom.take(from);
        QSqlQuery q(mgr.db());
        q.prepare("UPDATE products SET custom_fields = :cf WHERE id = :id"); // solo ese campo: no pisa existencias ni imagen
        q.bindValue(":cf", QString(QJsonDocument(QJsonObject::fromVariantMap(p.custom)).toJson(QJsonDocument::Compact)));
        q.bindValue(":id", p.id);
        if (!q.exec()) {
            mgr.rollback();
            return false;
        }
    }
    QSqlQuery type(mgr.db()); // sin renglón (campo de antes, texto) no hay nada que mover
    type.prepare("UPDATE custom_fields SET name = :to WHERE name = :from");
    type.bindValue(":to", to);
    type.bindValue(":from", from);
    if (!type.exec()) {
        mgr.rollback();
        return false;
    }
    return mgr.commit();
}

QMap<QString, QString> ProductRepository::customFieldTypes() {
    QMap<QString, QString> types;
    QSqlQuery q("SELECT name, type FROM custom_fields", DatabaseManager::instance().db());
    while (q.next()) types.insert(q.value(0).toString(), q.value(1).toString());
    return types;
}

bool ProductRepository::setCustomFieldType(const QString &name, const QString &type) {
    QSqlQuery q(DatabaseManager::instance().db());
    // Igual en SQLite (3.24+) y PostgreSQL.
    q.prepare("INSERT INTO custom_fields (name, type) VALUES (:n, :t) ON CONFLICT (name) DO UPDATE SET type = excluded.type");
    q.bindValue(":n", name);
    q.bindValue(":t", type);
    return q.exec();
}

bool ProductRepository::changeCustomFieldType(const QString &name, const QString &type, const QHash<int, QString> &values) {
    auto &mgr = DatabaseManager::instance();
    if (!mgr.begin()) return false;
    for (auto it = values.cbegin(); it != values.cend(); ++it) {
        auto p = findById(it.key());
        if (!p) continue;
        if (it.value().isEmpty()) p->custom.remove(name);
        else p->custom[name] = it.value();
        QSqlQuery q(mgr.db());
        q.prepare("UPDATE products SET custom_fields = :cf WHERE id = :id"); // solo ese campo: no pisa existencias ni imagen
        q.bindValue(":cf", QString(QJsonDocument(QJsonObject::fromVariantMap(p->custom)).toJson(QJsonDocument::Compact)));
        q.bindValue(":id", p->id);
        if (!q.exec()) {
            mgr.rollback();
            return false;
        }
    }
    if (!setCustomFieldType(name, type)) {
        mgr.rollback();
        return false;
    }
    return mgr.commit();
}

bool ProductRepository::addStock(const Product &product, double quantity, const User &user) {
    auto &mgr = DatabaseManager::instance();
    mgr.begin();
    QSqlDatabase &db = mgr.db();
    QSqlQuery q(db);
    q.prepare(R"(
        INSERT INTO stock_entries (product_id, product_title, quantity, user_id, user_name, timestamp)
        VALUES (:pid, :pt, :q, :uid, :un, :ts)
    )");
    q.bindValue(":pid", product.id);
    q.bindValue(":pt", product.title);
    q.bindValue(":q", quantity);
    q.bindValue(":uid", user.id);
    q.bindValue(":un", user.fullName);
    q.bindValue(":ts", QDateTime::currentDateTime().toString(Qt::ISODate));
    if (!q.exec() || !adjustStock(product.id, quantity)) {
        mgr.rollback();
        return false;
    }
    return mgr.commit();
}

QVector<StockEntry> ProductRepository::stockEntries() {
    QVector<StockEntry> result;
    QSqlQuery q("SELECT * FROM stock_entries ORDER BY timestamp DESC", DatabaseManager::instance().db());
    while (q.next()) {
        StockEntry e;
        e.timestamp = QDateTime::fromString(q.value("timestamp").toString(), Qt::ISODate);
        e.productTitle = q.value("product_title").toString();
        e.quantity = q.value("quantity").toDouble();
        e.userName = q.value("user_name").toString();
        result << e;
    }
    return result;
}

QByteArray ProductRepository::encodeImage(QImage img) {
    if (img.width() > 400 || img.height() > 400)
        img = img.scaled(400, 400, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QByteArray bytes;
    QBuffer buf(&bytes);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, img.hasAlphaChannel() ? "PNG" : "JPG", 85);
    return bytes;
}

QByteArray ProductRepository::model(int productId) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("SELECT glb FROM product_models WHERE product_id = :id");
    q.bindValue(":id", productId);
    return q.exec() && q.next() ? q.value(0).toByteArray() : QByteArray();
}

bool ProductRepository::setModel(int productId, const QByteArray &glb) {
    QSqlQuery del(DatabaseManager::instance().db());
    del.prepare("DELETE FROM product_models WHERE product_id = :id");
    del.bindValue(":id", productId);
    if (!del.exec()) return false;
    if (glb.isEmpty()) return true;
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("INSERT INTO product_models (product_id, glb) VALUES (:id, :glb)");
    q.bindValue(":id", productId);
    q.bindValue(":glb", glb);
    return q.exec();
}

QSet<int> ProductRepository::withModel() {
    QSet<int> ids;
    QSqlQuery q("SELECT product_id FROM product_models", DatabaseManager::instance().db());
    while (q.next()) ids.insert(q.value(0).toInt());
    return ids;
}

bool ProductRepository::recalcCompositePrices(QSqlDatabase &db) {
    QSqlQuery q(db);
    return q.exec(R"(
        UPDATE products SET price = composite_extra + (
            SELECT SUM(pc.quantity * c.price) FROM product_components pc JOIN products c ON c.id = pc.component_id
            WHERE pc.product_id = products.id)
        WHERE id IN (SELECT product_id FROM product_components)
    )");
}

bool ProductRepository::adjustComponentStock(QSqlDatabase &db, int productId, double delta) {
    QSqlQuery q(db);
    q.prepare(R"(
        UPDATE products SET stock = stock + :d * (
            SELECT pc.quantity FROM product_components pc WHERE pc.product_id = :p1 AND pc.component_id = products.id)
        WHERE id IN (SELECT component_id FROM product_components WHERE product_id = :p2)
    )");
    q.bindValue(":d", delta);
    q.bindValue(":p1", productId);
    q.bindValue(":p2", productId);
    return q.exec();
}

QVector<ProductComponent> ProductRepository::components(int productId) {
    QVector<ProductComponent> result;
    QSqlQuery q(DatabaseManager::instance().readDb());
    q.prepare("SELECT component_id, quantity FROM product_components WHERE product_id = :p ORDER BY id");
    q.bindValue(":p", productId);
    if (q.exec())
        while (q.next()) result.append({q.value(0).toInt(), q.value(1).toDouble()});
    return result;
}

static QSet<int> idSet(const char *sql) {
    QSet<int> ids;
    QSqlQuery q(sql, DatabaseManager::instance().readDb());
    while (q.next()) ids.insert(q.value(0).toInt());
    return ids;
}

QSet<int> ProductRepository::compositeIds() { return idSet("SELECT DISTINCT product_id FROM product_components"); }
QSet<int> ProductRepository::componentIds() { return idSet("SELECT DISTINCT component_id FROM product_components"); }

bool ProductRepository::setComposite(int productId, const QVector<ProductComponent> &components, double extra, QString *error) {
    if (!components.isEmpty()) {
        if (componentIds().contains(productId)) {
            *error = QObject::tr("Este producto es componente de otro compuesto: no puede ser compuesto también.");
            return false;
        }
        const QSet<int> composites = compositeIds();
        for (const ProductComponent &c : components) {
            if (c.productId == productId || composites.contains(c.productId) || c.quantity <= 0) {
                *error = QObject::tr("Un componente no puede ser el mismo producto ni otro compuesto, y su cantidad debe ser mayor a cero.");
                return false;
            }
        }
    }
    auto &mgr = DatabaseManager::instance();
    mgr.begin();
    QSqlQuery q(mgr.db());
    q.prepare("DELETE FROM product_components WHERE product_id = :p");
    q.bindValue(":p", productId);
    bool ok = q.exec();
    for (const ProductComponent &c : components) {
        if (!ok) break;
        q.prepare("INSERT INTO product_components (product_id, component_id, quantity) VALUES (:p, :c, :q)");
        q.bindValue(":p", productId);
        q.bindValue(":c", c.productId);
        q.bindValue(":q", c.quantity);
        ok = q.exec();
    }
    if (ok) {
        q.prepare("UPDATE products SET composite_extra = :e WHERE id = :p");
        q.bindValue(":e", components.isEmpty() ? 0.0 : extra);
        q.bindValue(":p", productId);
        ok = q.exec() && recalcCompositePrices(mgr.db());
    }
    if (!ok) {
        mgr.rollback();
        *error = QObject::tr("No se pudieron guardar los componentes.");
        return false;
    }
    return mgr.commit();
}
