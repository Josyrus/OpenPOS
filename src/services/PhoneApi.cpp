#include "include/PhoneApi.h"
#include "include/SessionManager.h"
#include "include/TelegramService.h"
#include "../database/include/ProductRepository.h"
#include "../database/include/SaleRepository.h"
#include "../database/include/UserRepository.h"
#include <QRandomGenerator>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QImage>
#include <QBuffer>
#include <QDateTime>

namespace PhoneApi {

static ScannerServer::Reply text(int status, const QString &msg) { return {status, msg.toUtf8() + "\n"}; }

// Foto chica en base64 para listas del teléfono: 8 fotos de 400 px pesarían cientos de KB por tecla.
static QString thumbnail(const QByteArray &image, int size) {
    QImage img;
    if (image.isEmpty() || !img.loadFromData(image)) return QString();
    img = img.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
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

// token -> id de usuario. Solo en memoria: al cerrar OpenPOS los teléfonos vuelven a iniciar sesión.
static QHash<QString, int> &sessions() {
    static QHash<QString, int> s;
    return s;
}

// Frena a quien intente adivinar contraseñas desde la red.
static int failedLogins = 0;
static QDateTime lockedUntil;

static ScannerServer::Reply login(const QByteArray &body) {
    const QDateTime now = QDateTime::currentDateTime();
    if (now < lockedUntil) return text(429, "Demasiados intentos fallidos. Espera 30 segundos.");
    const QUrlQuery form(QString::fromUtf8(body).replace('+', "%20"));
    const auto user = UserRepository::authenticate(form.queryItemValue("user", QUrl::FullyDecoded).trimmed(),
                                                   form.queryItemValue("pass", QUrl::FullyDecoded));
    if (!user) {
        if (++failedLogins >= 5) {
            failedLogins = 0;
            lockedUntil = now.addSecs(30);
        }
        return text(401, "Usuario o contraseña incorrectos, o usuario deshabilitado");
    }
    failedLogins = 0;
    quint32 bytes[4];
    QRandomGenerator::system()->fillRange(bytes); // impredecible: el token es la llave de la sesión
    const QString token = QByteArray(reinterpret_cast<const char *>(bytes), sizeof bytes).toHex();
    sessions().insert(token, user->id);
    const QJsonObject o{{"token", token}, {"user", user->fullName}};
    return {200, QJsonDocument(o).toJson(QJsonDocument::Compact), "application/json"};
}

std::optional<ScannerServer::Reply> guard(const QString &path, const QUrlQuery &query) {
    if (path == "/login" || path == "/logout") return std::nullopt;
    const int userId = sessions().value(query.queryItemValue("t"), -1);
    if (userId < 0) return text(401, "Inicia sesión en la app con tu usuario del POS");
    if (userId != SessionManager::instance().currentUser().id) return text(409, "No has iniciado sesión en tu lugar de trabajo");
    return std::nullopt;
}

ScannerServer::Reply handle(const QString &method, const QString &path, const QUrlQuery &query, const QByteArray &body) {
    const User &user = SessionManager::instance().currentUser();
    if (path == "/login") return method == "POST" ? login(body) : text(405, "Usa POST");
    if (path == "/logout") {
        sessions().remove(query.queryItemValue("t"));
        return text(200, "Sesión cerrada");
    }
    // La app muestra solo los modos que esta persona puede usar.
    if (path == "/session")
        return {200, QJsonDocument(QJsonObject{{"user", user.fullName}, {"canManageProducts", user.canManageProducts()}})
                         .toJson(QJsonDocument::Compact), "application/json"};
    // Sugerencias mientras se escribe en la app: nombre o código, solo productos activos.
    if (path == "/search") {
        const QString term = query.queryItemValue("q", QUrl::FullyDecoded).trimmed().left(60);
        QJsonArray found;
        if (term.size() >= 2) {
            const QVector<Product> products = ProductRepository::search(term);
            for (int i = 0; i < products.size() && i < 8; ++i) {
                const Product &p = products[i];
                found.append(QJsonObject{{"code", p.barcode}, {"title", p.title}, {"soldByWeight", p.soldByWeight},
                                         {"price", p.soldByWeight ? p.price * 1000 : p.price}, // por kg, como en pantalla
                                         {"thumb", thumbnail(p.image, 96)}});
            }
        }
        return {200, QJsonDocument(found).toJson(QJsonDocument::Compact), "application/json"};
    }
    const QString code = query.queryItemValue("code");
    if (!ScannerServer::isValidCode(code)) return text(400, "Código de barras no válido");
    auto product = ProductRepository::findByBarcode(code);
    if (!product) return text(404, "No existe un producto con ese código de barras");
    const QString unit = product->soldByWeight ? "g" : "pzs";
    if (path == "/scan") return text(200, "Agregado al ticket: " + product->title); // ScannerServer lo manda a Ventas

    if (path == "/product") {
        const QJsonObject o{{"title", product->title}, {"stock", product->stock}, {"soldByWeight", product->soldByWeight},
                            {"trackStock", product->trackStock}, {"hasImage", !product->image.isEmpty()},
                            {"price", product->soldByWeight ? product->price * 1000 : product->price}, // por kg
                            {"category", product->category}, {"active", product->active},
                            {"thumb", thumbnail(product->image, 240)}, // para el editor del teléfono
                            {"user", user.fullName}, {"canEditPhoto", user.canManageProducts()}};
        return {200, QJsonDocument(o).toJson(QJsonDocument::Compact), "application/json"};
    }
    if (method != "POST") return text(405, "Usa POST para cambiar datos");

    double qty;
    if (path == "/stock") {
        // Como en la PC: el vendedor no ve Productos ni cambia existencias.
        if (!user.canManageProducts())
            return text(403, QString("%1 no puede sumar inventario: abre sesión en el POS como gerente o administrador").arg(user.fullName));
        if (!parseQuantity(query, &qty)) return text(400, "Cantidad no válida");
        if (!ProductRepository::addStock(*product, qty, user)) return text(500, "No se pudo guardar la entrada");
        return text(200, QString("+%1 %2 a %3, registrado a nombre de %4").arg(qty).arg(unit, product->title, user.fullName));
    }
    if (path == "/return") {
        if (!parseQuantity(query, &qty)) return text(400, "Cantidad no válida");
        ReturnRecord ret;
        ret.saleId = query.queryItemValue("sale").toInt();
        ret.productId = product->id;
        ret.productTitle = product->title;
        ret.quantity = qty;
        ret.reason = query.queryItemValue("reason", QUrl::FullyDecoded).trimmed().left(500);
        ret.userId = user.id;
        ret.sellerName = user.fullName;
        ret.timestamp = QDateTime::currentDateTime();
        if (!SaleRepository::createReturn(ret)) return text(500, "No se pudo registrar la devolución");
        TelegramService::notifyReturn(ret);
        return text(200, QString("Devolución: %1 %2 de %3, a nombre de %4").arg(qty).arg(unit, product->title, user.fullName));
    }
    if (path == "/edit") { // datos básicos desde el teléfono; los campos personalizados se quedan como están
        if (!user.canManageProducts())
            return text(403, QString("%1 no puede editar productos: abre sesión en el POS como gerente o administrador").arg(user.fullName));
        const QUrlQuery form(QString::fromUtf8(body).replace('+', "%20"));
        const QString title = form.queryItemValue("title", QUrl::FullyDecoded).trimmed();
        const QString category = form.queryItemValue("category", QUrl::FullyDecoded).trimmed();
        bool ok;
        const double price = form.queryItemValue("price").toDouble(&ok);
        if (title.isEmpty() || title.size() > 200) return text(400, "El nombre es obligatorio (máximo 200 letras)");
        if (category.size() > 100) return text(400, "La categoría es muy larga");
        if (!ok || price <= 0 || price > 10000000) return text(400, "Precio no válido");
        product->title = title;
        product->category = category;
        product->price = product->soldByWeight ? price / 1000 : price; // llega por kg
        product->active = form.queryItemValue("active") != "0";
        if (!ProductRepository::update(*product)) return text(500, "No se pudo guardar el producto");
        return text(200, QString("Producto actualizado: %1").arg(product->title));
    }
    if (path == "/photo") {
        if (!user.canManageProducts())
            return text(403, QString("%1 no puede cambiar fotos: abre sesión en el POS como gerente o administrador").arg(user.fullName));
        QImage img;
        if (!img.loadFromData(body)) return text(400, "La foto no es una imagen válida");
        product->image = ProductRepository::encodeImage(img);
        if (!ProductRepository::update(*product)) return text(500, "No se pudo guardar la foto");
        return text(200, QString("Foto guardada para %1").arg(product->title));
    }
    return text(404, "Ruta desconocida");
}

}
