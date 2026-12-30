#pragma once
#include <QJsonArray>
#include <QString>
#include <QVector>

// Una línea de la comanda: lo que se pidió en la mesa, con nota para cocina ("sin cebolla").
struct TableItem {
    int id = -1;
    int productId = -1;
    QString title;          // snapshot, como en SaleItem
    double quantity = 0.0;  // piezas: en mesa no se vende a granel
    double unitPrice = 0.0;
    QString note;
    QString diner;          // quién lo pidió desde su teléfono (nombre que escribió, o "Teléfono 123"); vacío = el mesero o la caja
    bool done = false;      // cocina ya lo terminó
};

// Mesa con su visita abierta, si tiene una.
struct DiningTable {
    int id = -1;
    QString name;
    int seats = 0;
    int sessionId = -1;       // -1 = libre
    QString status = "libre"; // "libre", "ocupada" o "cuenta" (pidieron la cuenta)
    int waiterId = -1;
    QString waiterName;
    int guests = 0;
    double total = 0.0;        // lo que falta cobrar
    double pendingTotal = 0.0; // preórdenes sin confirmar (o pedido en espera): se muestra junto al total, aún no se cobra
    int joinedToId = -1;       // mesa juntada: su cuenta es la de esta otra mesa
    QString joinedToName;
    int pendingRequests = 0;   // lo que pidió el cliente desde su teléfono y nadie ha atendido (amarillo)
    int requestsVersion = 0;   // cambia si el cliente quita algo de una preorden: la app del mesero vuelve a leer la mesa
    bool waiting = false;      // libre, pero un cliente ya armó su pedido y espera mesero (azul)
    int customerId = -1;       // cliente que se identificó con su número desde el menú web; al cobrar queda en el ticket
    QString customerDiner;     // nombre del teléfono desde el que se identificó (ver TableItem::diner)
    int kitchenPending = 0;    // platillos que cocina aún no termina (la mesa parpadea en la pantalla del cocinero)
    int orderNumber = 0;       // solo para la comanda (RestaurantRepository::orderCount): cuál es de esta visita; 0 = aviso de mesa abierta
};

// Pedido del cliente desde el menú web: preorden (el mesero la confirma), complementos o retirar platos.
struct TableRequest {
    int id = -1;               // cliente: siempre 0 (vive en la visita, no en table_requests)
    QString kind;              // "preorden", "complementos", "platos" o "cliente" (se identificó sin mesero; el mesero lo confirma)
    QString note;              // complementos: qué pidió; cliente: su nombre y número
    QVector<TableItem> lines;  // preorden, con precio y nombre actuales
    QJsonArray raw;            // preorden tal como se guardó ({code, qty, note}): el cliente quita renglones por posición;
                               // cliente: [{id, diner}]
};

// Estadísticas del restaurante (administrador y gerente), en un rango de fechas.
struct TableUsage {
    int tableId = -1;
    QString name;
    int visits = 0;  // veces que se ocupó, juntada o no
    int guests = 0;
};

struct DishStat {
    QString title;
    double quantity = 0.0;
    double amount = 0.0;
};

struct WaiterStat {
    int id = -1;
    QString name;
    int tables = 0;        // visitas que atendió (sin contar mesas juntadas a otra)
    int guests = 0;        // clientes de esas visitas
    int ratings = 0;
    double avgStars = 0.0; // promedio simple, para mostrar
    double score = 0.0;    // 0-100, ver RestaurantRepository::scoreWaiters
};

// Personaje con foto de "Adivina el personaje" (los agrega el dueño o el gerente).
struct GameCharacter {
    int id = -1;
    QString name;
};

// Frase de "Verdad o reto" (kind "verdad" o "reto"), editable por el dueño o el gerente.
struct GamePrompt {
    int id = -1;
    QString kind;
    QString text;
};

// Visita ya cobrada que aún se puede calificar desde el menú web (tiempo de gracia).
struct RateableVisit {
    int sessionId = -1;
    int waiterId = -1;
    QString waiterName;
    QString rateKey; // solo el navegador que lo recibió con la mesa abierta califica ya cobrada
};

struct WaiterRating {
    QString waiter;
    int stars = 0;
    QString comment;
    QString date;
};
