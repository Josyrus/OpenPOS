#pragma once
#include "../models/Restaurant.h"
#include "../models/User.h"
#include <optional>
#include <QJsonArray>
#include <QJsonObject>

struct Sale;

// Mesas del modo restaurante. Necesita la base (o la central): sin conexión no hay mesas.
class RestaurantRepository {
public:
    static QVector<DiningTable> tables(); // activas, por nombre
    static std::optional<DiningTable> table(int id);
    // La mesa que lleva la cuenta: ella misma, o aquella a la que se juntó.
    static std::optional<DiningTable> billTable(int id);
    static bool addTable(const QString &name, int seats);
    static bool removeTable(int id); // solo si está libre; se oculta, no se borra (historial)

    // Asigna la mesa libre a un mesero con sus comensales; id de la visita, o -1 si ya estaba ocupada.
    static int open(int tableId, const User &waiter, int guests);
    // Pedido del menú web antes de tener mesero (JSON como el de preorden). open() lo vuelve preorden y lo quita.
    static bool addWaitingOrder(int tableId, const QJsonArray &lines);
    static QString waitingOrder(int tableId); // "" si no hay o ya venció
    static bool setWaitingOrder(int tableId, const QJsonArray &lines); // vacío = descartarlo
    static bool setPreorder(int sessionId, int requestId, const QJsonArray &lines); // vacío = cancelada (sin atender)
    // requestId: la preorden que se confirma. Se marca atendida por userId junto con lo agregado; si alguien ya la atendió, no se agrega nada.
    static bool addItems(int sessionId, const QVector<TableItem> &items, int requestId = 0, int userId = -1);
    static QVector<TableItem> items(int sessionId); // lo que falta cobrar
    // Pantalla del cocinero: todo lo pedido en la visita (cobrado o no), con lo ya terminado marcado.
    static QVector<TableItem> kitchenItems(int sessionId);
    static int orderCount(int sessionId); // pedidos que lleva la visita: el recién agregado es ese número
    static bool markDone(int sessionId, int itemId); // false si no es de esa visita o ya estaba listo
    static bool requestBill(int sessionId);
    // El cliente se identificó con su número en el menú web, desde el teléfono diner (vacío = toda la mesa).
    static bool setCustomer(int sessionId, int customerId, const QString &diner = {});
    static bool setWaitingCustomer(int tableId, int customerId, const QString &diner); // sin mesero: queda en la mesa y pasa a la visita al abrirla
    static bool anyPaid(int sessionId); // ya se cobró parte de la cuenta (cuentas separadas)
    // El teléfono cambió su nombre para la cuenta: lo que pidió con el anterior y falta cobrar pasa al nuevo
    // (platillos, preórdenes, pedido en espera y su registro de cliente). sessionId -1 = mesa sin mesero.
    static bool renameDiner(int tableId, int sessionId, const QString &from, const QString &to);
    // Junta otherId a la cuenta de tableId (que debe estar ocupada): sus pedidos y comensales pasan a esa cuenta.
    static bool join(int tableId, int otherId);
    // Separa una mesa juntada: queda libre y sus comensales dejan de contarse. Lo ya pedido sigue en la cuenta de la otra.
    static bool unjoin(int tableId);
    // Cuentas separadas: marca esas líneas como cobradas en saleId; si ya no queda nada por cobrar, libera las mesas.
    // extra: lo que se agregó en caja; se suma a la cuenta ya cobrado. Va en la transacción del que llama.
    static bool pay(int sessionId, const QVector<int> &itemIds, int saleId, const QVector<TableItem> &extra = {});
    static void loadTable(Sale &sale); // para su ticket: mesa, mesero y comensales de la cuenta que pagó, si fue de una mesa
    static bool close(int sessionId, int saleId); // libera la mesa y las juntadas; saleId -1 = se fueron sin consumir

    // Por qué no se aceptó un pedido: clave y texto en español con %1 para el teléfono (ver ScannerServer::message).
    struct OrderProblem {
        const char *key;
        QString spanish;
        QStringList args;
    };
    // Pedido llegado por red [{"code","qty","note","diner"}] -> líneas con precio de la base. Nada si está bien.
    static std::optional<OrderProblem> parseOrder(const QJsonArray &lines, QVector<TableItem> *items);

    // Menú web: la clave del QR de la mesa (se crea la primera vez). Cambiarla invalida el QR impreso.
    static QString qrKey(int tableId);
    static bool renewQrKeys(); // todas las mesas: los QR impresos dejan de servir y qrKey crea claves nuevas
    static bool checkKey(int tableId, const QString &key);
    static QVector<TableRequest> requests(int sessionId); // sin atender, más viejas primero
    // false si es otro tipo, o si ya hay demasiadas sin atender (no se puede llenar la pantalla del mesero).
    static bool addRequest(int sessionId, const QString &kind, const QString &payload);
    static std::optional<TableRequest> request(int sessionId, int requestId); // sin atender
    static bool resolveRequest(int sessionId, int requestId, int userId); // requestId 0 = el cliente por confirmar
    static bool setPendingCustomer(int sessionId, const QJsonObject &customer); // {id, diner}; vacío = ya no hay
    // Una calificación por visita, para el mesero de la mesa; comentario de menos de 255 letras. false si ya calificaron.
    static bool rate(int sessionId, int waiterId, int stars, const QString &comment);
    static bool rated(int sessionId);
    // Minutos para calificar después de pedir la cuenta (o de cobrar, si nunca la pidieron), aunque la mesa ya se cerró.
    static constexpr int RateGraceMinutes = 15;
    static std::optional<RateableVisit> lastVisitToRate(int tableId);
    // Código de la visita (se crea la primera vez): el menú web lo entrega con la mesa abierta y el navegador lo guarda.
    static QString rateKey(int sessionId); // la última visita cerrada de la mesa, si sigue en gracia

    // Estadísticas de las visitas abiertas entre from y to (incluidos), para administrador y gerente.
    static QVector<TableUsage> tableUsage(const QDate &from, const QDate &to);   // mesas activas, por nombre
    static QVector<DishStat> topDishes(const QDate &from, const QDate &to, int limit = 20);
    static QVector<WaiterStat> waiterStats(const QDate &from, const QDate &to);  // ya con puntaje, mejor primero
    static QVector<WaiterRating> ratings(const QDate &from, const QDate &to);    // más recientes primero
    // Puntaje 0-100: 50 % estrellas + 25 % mesas + 25 % clientes (mesas y clientes contra el mejor del periodo).
    // Las estrellas van ajustadas: con pocas calificaciones cuentan como 3 (neutral), para que una sola de 5
    // no le gane a cincuenta de 4.8. Ordena de mejor a peor.
    static void scoreWaiters(QVector<WaiterStat> &waiters);

    // Personajes de "Adivina el personaje". Nombre de 1 a 30 letras; hasta MaxCharacters (lo que cabe en el tablero).
    static constexpr int MaxCharacters = 48;
    static QVector<GameCharacter> characters(); // por nombre
    static QByteArray characterPhoto(int id);
    static QString saveCharacter(int id, const QString &name, const QByteArray &photo); // id -1 = nuevo; photo vacía = la misma. Error, o vacío
    static bool removeCharacter(int id, const User &by); // queda en la bitácora de borrados

    // Frases de "Verdad o reto": de 1 a 200 letras, hasta MaxPrompts de cada tipo.
    static constexpr int MaxPrompts = 100;
    static QVector<GamePrompt> prompts(); // por tipo y en el orden en que se agregaron
    static QString savePrompt(int id, const QString &kind, const QString &text); // id -1 = nueva. Error, o vacío
    static bool removePrompt(int id, const User &by); // queda en la bitácora de borrados
};
