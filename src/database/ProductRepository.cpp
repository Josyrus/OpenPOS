#include "include/ProductRepository.h"
#include "include/DatabaseManager.h"
#include "include/LotRepository.h"
#include "../models/StoredText.h"
#include <QSqlQuery>
#include <QSqlError>
#include <QRandomGenerator>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QImage>
#include <QBuffer>
#include <QFile>

static QString wholesaleJson(const Product &p) {
    QJsonArray tiers;
    for (auto it = p.wholesale.cbegin(); it != p.wholesale.cend(); ++it) tiers.append(QJsonArray{it.key(), it.value()});
    return QString::fromUtf8(QJsonDocument(tiers).toJson(QJsonDocument::Compact));
}

// Lo de los listados: sin la foto, solo su tamaño. Leer las de miles de productos congela la pantalla.
static const QString ListColumns = "id, barcode, title, description, category, length(image) AS image_size, price, cost, sold_by_weight, sold_by_volume, "
                                   "stock, track_stock, min_stock, active, custom_fields, wholesale_prices, composite_extra, warranty_days, expiry_days, supplier_id";

static Product fromQuery(QSqlQuery &q, bool listed = false) {
    Product p;
    p.id = q.value("id").toInt();
    p.barcode = q.value("barcode").toString();
    p.title = q.value("title").toString();
    p.description = q.value("description").toString();
    p.category = q.value("category").toString();
    if (listed) p.imageSize = q.value("image_size").toInt();
    else p.image = q.value("image").toByteArray();
    p.price = q.value("price").toDouble();
    p.cost = q.value("cost").toDouble();
    p.soldByWeight = saleUnit(q.value("sold_by_weight").toBool(), q.value("sold_by_volume").toBool());
    p.stock = q.value("stock").toDouble();
    p.trackStock = q.value("track_stock").toBool();
    p.minStock = q.value("min_stock").toDouble();
    p.active = q.value("active").toBool();
    p.custom = QJsonDocument::fromJson(q.value("custom_fields").toByteArray()).object().toVariantMap();
    const QJsonArray tiers = QJsonDocument::fromJson(q.value("wholesale_prices").toByteArray()).array();
    for (const QJsonValue &t : tiers) p.wholesale.insert(t[0].toDouble(), t[1].toDouble());
    p.compositeExtra = q.value("composite_extra").toDouble();
    p.warrantyDays = qMax(0, q.value("warranty_days").toInt());
    p.expiryDays = q.value("expiry_days").toInt();
    p.supplierId = q.value("supplier_id").isNull() ? -1 : q.value("supplier_id").toInt();
    return p;
}

QVector<Product> ProductRepository::all(bool onlyActive) {
    QVector<Product> result;
    QString sql = "SELECT " + ListColumns + " FROM products";
    if (onlyActive) sql += " WHERE active = TRUE";
    sql += " ORDER BY title";
    QSqlQuery q(sql, DatabaseManager::instance().readDb());
    while (q.next()) result.append(fromQuery(q, true));
    return result;
}

QByteArray ProductRepository::image(int id) {
    QSqlQuery q(DatabaseManager::instance().readDb());
    q.prepare("SELECT image FROM products WHERE id = :id");
    q.bindValue(":id", id);
    return q.exec() && q.next() ? q.value(0).toByteArray() : QByteArray();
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
    if (const auto lot = LotRepository::find(LotRepository::fromLabel(barcode))) {
        auto p = findById(lot->productId);
        if (p) p->scannedLot = lot->id;
        return p;
    }
    return std::nullopt;
}

QVector<Product> ProductRepository::search(const QString &term) {
    QVector<Product> result;
    QSqlQuery q(DatabaseManager::instance().readDb());
    // Como en el teléfono: nombre, código o categoría ("vino" encuentra la categoría "Vinos y licores").
    q.prepare("SELECT " + ListColumns + " FROM products WHERE active = TRUE AND (lower(title) LIKE :t1 OR lower(barcode) LIKE :t2 OR lower(category) LIKE :t3) ORDER BY title");
    q.bindValue(":t1", "%" + term.toLower() + "%");
    q.bindValue(":t2", "%" + term.toLower() + "%");
    q.bindValue(":t3", "%" + term.toLower() + "%");
    if (q.exec()) {
        while (q.next()) result.append(fromQuery(q, true));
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

static QString customJson(const QVariantMap &custom) {
    return QJsonDocument(QJsonObject::fromVariantMap(custom)).toJson(QJsonDocument::Compact);
}

// Lo que create() y update() guardan igual.
static void bindFields(QSqlQuery &q, const Product &product) {
    q.bindValue(":bc", product.barcode);
    q.bindValue(":t", product.title);
    q.bindValue(":d", product.description);
    q.bindValue(":cat", product.category.isNull() ? QString("") : product.category); // QString nula = NULL, y la columna es NOT NULL
    q.bindValue(":img", product.image);
    q.bindValue(":p", product.price);
    q.bindValue(":w", product.soldByWeight != ByPiece);
    q.bindValue(":v", product.soldByWeight == ByVolume);
    q.bindValue(":s", product.stock);
    q.bindValue(":ts", product.trackStock);
    q.bindValue(":ms", product.minStock);
    q.bindValue(":a", product.active);
    q.bindValue(":wd", qMax(0, product.warrantyDays));
    q.bindValue(":cf", customJson(product.custom));
    q.bindValue(":wp", wholesaleJson(product));
    q.bindValue(":co", product.cost);
    q.bindValue(":ed", product.expiryDays);
    q.bindValue(":su", product.supplierId > 0 ? QVariant(product.supplierId) : QVariant(QMetaType::fromType<int>()));
}

// Solo ese campo: no pisa existencias ni imagen.
static bool saveCustom(int id, const QVariantMap &custom) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("UPDATE products SET custom_fields = :cf WHERE id = :id");
    q.bindValue(":cf", customJson(custom));
    q.bindValue(":id", id);
    return q.exec();
}

bool ProductRepository::create(Product &product) {
    if (product.barcode.trimmed().isEmpty()) {
        product.barcode = generateUniqueBarcode();
    }

    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare(R"(
        INSERT INTO products (barcode, title, description, image, price, sold_by_weight, sold_by_volume, stock, track_stock, min_stock, active, custom_fields, category, warranty_days, wholesale_prices, cost, expiry_days, supplier_id)
        VALUES (:bc, :t, :d, :img, :p, :w, :v, :s, :ts, :ms, :a, :cf, :cat, :wd, :wp, :co, :ed, :su) RETURNING id
    )");
    bindFields(q, product);

    const int newId = DatabaseManager::insertReturningId(q);
    if (newId < 0) return false;
    product.id = newId;
    return true; // uno nuevo aún no es componente de nada: no cambia el precio de ningún compuesto
}

bool ProductRepository::addCatalog(const QStringList &files) {
    // En el idioma del programa, también con productos de otro país.
    static const QMap<QString, const char *> categories = {
        {"drinks", QT_TRANSLATE_NOOP("QObject", "catalog_drinks")}, {"dairy", QT_TRANSLATE_NOOP("QObject", "catalog_dairy")},
        {"snacks", QT_TRANSLATE_NOOP("QObject", "catalog_snacks")}, {"sweets", QT_TRANSLATE_NOOP("QObject", "catalog_sweets")},
        {"cereals", QT_TRANSLATE_NOOP("QObject", "catalog_cereals")}, {"meat", QT_TRANSLATE_NOOP("QObject", "catalog_meat")},
        {"pantry", QT_TRANSLATE_NOOP("QObject", "catalog_pantry")}};
    auto &mgr = DatabaseManager::instance();
    QSet<QString> known;
    for (const Product &p : all(false)) known << p.barcode;
    if (!mgr.begin()) return false;
    for (const QString &path : files) {
        QFile file(path);
        const QJsonArray rows = file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).array() : QJsonArray();
        bool ok = !rows.isEmpty();
        for (const QJsonValue &row : rows) { // [código, nombre, categoría, foto en base64]
            Product p;
            p.barcode = row[0].toString();
            if (known.contains(p.barcode)) continue;
            known << p.barcode;
            p.title = row[1].toString();
            p.category = QObject::tr(categories.value(row[2].toString(), "catalog_pantry"));
            p.image = QByteArray::fromBase64(row[3].toString().toLatin1());
            p.active = false;
            if (!(ok = create(p))) break;
        }
        if (!ok) {
            mgr.rollback();
            return false;
        }
    }
    return mgr.commit();
}

bool ProductRepository::update(const Product &product, bool recalc) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare(R"(
        UPDATE products SET barcode=:bc, title=:t, description=:d, image=:img,
            price=:p, sold_by_weight=:w, sold_by_volume=:v, stock=:s, track_stock=:ts, min_stock=:ms, active=(:a OR price <= 0), custom_fields=:cf, category=:cat, warranty_days=:wd, wholesale_prices=:wp, cost=:co, expiry_days=:ed, supplier_id=:su
        WHERE id=:id
    )");
    bindFields(q, product);
    q.bindValue(":id", product.id);
    return q.exec() && (!recalc || recalcCompositePrices(DatabaseManager::instance().db())); // si es componente, cambia su compuesto
}

bool ProductRepository::updateBasics(const Product &product) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("UPDATE products SET title = :t, category = :cat, price = :p, active = (:a OR price <= 0) WHERE id = :id");
    q.bindValue(":t", product.title);
    q.bindValue(":cat", product.category.isNull() ? QString("") : product.category);
    q.bindValue(":p", product.price);
    q.bindValue(":a", product.active);
    q.bindValue(":id", product.id);
    return q.exec() && recalcCompositePrices(DatabaseManager::instance().db());
}

bool ProductRepository::setImage(int id, const QByteArray &image) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("UPDATE products SET image = :img WHERE id = :id");
    q.bindValue(":img", image);
    q.bindValue(":id", id);
    return q.exec();
}

bool ProductRepository::setActive(int id, bool active) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("UPDATE products SET active = :a WHERE id = :id");
    q.bindValue(":a", active);
    q.bindValue(":id", id);
    return q.exec();
}

bool ProductRepository::remove(int id, const User &by, QString *error) {
    *error = QObject::tr("products_product_could_not_deleted");
    const QString history = QObject::tr("products_product_recorded_sales_returns_orders");
    for (const auto &[column, reason] : {std::pair{"sale_items WHERE product_id", history}, {"returns WHERE product_id", history},
                                         {"stock_entries WHERE product_id", history}, {"table_items WHERE product_id", history},
                                         {"order_items WHERE product_id", history},
                                         {"product_components WHERE component_id", QObject::tr("products_product_component_another_one_remove")}}) {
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
        {"DELETE FROM product_components WHERE product_id = ?", "DELETE FROM promotions WHERE product_id = ?", "DELETE FROM product_lots WHERE product_id = ?"});
}

bool ProductRepository::adjustStock(int id, double deltaQuantity) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("UPDATE products SET stock = stock + :d WHERE id = :id AND track_stock = TRUE");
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
    auto &mgr = DatabaseManager::instance();
    if (!mgr.begin()) return false;
    QSqlQuery q(mgr.db());
    q.prepare("UPDATE products SET category = :to WHERE category = :from");
    q.bindValue(":to", to.isNull() ? QString("") : to); // QString nula = NULL, y la columna es NOT NULL
    q.bindValue(":from", from);
    bool ok = q.exec();
    // El menú digital y la comanda de barra guardan sus categorías por nombre: sin esto, la renombrada saldría de ahí.
    for (const QString &column : {QString("menu_categories"), QString("prep_categories")}) {
        QSqlQuery config(mgr.db());
        ok = ok && config.exec("SELECT " + column + " FROM store_config WHERE id = 1");
        if (!ok || !config.next()) continue;
        QStringList names;
        for (const QJsonValue &v : QJsonDocument::fromJson(config.value(0).toString().toUtf8()).array()) names << v.toString();
        if (names.removeAll(from) == 0) continue;
        if (!to.isEmpty() && !names.contains(to)) names << to;
        config.prepare("UPDATE store_config SET " + column + " = :names WHERE id = 1");
        config.bindValue(":names", QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(names)).toJson(QJsonDocument::Compact)));
        ok = config.exec();
    }
    if (ok) return mgr.commit();
    mgr.rollback();
    return false;
}

bool ProductRepository::removeCustomField(const QString &name) {
    auto &mgr = DatabaseManager::instance();
    if (!mgr.begin()) return false;
    for (Product p : all(false)) { // también los desactivados
        if (!p.custom.remove(name)) continue;
        if (!saveCustom(p.id, p.custom)) {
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
        if (!saveCustom(p.id, p.custom)) {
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
        if (!saveCustom(p->id, p->custom)) {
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

// Devuelve el id del renglón, o -1. folio 0 = es el primero de su folio, que toma su propio id.
static int insertStockEntry(int folio, const StockEntry &e, const QString &reason, const User &user) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare(R"(
        INSERT INTO stock_entries (product_id, product_title, quantity, user_id, user_name, timestamp, folio, reason)
        VALUES (:pid, :pt, :q, :uid, :un, :ts, :f, :r) RETURNING id
    )");
    q.bindValue(":pid", e.productId);
    q.bindValue(":pt", e.productTitle);
    q.bindValue(":q", e.quantity);
    q.bindValue(":uid", user.id);
    q.bindValue(":un", user.fullName);
    q.bindValue(":ts", QDateTime::currentDateTime().toString(Qt::ISODate));
    q.bindValue(":f", folio);
    q.bindValue(":r", reason.isEmpty() ? QStringLiteral("") : reason); // vacío, no NULL
    return DatabaseManager::insertReturningId(q);
}

QVector<StockEntry> ProductRepository::withComponents(const QVector<StockEntry> &items) {
    QVector<StockEntry> result;
    for (const StockEntry &e : items) {
        result << e;
        for (const ProductComponent &c : components(e.productId)) {
            const auto p = findById(c.productId);
            if (p && !p->trackStock) continue; // no se cuenta: no hay movimiento que anotar
            StockEntry part;
            part.productId = c.productId;
            part.productTitle = p ? p->title : QString("#%1").arg(c.productId);
            part.byWeight = p ? p->soldByWeight : ByPiece;
            part.quantity = e.quantity * c.quantity;
            part.reason = StoredText::ComponentOf + e.productTitle;
            result << part;
        }
    }
    return result;
}

int ProductRepository::moveStock(const QVector<StockEntry> &items, const QString &reason, const User &user) {
    const QVector<StockEntry> all = withComponents(items);
    auto &mgr = DatabaseManager::instance();
    mgr.begin();
    int folio = 0;
    for (const StockEntry &e : all) {
        const QString why = e.reason.isEmpty() ? reason : reason.isEmpty() ? e.reason : reason + " · " + e.reason;
        const int id = insertStockEntry(folio, e, why, user);
        if (id < 0 || ((e.quantity > 0 || e.lotId > 0) && !LotRepository::settle(mgr.db(), e.productId)) || !adjustStock(e.productId, e.quantity)
            || (e.quantity > 0 && e.expires.isValid() && !LotRepository::add(e.productId, e.lot, e.expires, e.quantity))
            || (e.lotId > 0 && !LotRepository::take(mgr.db(), e.lotId, -e.quantity))) {
            mgr.rollback();
            return -1;
        }
        if (folio == 0) folio = id;
    }
    return mgr.commit() && folio > 0 ? folio : -1;
}

bool ProductRepository::addStock(const Product &product, double quantity, const User &user) {
    StockEntry e;
    e.productId = product.id;
    e.productTitle = product.title;
    e.quantity = quantity;
    return moveStock({e}, QString(), user) > 0;
}

bool ProductRepository::logStockEdit(const Product &product, double before, const QString &reason, const User &user) {
    if (product.stock == before) return true;
    if (product.stock > before && !LotRepository::settle(DatabaseManager::instance().db(), product.id, before)) return false;
    StockEntry e;
    e.productId = product.id;
    e.productTitle = product.title;
    e.quantity = product.stock - before;
    return insertStockEntry(0, e, reason, user) > 0;
}

QVector<StockEntry> ProductRepository::stockEntries() {
    QVector<StockEntry> result;
    QSqlQuery q("SELECT e.*, p.sold_by_weight, p.sold_by_volume FROM stock_entries e LEFT JOIN products p ON p.id = e.product_id "
                "ORDER BY e.timestamp DESC, e.id DESC", DatabaseManager::instance().db());
    while (q.next()) {
        StockEntry e;
        e.folio = q.value("folio").toInt() > 0 ? q.value("folio").toInt() : q.value("id").toInt();
        e.productId = q.value("product_id").toInt();
        e.byWeight = saleUnit(q.value("sold_by_weight").toBool(), q.value("sold_by_volume").toBool());
        e.reason = q.value("reason").toString();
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
    // El costo, solo si se sabe el de todos sus componentes: con uno sin capturar, la ganancia saldría de más.
    return q.exec(R"(
        UPDATE products SET price = composite_extra + (
            SELECT SUM(pc.quantity * c.price) FROM product_components pc JOIN products c ON c.id = pc.component_id
            WHERE pc.product_id = products.id),
        cost = (
            SELECT CASE WHEN MIN(c.cost) > 0 THEN SUM(pc.quantity * c.cost) ELSE 0 END
            FROM product_components pc JOIN products c ON c.id = pc.component_id WHERE pc.product_id = products.id)
        WHERE id IN (SELECT product_id FROM product_components)
    )");
}

bool ProductRepository::adjustComponentStock(QSqlDatabase &db, int productId, double delta) {
    QSqlQuery q(db);
    q.prepare(R"(
        UPDATE products SET stock = stock + :d * (
            SELECT pc.quantity FROM product_components pc WHERE pc.product_id = :p1 AND pc.component_id = products.id)
        WHERE track_stock = TRUE AND id IN (SELECT component_id FROM product_components WHERE product_id = :p2)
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
            *error = QObject::tr("products_product_component_another_composite_cannot");
            return false;
        }
        const QSet<int> composites = compositeIds();
        for (const ProductComponent &c : components) {
            if (c.productId == productId || composites.contains(c.productId) || c.quantity <= 0) {
                *error = QObject::tr("products_component_cannot_same_product_another");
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
        *error = QObject::tr("products_components_could_not_saved");
        return false;
    }
    return mgr.commit();
}
