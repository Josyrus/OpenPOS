#include "include/PhoneApi.h"
#include "include/AttemptLock.h"
#include "include/SessionManager.h"
#include "include/TelegramService.h"
#include "../database/include/ProductRepository.h"
#include "../database/include/SaleRepository.h"
#include "../database/include/UserRepository.h"
#include "../database/include/RestaurantRepository.h"
#include "../database/include/StoreConfigRepository.h"
#include <QRandomGenerator>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QImage>
#include <QBuffer>
#include <QPainter>
#include <QDateTime>

namespace PhoneApi {

// Aviso con clave para que la app lo traduzca (ver ScannerServer::message); el salto de línea es para curl.
static ScannerServer::Reply text(int status, const char *key, const QString &spanish, const QStringList &args = {}) {
    ScannerServer::Reply reply = ScannerServer::message(status, key, spanish, args);
    reply.body += '\n';
    return reply;
}

// Foto chica en base64 para listas del teléfono: 8 fotos de 400 px pesarían cientos de KB por tecla.
static QString thumbnail(const QByteArray &image, int size) {
    QImage img;
    if (image.isEmpty() || !img.loadFromData(image)) return QString();
    img = img.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    // JPG no tiene transparencia: lo transparente (esquinas redondeadas de un PNG) saldría negro. Va sobre blanco.
    QImage flat(img.size(), QImage::Format_RGB32);
    flat.fill(Qt::white);
    QPainter(&flat).drawImage(0, 0, img);
    img = flat;
    QByteArray jpg;
    QBuffer buf(&jpg);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "JPG", 80);
    return QString::fromLatin1(jpg.toBase64());
}

// Cantidad que llega por red: entrada no confiable.
static bool parseQuantity(const QUrlQuery &query, double *qty) {
    bool ok;
    *qty = query.queryItemValue("qty").toDouble(&ok);
    return ok && *qty > 0 && *qty <= 1000000;
}

// passwordHash: el de cuando inició sesión; si cambia la contraseña (en cualquier caja), la sesión deja de valer.
struct PhoneSession {
    int userId = -1;
    QString passwordHash;
};
// token -> sesión. Solo en memoria: al cerrar OpenPOS los teléfonos vuelven a iniciar sesión.
static QHash<QString, PhoneSession> &sessions() {
    static QHash<QString, PhoneSession> s;
    return s;
}

static AttemptLock loginLock;

// En el teléfono no hay quién autorice: un permiso con candado cuenta como no tenerlo (se hace en la caja).
static bool freely(const User &u, qint64 perm) { return u.has(perm) && !u.needsAuthorization(perm); }

static ScannerServer::Reply login(const QByteArray &body) {
    if (loginLock.locked()) return text(429, "TOO_MANY_ATTEMPTS", "Demasiados intentos fallidos. Espera 30 segundos.");
    const QUrlQuery form(QString::fromUtf8(body).replace('+', "%20"));
    const auto user = UserRepository::authenticate(form.queryItemValue("user", QUrl::FullyDecoded).trimmed(),
                                                   form.queryItemValue("pass", QUrl::FullyDecoded));
    if (!user) {
        loginLock.failed();
        return text(401, "WRONG_LOGIN", "Usuario o contraseña incorrectos, o usuario deshabilitado");
    }
    // Un acierto no borra los fallos: entrando con su propia cuenta, alguien seguiría adivinando la de otro sin límite.
    if (user->isCocinero() && !StoreConfigRepository::load().restaurant)
        return text(403, "COOK_ROLE_UNSUPPORTED", "El cocinero solo usa la app cuando la tienda es restaurante");
    quint32 bytes[4];
    QRandomGenerator::system()->fillRange(bytes); // impredecible: el token es la llave de la sesión
    const QString token = QByteArray(reinterpret_cast<const char *>(bytes), sizeof bytes).toHex();
    const auto saved = UserRepository::findByUsername(user->username); // authenticate pudo volver a guardar una contraseña antigua
    sessions().insert(token, {user->id, saved ? saved->passwordHash : user->passwordHash});
    TelegramService::notifyAdminLogin(*user, true);
    const QJsonObject o{{"token", token}, {"user", user->fullName}};
    return {200, QJsonDocument(o).toJson(QJsonDocument::Compact), "application/json"};
}

static std::function<bool(const DiningTable &, const QVector<TableItem> &)> kitchenPrinter;
void setKitchenPrinter(std::function<bool(const DiningTable &, const QVector<TableItem> &)> print) { kitchenPrinter = std::move(print); }

// Quien inició sesión en el teléfono (no quien está en la computadora).
static std::optional<User> phoneUser(const QUrlQuery &query) {
    const PhoneSession session = sessions().value(query.queryItemValue("t"));
    for (const User &u : UserRepository::all())
        if (u.id == session.userId && u.active && u.passwordHash == session.passwordHash) return u;
    return std::nullopt;
}

static bool isWaiterPath(const QString &path) {
    return path == "/session" || path == "/search" || path == "/menu" || path.startsWith("/mesa") || path.startsWith("/cocina");
}

std::optional<ScannerServer::Reply> guard(const QString &path, const QUrlQuery &query) {
    if (path == "/login" || path == "/logout") return std::nullopt;
    const auto me = phoneUser(query);
    if (!me) return text(401, "LOGIN_REQUIRED", "Inicia sesión en la app con tu usuario del POS");
    if (isWaiterPath(path) && StoreConfigRepository::load().restaurant) return std::nullopt;
    if (me->id != SessionManager::instance().currentUser().id) return text(409, "NOT_AT_WORKSTATION", "No has iniciado sesión en tu lugar de trabajo");
    return std::nullopt;
}

static QJsonObject tableJson(const DiningTable &t, const User &me) {
    return {{"id", t.id}, {"name", t.name}, {"seats", t.seats}, {"status", t.status}, {"waiter", t.waiterName},
            {"guests", t.guests}, {"total", t.total}, {"pendingTotal", t.pendingTotal}, {"mine", t.sessionId >= 0 && t.waiterId == me.id},
            {"joinedTo", t.joinedToId}, {"joinedToName", t.joinedToName}, {"requests", t.pendingRequests},
            {"waiting", t.waiting}, {"requestsVersion", t.requestsVersion}, {"kitchenPending", t.kitchenPending}};
}

static ScannerServer::Reply json(const QJsonDocument &doc) { return {200, doc.toJson(QJsonDocument::Compact), "application/json"}; }

static ScannerServer::Reply tables(const QString &method, const QString &path, const QUrlQuery &query, const QByteArray &body, const User &me) {
    if (!StoreConfigRepository::load().restaurant) return text(404, "NOT_RESTAURANT", "La tienda no está en modo restaurante");
    // Los mismos que ven Mesas en la computadora (ver MainWindow), más cocina, que abajo solo llega a lo suyo.
    if (!me.canSell() && !me.has(Perm::Mesas) && !me.has(Perm::MesasAdmin) && !me.has(Perm::Cocina))
        return text(403, "NO_TABLES_PERMISSION", "%1 no puede atender mesas: pide a un administrador ese permiso", {me.fullName});
    if (path == "/mesas") {
        QJsonArray list;
        for (const DiningTable &t : RestaurantRepository::tables()) list.append(tableJson(t, me));
        return json(QJsonDocument(list));
    }
    if (path == "/menu") { // la carta del mesero: lo que se puede pedir en mesa
        QJsonArray list;
        for (const Product &p : ProductRepository::all())
            if (!p.soldByWeight)
                list.append(QJsonObject{{"code", p.barcode}, {"title", p.title}, {"price", p.price},
                                        {"category", p.category}, {"description", p.description},
                                        {"thumb", p.imageSize > 0 ? thumbnail(ProductRepository::image(p.id), 200) : QString()}}); // nítida en los cuadros del mesero
        return json(QJsonDocument(list));
    }
    // Una mesa juntada a otra se atiende con la cuenta de esa otra.
    auto table = RestaurantRepository::billTable(query.queryItemValue("id").toInt());
    if (!table) return text(404, "TABLE_NOT_FOUND", "No existe esa mesa");
    if (path.startsWith("/cocina")) { // pantalla del cocinero; un gerente o admin también puede marcar
        if (!me.has(Perm::Cocina) && !freely(me, Perm::MesasAdmin)) return text(403, "KITCHEN_ONLY", "Solo cocina marca platillos listos");
        if (table->sessionId < 0) return text(409, "TABLE_FREE", "%1 está libre: ábrela primero con sus comensales", {table->name});
        if (path == "/cocina") {
            QJsonObject o = tableJson(*table, me);
            QJsonArray items;
            for (const TableItem &it : RestaurantRepository::kitchenItems(table->sessionId))
                items.append(QJsonObject{{"id", it.id}, {"title", it.title}, {"qty", it.quantity}, {"note", it.note}, {"done", it.done}});
            o["items"] = items;
            return json(QJsonDocument(o));
        }
        if (path != "/cocina/listo") return text(404, "UNKNOWN_ROUTE", "Ruta desconocida");
        if (method != "POST") return text(405, "POST_REQUIRED", "Usa POST para cambiar datos");
        if (!RestaurantRepository::markDone(table->sessionId, query.queryItemValue("item").toInt()))
            return text(409, "ITEM_ALREADY_DONE", "Ese platillo ya estaba listo o ya no está en la mesa");
        return text(200, "ITEM_DONE", "Platillo listo en %1", {table->name});
    }
    if (me.isCocinero()) return text(403, "COOK_KITCHEN_ONLY", "El cocinero solo ve los pedidos y marca platillos listos");
    if (path == "/mesa") {
        QJsonObject o = tableJson(*table, me);
        QJsonArray items;
        for (const TableItem &it : RestaurantRepository::items(table->sessionId))
            items.append(QJsonObject{{"title", it.title}, {"qty", it.quantity}, {"price", it.unitPrice}, {"note", it.note}});
        o["items"] = items;
        QJsonArray requests; // lo que pidió el cliente desde el menú web
        for (const TableRequest &r : RestaurantRepository::requests(table->sessionId)) {
            QJsonArray lines;
            for (const TableItem &it : r.lines)
                lines.append(QJsonObject{{"title", it.title}, {"qty", it.quantity}, {"price", it.unitPrice}, {"note", it.note},
                                         {"code", [&] { const auto p = ProductRepository::findById(it.productId); return p ? p->barcode : QString(); }()}}); // foto en la app
            requests.append(QJsonObject{{"id", r.id}, {"kind", r.kind}, {"note", r.note}, {"lines", lines}});
        }
        o["requests"] = requests;
        return json(QJsonDocument(o));
    }
    if (method != "POST") return text(405, "POST_REQUIRED", "Usa POST para cambiar datos");

    if (path == "/mesa/abrir") {
        bool ok;
        const int guests = query.queryItemValue("guests").toInt(&ok);
        if (!ok || guests < 1 || guests > table->seats) return text(400, "GUESTS_RANGE", "Comensales: de 1 a %1", {QString::number(table->seats)});
        if (table->sessionId >= 0) return text(409, "TABLE_TAKEN", "%1 ya está ocupada (la atiende %2)", {table->name, table->waiterName});
        if (RestaurantRepository::open(table->id, me, guests) < 0) return text(409, "TABLE_OPEN_FAILED", "No se pudo abrir la mesa; vuelve a intentar");
        const QString name = table->name;
        table = RestaurantRepository::table(table->id);
        const bool printed = kitchenPrinter && table && kitchenPrinter(*table, {});
        return printed ? text(200, "TABLE_ASSIGNED", "%1 queda a tu cargo", {name})
                       : text(200, "TABLE_ASSIGNED_NOT_PRINTED", "%1 queda a tu cargo. No se imprimió el aviso a cocina", {name});
    }
    if (table->sessionId < 0) return text(409, "TABLE_FREE", "%1 está libre: ábrela primero con sus comensales", {table->name});
    if (table->waiterId != me.id && !freely(me, Perm::MesasAdmin))
        return text(403, "TABLE_OTHER_WAITER", "%1 la atiende %2", {table->name, table->waiterName});

    if (path == "/mesa/pedido") {
        QVector<TableItem> items;
        if (const auto problem = RestaurantRepository::parseOrder(QJsonDocument::fromJson(body).array(), &items))
            return text(400, problem->key, problem->spanish, problem->args);
        if (!RestaurantRepository::addItems(table->sessionId, items)) return text(500, "ORDER_SAVE_FAILED", "No se pudo guardar el pedido");
        table->orderNumber = RestaurantRepository::orderCount(table->sessionId);
        const bool printed = kitchenPrinter && kitchenPrinter(*table, items);
        return printed ? text(200, "ORDER_SENT", "Pedido de %1 enviado a cocina", {table->name})
                       : text(200, "ORDER_NOT_PRINTED", "Pedido de %1 guardado, pero NO se imprimió: avisa a cocina", {table->name});
    }
    if (path == "/mesa/atender") { // ok=1: la preorden se confirmó con el cliente y va a cocina; ok=0: se descarta
        const auto request = RestaurantRepository::request(table->sessionId, query.queryItemValue("req").toInt());
        if (!request) return text(404, "REQUEST_ALREADY_HANDLED", "Ya la había atendido alguien");
        if (request->kind == "cliente") { // se identificó sin mesero: queda en la cuenta solo si el mesero lo confirma con él
            const QJsonObject c = request->raw.first().toObject();
            const bool yes = query.queryItemValue("ok") == "1";
            if (yes && !RestaurantRepository::setCustomer(table->sessionId, c.value("id").toInt(), c.value("diner").toString()))
                return text(500, "CUSTOMER_CONFIRM_FAILED", "No se pudo registrar al cliente; vuelve a intentar");
            RestaurantRepository::resolveRequest(table->sessionId, request->id, me.id);
            return yes ? text(200, "CUSTOMER_CONFIRMED", "Cliente registrado en la cuenta de %1", {table->name})
                       : text(200, "REQUEST_HANDLED", "Atendido");
        }
        const bool confirm = request->kind == "preorden" && query.queryItemValue("ok") == "1";
        if (confirm) {
            if (request->lines.isEmpty()) return text(409, "PREORDER_UNAVAILABLE", "Los productos de esa preorden ya no están disponibles: descártala");
            if (!RestaurantRepository::addItems(table->sessionId, request->lines, request->id, me.id)) return text(500, "ORDER_SAVE_FAILED", "No se pudo guardar el pedido");
        } else {
            RestaurantRepository::resolveRequest(table->sessionId, request->id, me.id);
            return text(200, "REQUEST_HANDLED", "Atendido");
        }
        table->orderNumber = RestaurantRepository::orderCount(table->sessionId);
        const bool printed = kitchenPrinter && kitchenPrinter(*table, request->lines);
        return printed ? text(200, "PREORDER_SENT", "Preorden de %1 enviada a cocina", {table->name})
                       : text(200, "PREORDER_NOT_PRINTED", "Preorden de %1 guardada, pero NO se imprimió: avisa a cocina", {table->name});
    }
    if (path == "/mesa/quitar" || path == "/mesa/nota") { // un platillo de una preorden: quitarlo o cambiar su nota; "de" = renglones que veía
        const auto request = RestaurantRepository::request(table->sessionId, query.queryItemValue("req").toInt());
        if (!request || request->kind != "preorden") return text(404, "PREORDER_GONE", "Esa preorden ya se atendió");
        const int line = query.queryItemValue("linea").toInt();
        QJsonArray lines = request->raw;
        if (query.queryItemValue("de").toInt() != lines.size() || line < 0 || line >= lines.size())
            return text(409, "PREORDER_CHANGED", "La preorden cambió: revísala y vuelve a intentar"); // no tocar el equivocado
        if (path == "/mesa/nota") {
            const QString note = query.queryItemValue("nota", QUrl::FullyDecoded).simplified();
            if (note.size() > 100) return text(400, "NOTE_TOO_LONG", "La nota es muy larga (máximo 100 letras)");
            QJsonObject o = lines[line].toObject();
            o["note"] = note;
            lines[line] = o;
            if (!RestaurantRepository::setPreorder(table->sessionId, request->id, lines)) return text(404, "PREORDER_GONE", "Esa preorden ya se atendió");
            return note.isEmpty() ? text(200, "NOTE_REMOVED", "Nota quitada") : text(200, "NOTE_SAVED", "Nota guardada");
        }
        lines.removeAt(line);
        const bool ok = lines.isEmpty() ? RestaurantRepository::resolveRequest(table->sessionId, request->id, me.id)
                                        : RestaurantRepository::setPreorder(table->sessionId, request->id, lines);
        if (!ok) return text(404, "PREORDER_GONE", "Esa preorden ya se atendió");
        return lines.isEmpty() ? text(200, "PREORDER_DISCARDED", "Era el último platillo: preorden descartada")
                              : text(200, "PREORDER_ITEM_REMOVED", "Platillo quitado de la preorden");
    }
    if (path == "/mesa/cuenta") {
        if (!RestaurantRepository::requestBill(table->sessionId)) return text(409, "BILL_ALREADY_REQUESTED", "La cuenta ya se había pedido");
        return text(200, "BILL_REQUESTED", "%1 pidió la cuenta", {table->name});
    }
    return text(404, "UNKNOWN_ROUTE", "Ruta desconocida");
}

ScannerServer::Reply handle(const QString &method, const QString &path, const QUrlQuery &query, const QByteArray &body) {
    const User &user = SessionManager::instance().currentUser();
    if (path == "/login") return method == "POST" ? login(body) : text(405, "POST_REQUIRED", "Usa POST para cambiar datos");
    if (path == "/logout") {
        sessions().remove(query.queryItemValue("t"));
        return text(200, "LOGGED_OUT", "Sesión cerrada");
    }
    if (path == "/session" || path == "/menu" || path.startsWith("/mesa") || path.startsWith("/cocina")) {
        const auto me = phoneUser(query);
        if (!me) return text(401, "LOGIN_REQUIRED", "Inicia sesión en la app con tu usuario del POS");
        // La app muestra solo los modos que esta persona puede usar.
        if (path == "/session")
            return json(QJsonDocument(QJsonObject{{"user", me->fullName}, {"canManageProducts", freely(*me, Perm::Productos)}, {"cook", me->isCocinero()},
                                                  {"restaurant", StoreConfigRepository::load().restaurant}}));
        return tables(method, path, query, body, *me);
    }
    // Sugerencias mientras se escribe en la app: nombre o código, solo productos activos.
    if (path == "/search") {
        const QString term = query.queryItemValue("q", QUrl::FullyDecoded).trimmed().left(60);
        QJsonArray found;
        if (term.size() >= 2) {
            const QVector<Product> products = ProductRepository::search(term);
            for (int i = 0; i < products.size() && i < 8; ++i) {
                const Product &p = products[i];
                found.append(QJsonObject{{"code", p.barcode}, {"title", p.title}, {"soldByWeight", p.soldByWeight != ByPiece}, {"soldByVolume", p.soldByWeight == ByVolume},
                                         {"price", p.soldByWeight ? p.price * 1000 : p.price}, // por kg, como en pantalla
                                         {"thumb", p.imageSize > 0 ? thumbnail(ProductRepository::image(p.id), 96) : QString()}});
            }
        }
        return {200, QJsonDocument(found).toJson(QJsonDocument::Compact), "application/json"};
    }
    const QString code = query.queryItemValue("code");
    if (!ScannerServer::isValidCode(code)) return text(400, "INVALID_BARCODE", "Código de barras no válido");
    auto product = ProductRepository::findByBarcode(code);
    if (!product) return text(404, "PRODUCT_NOT_FOUND", "No existe un producto con ese código de barras");
    if (path == "/scan") return text(200, "ADDED_TO_TICKET", "Agregado al ticket: %1", {product->title}); // ScannerServer lo manda a Ventas

    if (path == "/product") {
        const QJsonObject o{{"title", product->title}, {"stock", product->stock}, {"soldByWeight", product->soldByWeight != ByPiece},
                            {"soldByVolume", product->soldByWeight == ByVolume}, // con soldByWeight: litros, no kg
                            {"trackStock", product->trackStock}, {"hasImage", !product->image.isEmpty()},
                            {"price", product->soldByWeight ? product->price * 1000 : product->price}, // por kg
                            {"category", product->category}, {"active", product->active},
                            {"thumb", thumbnail(product->image, 240)}, // para el editor del teléfono
                            {"user", user.fullName}, {"canEditPhoto", freely(user, Perm::Productos)}};
        return {200, QJsonDocument(o).toJson(QJsonDocument::Compact), "application/json"};
    }
    if (method != "POST") return text(405, "POST_REQUIRED", "Usa POST para cambiar datos");

    double qty;
    if (path == "/stock") {
        // Como en la PC: el vendedor no ve Productos ni cambia existencias.
        if (!freely(user, Perm::Productos))
            return text(403, "NO_STOCK_PERMISSION", "%1 no puede sumar inventario: abre sesión en el POS como gerente o administrador", {user.fullName});
        if (!parseQuantity(query, &qty)) return text(400, "INVALID_QUANTITY", "Cantidad no válida");
        if (!product->trackStock && !ProductRepository::compositeIds().contains(product->id))
            return text(400, "STOCK_NOT_TRACKED", "%1 no lleva inventario: marca Controlar inventario en Productos", {product->title});
        if (!ProductRepository::addStock(*product, qty, user)) return text(500, "STOCK_SAVE_FAILED", "No se pudo guardar la entrada");
        return product->soldByWeight == ByVolume
            ? text(200, "STOCK_ADDED_ML", "+%1 ml a %2, registrado a nombre de %3", {QString::number(qty), product->title, user.fullName})
            : product->soldByWeight
            ? text(200, "STOCK_ADDED_GRAMS", "+%1 g a %2, registrado a nombre de %3", {QString::number(qty), product->title, user.fullName})
            : text(200, "STOCK_ADDED_PIECES", "+%1 pzs a %2, registrado a nombre de %3", {QString::number(qty), product->title, user.fullName});
    }
    if (path == "/return") {
        if (StoreConfigRepository::load().restaurant) return text(403, "NO_RETURNS_IN_RESTAURANT", "En un restaurante no hay devoluciones");
        // En el teléfono no hay quién autorice: con candado, se hace en la caja.
        if (!freely(user, Perm::Devoluciones))
            return text(403, "NO_RETURN_PERMISSION", "%1 no puede registrar devoluciones desde el teléfono: hazla en la caja, con autorización", {user.fullName});
        if (!parseQuantity(query, &qty)) return text(400, "INVALID_QUANTITY", "Cantidad no válida");
        ReturnRecord ret;
        ret.saleId = query.queryItemValue("sale").toInt();
        ret.productId = product->id;
        ret.productTitle = product->title;
        ret.lotId = product->scannedLot;
        ret.quantity = qty;
        ret.reason = query.queryItemValue("reason", QUrl::FullyDecoded).trimmed().left(500);
        ret.defect = query.queryItemValue("type") != "politica";
        ret.userId = user.id;
        ret.sellerName = user.fullName;
        ret.timestamp = QDateTime::currentDateTime();
        QString error;
        QVector<ReturnRecord> rows;
        if (!SaleRepository::createReturn(ret, &error, &rows)) return text(400, "RETURN_REJECTED", "%1", {error});
        double refund = 0;
        for (const ReturnRecord &r : rows) {
            TelegramService::notifyReturn(r);
            refund += r.refund - r.credited; // lo fiado se descontó de su saldo: no se le entrega
        }
        if (rows.size() > 1) { // NxM de categoría: se registró con los otros productos de la promoción
            QStringList list;
            for (const ReturnRecord &r : rows) list << QString("%1 ×%2").arg(r.productTitle).arg(r.quantity, 0, 'g', 6);
            return text(200, "RETURN_DONE_PROMO", "Devolución de la promoción completa: %1, a nombre de %2. Reembolsa $%3",
                        {list.join(", "), user.fullName, QString::number(refund, 'f', 2)});
        }
        return product->soldByWeight == ByVolume
            ? text(200, "RETURN_DONE_ML", "Devolución: %1 ml de %2, a nombre de %3. Reembolsa $%4", {QString::number(qty), product->title, user.fullName, QString::number(refund, 'f', 2)})
            : product->soldByWeight
            ? text(200, "RETURN_DONE_GRAMS", "Devolución: %1 g de %2, a nombre de %3. Reembolsa $%4", {QString::number(qty), product->title, user.fullName, QString::number(refund, 'f', 2)})
            : text(200, "RETURN_DONE_PIECES", "Devolución: %1 pzs de %2, a nombre de %3. Reembolsa $%4", {QString::number(qty), product->title, user.fullName, QString::number(refund, 'f', 2)});
    }
    if (path == "/edit") { // datos básicos desde el teléfono; los campos personalizados se quedan como están
        if (!freely(user, Perm::Productos))
            return text(403, "NO_EDIT_PERMISSION", "%1 no puede editar productos: abre sesión en el POS como gerente o administrador", {user.fullName});
        const QUrlQuery form(QString::fromUtf8(body).replace('+', "%20"));
        const QString title = form.queryItemValue("title", QUrl::FullyDecoded).trimmed();
        const QString category = form.queryItemValue("category", QUrl::FullyDecoded).trimmed();
        bool ok;
        const double price = form.queryItemValue("price").toDouble(&ok);
        if (title.isEmpty() || title.size() > 200) return text(400, "NAME_REQUIRED", "El nombre es obligatorio (máximo 200 letras)");
        if (category.size() > 100) return text(400, "CATEGORY_TOO_LONG", "La categoría es muy larga");
        if (!ok || price <= 0 || price > 10000000) return text(400, "INVALID_PRICE", "Precio no válido");
        product->title = title;
        product->category = category;
        product->price = product->soldByWeight ? price / 1000 : price; // llega por kg
        product->active = form.queryItemValue("active") != "0";
        if (!ProductRepository::updateBasics(*product)) return text(500, "PRODUCT_SAVE_FAILED", "No se pudo guardar el producto");
        return text(200, "PRODUCT_UPDATED", "Producto actualizado: %1", {product->title});
    }
    if (path == "/photo") {
        if (!freely(user, Perm::Productos))
            return text(403, "NO_PHOTO_PERMISSION", "%1 no puede cambiar fotos: abre sesión en el POS como gerente o administrador", {user.fullName});
        QImage img;
        if (!img.loadFromData(body)) return text(400, "INVALID_PHOTO", "La foto no es una imagen válida");
        if (!ProductRepository::setImage(product->id, ProductRepository::encodeImage(img))) return text(500, "PHOTO_SAVE_FAILED", "No se pudo guardar la foto");
        return text(200, "PHOTO_SAVED", "Foto guardada para %1", {product->title});
    }
    return text(404, "UNKNOWN_ROUTE", "Ruta desconocida");
}

}
