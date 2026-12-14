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
        return json(QJsonDocument(QJsonObject{
            {"store", cfg.storeName}, {"table", seat->name}, {"status", table->status}, {"open", open},
            {"waiter", open ? table->waiterName : QString()},
            {"waiterPhoto", open && !UserRepository::photo(table->waiterId).isEmpty()},
            {"items", items}, {"total", table->total}, {"pending", pending},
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
    if (table->sessionId < 0) return text(409, "Espera a que te asignen mesero para pedir.");

    if (path == "/api/preorden") {
        QVector<TableItem> items;
        const QString error = RestaurantRepository::parseOrder(QJsonDocument::fromJson(body).array(), &items);
        if (!error.isEmpty()) return text(400, error);
        QJsonArray clean; // se guarda lo validado, no lo que mandó el teléfono
        for (const TableItem &it : items) {
            const auto p = ProductRepository::findById(it.productId);
            clean.append(QJsonObject{{"code", p ? p->barcode : QString()}, {"qty", it.quantity}, {"note", it.note}});
        }
        if (!RestaurantRepository::addRequest(table->sessionId, "preorden", QJsonDocument(clean).toJson(QJsonDocument::Compact)))
            return text(429, "Ya enviaste varios pedidos: espera a que tu mesero los confirme.");
        return text(200, "Listo: tu mesero va a confirmar tu pedido contigo.");
    }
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
