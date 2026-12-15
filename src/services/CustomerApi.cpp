#include "include/CustomerApi.h"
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

static Reply text(int status, const QString &msg) { return {status, msg.toUtf8()}; }

// Renglones guardados ({code, qty, note}) con su nombre actual, en el mismo orden (el cliente los quita por posición).
static QJsonArray titled(const QJsonArray &raw) {
    QJsonArray out;
    for (const QJsonValue &v : raw) {
        const QJsonObject o = v.toObject();
        const auto p = ProductRepository::findByBarcode(o.value("code").toString());
        out.append(QJsonObject{{"title", p ? p->title : QString("(ya no disponible)")}, {"qty", o.value("qty")}, {"note", o.value("note")}});
    }
    return out;
}
static Reply json(const QJsonDocument &doc) { return {200, doc.toJson(QJsonDocument::Compact), "application/json"}; }
static Reply image(const QByteArray &bytes) {
    if (bytes.isEmpty()) return text(404, "Sin foto");
    return {200, bytes, bytes.startsWith("\x89PNG") ? "image/png" : "image/jpeg"};
}

Reply handle(const QString &method, const QString &path, const QUrlQuery &query, const QByteArray &body) {
    const StoreConfig cfg = StoreConfigRepository::load();
    if (!cfg.restaurant) return text(404, "El menú no está disponible");
    if (path == "/img") {
        const QString code = query.queryItemValue("code");
        if (!ScannerServer::isValidCode(code)) return text(400, "Código no válido");
        const auto p = ProductRepository::findByBarcode(code);
        return p && p->active ? image(p->image) : text(404, "Sin foto");
    }
    if (path == "/personaje-foto") {
        if (!cfg.gameGuess) return text(404, "Sin foto");
        return image(RestaurantRepository::characterPhoto(query.queryItemValue("id").toInt()));
    }
    if (path == "/modelo") {
        const QString code = query.queryItemValue("code");
        if (!cfg.menu3d || !ScannerServer::isValidCode(code)) return text(404, "Sin modelo 3D");
        const auto p = ProductRepository::findByBarcode(code);
        const QByteArray glb = p && p->active ? ProductRepository::model(p->id) : QByteArray();
        return glb.isEmpty() ? text(404, "Sin modelo 3D") : Reply{200, glb, "model/gltf-binary", "Cache-Control: max-age=3600\r\n"};
    }

    const int tableId = query.queryItemValue("mesa").toInt();
    if (!RestaurantRepository::checkKey(tableId, query.queryItemValue("k")))
        return text(403, "Este código QR no es válido. Pide ayuda a tu mesero.");
    const auto seat = RestaurantRepository::table(tableId);
    const auto table = RestaurantRepository::billTable(tableId); // juntada: la cuenta es la de la otra mesa
    if (!seat || !table) return text(404, "No existe esa mesa");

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
            items.append(QJsonObject{{"title", it.title}, {"qty", it.quantity}, {"price", it.unitPrice}, {"note", it.note}});
        for (const TableRequest &r : RestaurantRepository::requests(table->sessionId)) pending.append(r.kind);
        const bool open = table->sessionId >= 0;
        int waitingItems = 0; // platillos pedidos antes de tener mesero, guardados en la mesa
        QJsonArray preorders;  // por confirmar: el cliente puede quitar renglones; id 0 = el pedido en espera
        if (!open) {
            const QJsonArray waiting = QJsonDocument::fromJson(RestaurantRepository::waitingOrder(table->id).toUtf8()).array();
            for (const QJsonValue &v : waiting) waitingItems += v.toObject().value("qty").toInt();
            if (!waiting.isEmpty()) preorders.append(QJsonObject{{"id", 0}, {"lines", titled(waiting)}});
        }
        for (const TableRequest &r : RestaurantRepository::requests(table->sessionId))
            if (r.kind == "preorden") preorders.append(QJsonObject{{"id", r.id}, {"lines", titled(r.raw)}});
        return json(QJsonDocument(QJsonObject{
            {"store", cfg.storeName}, {"table", seat->name}, {"status", table->status}, {"open", open},
            {"waiter", open ? table->waiterName : QString()},
            {"waiterPhoto", open && !UserRepository::photo(table->waiterId).isEmpty()},
            {"items", items}, {"total", table->total}, {"pendingTotal", table->pendingTotal}, {"pending", pending},
            {"waitingItems", waitingItems}, {"preorders", preorders},
            {"rated", open && RestaurantRepository::rated(table->sessionId)},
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
        return table->sessionId >= 0 ? image(UserRepository::photo(table->waiterId)) : text(404, "Sin mesero");

    if (method != "POST") return text(405, "Usa POST");
    if (path == "/api/cancelar") { // id 0 = pedido en espera; sin "linea" se cancela completo
        const int id = query.queryItemValue("id").toInt();
        bool one;
        const int line = query.queryItemValue("linea").toInt(&one);
        QJsonArray lines;
        if (id == 0) {
            if (table->sessionId >= 0) return text(409, "Ya tienes mesero: tu pedido le llegó");
            lines = QJsonDocument::fromJson(RestaurantRepository::waitingOrder(table->id).toUtf8()).array();
        } else {
            const auto r = RestaurantRepository::request(table->sessionId, id);
            if (!r || r->kind != "preorden") return text(409, "Tu mesero ya atendió ese pedido");
            lines = r->raw;
        }
        if (lines.isEmpty()) return text(409, "Ese pedido ya no está");
        if (one && (line < 0 || line >= lines.size())) return text(400, "Ese platillo ya no está en el pedido");
        if (one && query.hasQueryItem("de") && query.queryItemValue("de").toInt() != lines.size())
            return text(409, "Tu pedido cambió desde otro teléfono: revísalo y vuelve a intentar"); // no quitar el equivocado
        if (one) lines.removeAt(line);
        else lines = {};
        const bool ok = id == 0 ? RestaurantRepository::setWaitingOrder(table->id, lines)
                                : RestaurantRepository::setPreorder(table->sessionId, id, lines);
        if (!ok) return text(409, "Tu mesero ya atendió ese pedido");
        return text(200, lines.isEmpty() ? "Pedido cancelado." : "Quitamos ese platillo.");
    }
    if (path == "/api/preorden") {
        QVector<TableItem> items;
        const QString error = RestaurantRepository::parseOrder(QJsonDocument::fromJson(body).array(), &items);
        if (!error.isEmpty()) return text(400, error);
        QJsonArray clean; // se guarda lo validado, no lo que mandó el teléfono
        for (const TableItem &it : items) {
            const auto p = ProductRepository::findById(it.productId);
            clean.append(QJsonObject{{"code", p ? p->barcode : QString()}, {"qty", it.quantity}, {"note", it.note}});
        }
        if (table->sessionId < 0) { // sin mesero: se guarda en la mesa (azul) y llega como preorden al abrirla
            if (!RestaurantRepository::addWaitingOrder(table->id, clean))
                return text(429, "Tu pedido ya es muy grande: espera a tu mesero para agregar más.");
            return text(200, "Listo: tu pedido llegará a tu mesero en cuanto te lo asignen.");
        }
        if (!RestaurantRepository::addRequest(table->sessionId, "preorden", QJsonDocument(clean).toJson(QJsonDocument::Compact)))
            return text(429, "Ya enviaste varios pedidos: espera a que tu mesero los confirme.");
        return text(200, "Listo: tu mesero va a confirmar tu pedido contigo.");
    }
    if (table->sessionId < 0) return text(409, "Espera a que te asignen mesero.");
    if (path == "/api/servicio") {
        const QString kind = query.queryItemValue("tipo");
        if (kind == "cuenta") {
            RestaurantRepository::requestBill(table->sessionId); // falla si ya la habían pedido: da igual
            return text(200, "Tu mesero te lleva la cuenta.");
        }
        const QString note = query.queryItemValue("nota", QUrl::FullyDecoded).simplified();
        if (kind != "complementos" && kind != "platos") return text(400, "Servicio desconocido");
        if (note.size() > 100) return text(400, "La nota es muy larga (máximo 100 letras)");
        RestaurantRepository::addRequest(table->sessionId, kind, note); // repetido: el aviso ya está
        return text(200, "Avisamos a tu mesero.");
    }
    if (path == "/api/calificar") {
        const QJsonObject o = QJsonDocument::fromJson(body).object();
        const int stars = o.value("stars").toInt();
        const QString comment = o.value("comment").toString().trimmed();
        if (stars < 1 || stars > 5) return text(400, "Elige de 1 a 5 estrellas");
        if (comment.size() >= 255) return text(400, "El comentario debe tener menos de 255 letras");
        if (!RestaurantRepository::rate(table->sessionId, table->waiterId, stars, comment)) return text(409, "Ya calificaste esta visita. ¡Gracias!");
        return text(200, "¡Gracias por tu calificación!");
    }
    return text(404, "Ruta desconocida");
}

}
