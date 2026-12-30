#include "include/CustomerApi.h"
#include "include/AttemptLock.h"
#include "../database/include/CustomerRepository.h"
#include "../database/include/ProductRepository.h"
#include "../database/include/RestaurantRepository.h"
#include "../database/include/StoreConfigRepository.h"
#include "../database/include/UserRepository.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

namespace CustomerApi {

using Reply = ScannerServer::Reply;

// Aviso con clave para que la web lo traduzca (ver ScannerServer::message).
static Reply text(int status, const char *key, const QString &spanish, const QStringList &args = {}) {
    return ScannerServer::message(status, key, spanish, args);
}

// Renglones guardados ({code, qty, note}) con su nombre actual, en el mismo orden (el cliente los quita por posición).
static QJsonArray titled(const QJsonArray &raw) {
    QJsonArray out;
    for (const QJsonValue &v : raw) {
        const QJsonObject o = v.toObject();
        const auto p = ProductRepository::findByBarcode(o.value("code").toString());
        // "gone": la web pone "(ya no disponible)" en el idioma del cliente.
        out.append(QJsonObject{{"title", p ? p->title : QString("(ya no disponible)")}, {"gone", !p}, {"qty", o.value("qty")},
                               {"note", o.value("note")}, {"diner", o.value("diner")}});
    }
    return out;
}
// Solo el primer nombre: la página la ve cualquiera en la mesa, no hace falta más para saber que quedó identificado.
static QString firstName(int customerId) {
    const auto c = customerId < 0 ? std::nullopt : CustomerRepository::find(customerId);
    return c ? c->name.section(' ', 0, 0) : QString();
}
// Visita ya cobrada que este navegador puede calificar: tiene que traer el código ("v") que recibió con la mesa abierta.
static std::optional<RateableVisit> graceVisit(int tableId, const QUrlQuery &query) {
    const auto visit = RestaurantRepository::lastVisitToRate(tableId);
    const QString key = query.queryItemValue("v");
    if (!visit || visit->rateKey.size() < 16 || key != visit->rateKey) return std::nullopt;
    return visit;
}
static Reply json(const QJsonDocument &doc) { return {200, doc.toJson(QJsonDocument::Compact), "application/json"}; }
static Reply image(const QByteArray &bytes) {
    if (bytes.isEmpty()) return text(404, "NO_PHOTO", "Sin foto");
    return {200, bytes, bytes.startsWith("\x89PNG") ? "image/png" : "image/jpeg"};
}

// Modo tienda: el menú se consulta y se pide en el mostrador. Sin mesa ni clave (el mismo QR para todos), así que solo
// enseña las categorías elegidas en Configuración.
static Reply counterMenu(const StoreConfig &cfg, const QString &path, const QUrlQuery &query) {
    const Reply unavailable = text(404, "MENU_UNAVAILABLE", "El menú no está disponible");
    if (cfg.menuCategories.isEmpty() || !query.queryItemValue("mesa").isEmpty()) return unavailable; // con mesa: QR de cuando era restaurante
    if (path == "/api/local") return json(QJsonDocument(QJsonObject{{"store", cfg.storeName}, {"design", cfg.menuDesign}}));
    if (path == "/api/menu") {
        QJsonArray list;
        for (const Product &p : ProductRepository::all())
            if (cfg.menuCategories.contains(p.category)) // a granel: el precio guardado es por gramo o mililitro
                list.append(QJsonObject{{"code", p.barcode}, {"title", p.title}, {"price", p.soldByWeight ? p.price * 1000 : p.price},
                                        {"kg", p.soldByWeight == ByWeight}, {"l", p.soldByWeight == ByVolume}, {"category", p.category}, {"description", p.description},
                                        {"img", !p.image.isEmpty()}});
        return json(QJsonDocument(list));
    }
    if (path == "/img") {
        const QString code = query.queryItemValue("code");
        if (!ScannerServer::isValidCode(code)) return text(400, "INVALID_BARCODE", "Código de barras no válido");
        const auto p = ProductRepository::findByBarcode(code);
        return p && p->active && cfg.menuCategories.contains(p->category) ? image(p->image) : text(404, "NO_PHOTO", "Sin foto");
    }
    return unavailable;
}

Reply handle(const QString &method, const QString &path, const QUrlQuery &query, const QByteArray &body) {
    const StoreConfig cfg = StoreConfigRepository::load();
    if (!cfg.restaurant) return counterMenu(cfg, path, query);
    // Otra caja pudo apagarlo: esta sigue escuchando hasta que se vuelva a iniciar sesión.
    if (!cfg.tableMenu) return text(404, "MENU_UNAVAILABLE", "El menú no está disponible");
    if (path == "/img") {
        const QString code = query.queryItemValue("code");
        if (!ScannerServer::isValidCode(code)) return text(400, "INVALID_BARCODE", "Código de barras no válido");
        const auto p = ProductRepository::findByBarcode(code);
        return p && p->active ? image(p->image) : text(404, "NO_PHOTO", "Sin foto");
    }
    if (path == "/personaje-foto") {
        if (!cfg.gameGuess) return text(404, "NO_PHOTO", "Sin foto");
        return image(RestaurantRepository::characterPhoto(query.queryItemValue("id").toInt()));
    }
    if (path == "/modelo") {
        const QString code = query.queryItemValue("code");
        if (!cfg.menu3d || !ScannerServer::isValidCode(code)) return text(404, "NO_3D_MODEL", "Sin modelo 3D");
        const auto p = ProductRepository::findByBarcode(code);
        const QByteArray glb = p && p->active ? ProductRepository::model(p->id) : QByteArray();
        return glb.isEmpty() ? text(404, "NO_3D_MODEL", "Sin modelo 3D") : Reply{200, glb, "model/gltf-binary", "Cache-Control: max-age=3600\r\n"};
    }

    const int tableId = query.queryItemValue("mesa").toInt();
    if (!RestaurantRepository::checkKey(tableId, query.queryItemValue("k")))
        return text(403, "INVALID_QR", "Este código QR no es válido. Pide ayuda a tu mesero.");
    const auto seat = RestaurantRepository::table(tableId);
    const auto table = RestaurantRepository::billTable(tableId); // juntada: la cuenta es la de la otra mesa
    if (!seat || !table) return text(404, "TABLE_NOT_FOUND", "No existe esa mesa");

    if (path == "/api/menu") {
        QJsonArray list;
        const QSet<int> models = cfg.menu3d ? ProductRepository::withModel() : QSet<int>();
        for (const Product &p : ProductRepository::all())
            if (!p.soldByWeight)
                list.append(QJsonObject{{"code", p.barcode}, {"title", p.title}, {"price", p.price}, {"category", p.category},
                                        {"description", p.description}, {"img", !p.image.isEmpty()},
                                        {"model", models.contains(p.id)}});
        return json(QJsonDocument(list));
    }
    if (path == "/api/mesa") {
        QJsonArray items, pending;
        for (const TableItem &it : RestaurantRepository::items(table->sessionId))
            items.append(QJsonObject{{"title", it.title}, {"qty", it.quantity}, {"price", it.unitPrice}, {"note", it.note}, {"diner", it.diner}});
        for (const TableRequest &r : RestaurantRepository::requests(table->sessionId)) pending.append(r.kind);
        const bool open = table->sessionId >= 0;
        const auto grace = open ? std::nullopt : graceVisit(seat->id, query); // ya cobrada: aún puede calificar
        int waitingItems = 0; // platillos pedidos antes de tener mesero, guardados en la mesa
        QJsonArray preorders;  // por confirmar: el cliente puede quitar renglones; id 0 = el pedido en espera
        if (!open) {
            const QJsonArray waiting = QJsonDocument::fromJson(RestaurantRepository::waitingOrder(table->id).toUtf8()).array();
            for (const QJsonValue &v : waiting) waitingItems += v.toObject().value("qty").toInt();
            if (!waiting.isEmpty()) preorders.append(QJsonObject{{"id", 0}, {"lines", titled(waiting)}});
        }
        // Cliente por confirmar: se identificó sin mesero (está en la mesa o ya le llegó al mesero).
        int pendingCustomer = open ? -1 : table->customerId;
        for (const TableRequest &r : RestaurantRepository::requests(table->sessionId)) {
            if (r.kind == "preorden") preorders.append(QJsonObject{{"id", r.id}, {"lines", titled(r.raw)}});
            if (r.kind == "cliente") pendingCustomer = r.raw.first().toObject().value("id").toInt(-1);
        }
        return json(QJsonDocument(QJsonObject{
            {"store", cfg.storeName}, {"table", seat->name}, {"status", table->status}, {"open", open},
            {"waiter", open ? table->waiterName : QString()},
            {"waiterPhoto", open && !UserRepository::photo(table->waiterId).isEmpty()},
            {"items", items}, {"total", table->total}, {"pendingTotal", table->pendingTotal}, {"pending", pending},
            {"waitingItems", waitingItems}, {"preorders", preorders},
            {"customer", firstName(open ? table->customerId : -1)}, {"customerPending", firstName(pendingCustomer)},
            {"rateWaiter", open ? table->waiterName : grace ? grace->waiterName : QString()},
            {"visitKey", open ? RestaurantRepository::rateKey(table->sessionId) : QString()},
            {"rated", open ? RestaurantRepository::rated(table->sessionId) : grace && RestaurantRepository::rated(grace->sessionId)},
            {"games", QJsonObject{{"truth", cfg.gameTruth}, {"guess", cfg.gameGuess}}},
            {"design", cfg.menuDesign}}));
    }
    if (path == "/api/retos") { // {"verdad": [...], "reto": [...]}; una lista vacía = las de fábrica
        QJsonObject result{{"verdad", QJsonArray()}, {"reto", QJsonArray()}};
        if (cfg.gameTruth)
            for (const GamePrompt &p : RestaurantRepository::prompts()) {
                QJsonArray list = result.value(p.kind).toArray();
                list.append(p.text);
                result[p.kind] = list;
            }
        return json(QJsonDocument(result));
    }
    if (path == "/api/personajes") { // vacío: el juego usa los personajes dibujados
        QJsonArray list;
        if (cfg.gameGuess)
            for (const GameCharacter &g : RestaurantRepository::characters()) list.append(QJsonObject{{"id", g.id}, {"name", g.name}});
        return json(QJsonDocument(list));
    }
    if (path == "/api/mesero-foto")
        return table->sessionId >= 0 ? image(UserRepository::photo(table->waiterId)) : text(404, "NO_WAITER", "Sin mesero");

    if (method != "POST") return text(405, "POST_REQUIRED", "Usa POST para cambiar datos");
    if (path == "/api/cancelar") { // id 0 = pedido en espera; sin "linea" se cancela completo
        const int id = query.queryItemValue("id").toInt();
        bool one;
        const int line = query.queryItemValue("linea").toInt(&one);
        QJsonArray lines;
        if (id == 0) {
            if (table->sessionId >= 0) return text(409, "WAITER_ALREADY_ASSIGNED", "Ya tienes mesero: tu pedido le llegó");
            lines = QJsonDocument::fromJson(RestaurantRepository::waitingOrder(table->id).toUtf8()).array();
        } else {
            const auto r = RestaurantRepository::request(table->sessionId, id);
            if (!r || r->kind != "preorden") return text(409, "ORDER_ALREADY_HANDLED", "Tu mesero ya atendió ese pedido");
            lines = r->raw;
        }
        if (lines.isEmpty()) return text(409, "ORDER_GONE", "Ese pedido ya no está");
        if (one && (line < 0 || line >= lines.size())) return text(400, "DISH_GONE", "Ese platillo ya no está en el pedido");
        if (one && query.hasQueryItem("de") && query.queryItemValue("de").toInt() != lines.size())
            return text(409, "ORDER_CHANGED_ELSEWHERE", "Tu pedido cambió desde otro teléfono: revísalo y vuelve a intentar"); // no quitar el equivocado
        if (one) lines.removeAt(line);
        else lines = {};
        const bool ok = id == 0 ? RestaurantRepository::setWaitingOrder(table->id, lines)
                                : RestaurantRepository::setPreorder(table->sessionId, id, lines);
        if (!ok) return text(409, "ORDER_ALREADY_HANDLED", "Tu mesero ya atendió ese pedido");
        return lines.isEmpty() ? text(200, "ORDER_CANCELLED", "Pedido cancelado.") : text(200, "DISH_REMOVED", "Quitamos ese platillo.");
    }
    if (path == "/api/nombre") { // el teléfono cambió su nombre para la cuenta: lo anterior pasa al nuevo
        const QString from = query.queryItemValue("de", QUrl::FullyDecoded).simplified();
        const QString to = query.queryItemValue("a", QUrl::FullyDecoded).simplified();
        if (from.isEmpty() || to.isEmpty() || from.size() > 20 || to.size() > 20) return text(400, "NAME_LENGTH", "El nombre debe tener de 1 a 20 letras");
        if (!RestaurantRepository::renameDiner(table->id, table->sessionId, from, to)) return text(500, "RENAME_FAILED", "No se pudo cambiar el nombre: intenta de nuevo.");
        return text(200, "RENAMED", "Listo: lo que pediste ahora está a nombre de %1.", {to});
    }
    if (path == "/api/preorden") {
        QVector<TableItem> items;
        if (const auto problem = RestaurantRepository::parseOrder(QJsonDocument::fromJson(body).array(), &items))
            return text(400, problem->key, problem->spanish, problem->args);
        QJsonArray clean; // se guarda lo validado, no lo que mandó el teléfono
        for (const TableItem &it : items) {
            const auto p = ProductRepository::findById(it.productId);
            clean.append(QJsonObject{{"code", p ? p->barcode : QString()}, {"qty", it.quantity}, {"note", it.note}, {"diner", it.diner}});
        }
        if (table->sessionId < 0) { // sin mesero: se guarda en la mesa (azul) y llega como preorden al abrirla
            if (!RestaurantRepository::addWaitingOrder(table->id, clean))
                return text(429, "ORDER_TOO_BIG", "Tu pedido ya es muy grande: espera a tu mesero para agregar más.");
            return text(200, "ORDER_QUEUED", "Listo: tu pedido llegará a tu mesero en cuanto te lo asignen.");
        }
        if (!RestaurantRepository::addRequest(table->sessionId, "preorden", QJsonDocument(clean).toJson(QJsonDocument::Compact)))
            return text(429, "TOO_MANY_ORDERS", "Ya enviaste varios pedidos: espera a que tu mesero los confirme.");
        return text(200, "ORDER_RECEIVED", "Listo: tu mesero va a confirmar tu pedido contigo.");
    }
    if (path == "/api/calificar") { // con la mesa abierta, o hasta RateGraceMinutes después de pedir la cuenta
        const auto grace = table->sessionId >= 0 ? std::nullopt : graceVisit(seat->id, query);
        if (table->sessionId < 0 && !grace) return text(409, "RATING_CLOSED", "Ya pasó el tiempo para calificar esta visita.");
        const QJsonObject o = QJsonDocument::fromJson(body).object();
        const int stars = o.value("stars").toInt();
        const QString comment = o.value("comment").toString().trimmed();
        if (stars < 1 || stars > 5) return text(400, "STARS_RANGE", "Elige de 1 a 5 estrellas");
        if (comment.size() >= 255) return text(400, "COMMENT_TOO_LONG", "El comentario debe tener menos de 255 letras");
        const bool ok = grace ? RestaurantRepository::rate(grace->sessionId, grace->waiterId, stars, comment)
                              : RestaurantRepository::rate(table->sessionId, table->waiterId, stars, comment);
        if (!ok) return text(409, "ALREADY_RATED", "Ya calificaste esta visita. ¡Gracias!");
        return text(200, "THANKS_FOR_RATING", "¡Gracias por tu calificación!");
    }
    if (path == "/api/cliente") { // número de cliente (no el id): al cobrar la mesa, su nombre y descuento van al ticket
        static QHash<int, AttemptLock> locks; // por mesa: quien adivina no bloquea a las demás
        AttemptLock &lock = locks[seat->id];
        if (lock.locked()) return text(429, "TOO_MANY_ATTEMPTS", "Demasiados intentos fallidos. Espera 30 segundos.");
        const auto c = CustomerRepository::findByNumber(query.queryItemValue("numero", QUrl::FullyDecoded).left(20));
        // Mismo mensaje si falla el número o el teléfono: no dice cuál números existen.
        if (!c || !CustomerRepository::phoneEndsWith(*c, query.queryItemValue("tel"))) {
            lock.failed(); // un acierto no borra los fallos: con su propio número, alguien seguiría adivinando sin límite
            return text(404, "CUSTOMER_MISMATCH", "El número de cliente o los dígitos del teléfono no coinciden. Revísalos o pregunta a tu mesero.");
        }
        const QString diner = query.queryItemValue("diner", QUrl::FullyDecoded).simplified().left(20); // como en parseOrder
        const bool ok = table->sessionId < 0 ? RestaurantRepository::setWaitingCustomer(table->id, c->id, diner) // sin mesero: pasa a la visita al abrirla
                                             : RestaurantRepository::setCustomer(table->sessionId, c->id, diner);
        if (!ok) return text(409, "CUSTOMER_REGISTER_FAILED", "No se pudo registrar: intenta de nuevo.");
        if (table->sessionId < 0)
            return text(200, "CUSTOMER_REGISTERED_PENDING", "¡Hola, %1! Haz tu pedido: tu mesero confirmará tu registro cuando lo tome.", {firstName(c->id)});
        return text(200, "CUSTOMER_REGISTERED", "¡Hola, %1! Quedaste registrado en esta cuenta.", {firstName(c->id)});
    }
    if (table->sessionId < 0) return text(409, "WAIT_FOR_WAITER", "Espera a que te asignen mesero.");
    if (path == "/api/servicio") {
        const QString kind = query.queryItemValue("tipo");
        if (kind == "cuenta") {
            RestaurantRepository::requestBill(table->sessionId); // falla si ya la habían pedido: da igual
            return text(200, "BILL_ON_ITS_WAY", "Tu mesero te lleva la cuenta.");
        }
        const QString note = query.queryItemValue("nota", QUrl::FullyDecoded).simplified();
        if (kind != "complementos" && kind != "platos") return text(400, "UNKNOWN_SERVICE", "Servicio desconocido");
        if (note.size() > 100) return text(400, "NOTE_TOO_LONG", "La nota es muy larga (máximo 100 letras)");
        RestaurantRepository::addRequest(table->sessionId, kind, note); // repetido: el aviso ya está
        return text(200, "WAITER_NOTIFIED", "Avisamos a tu mesero.");
    }
    return text(404, "UNKNOWN_ROUTE", "Ruta desconocida");
}

}
