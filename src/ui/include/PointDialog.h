#pragma once
#include <QString>

class QWidget;
struct Sale;

// Cobro en la terminal Mercado Pago Point de esta computadora (Configuración → Pagos).
namespace PointDialog {
QString token();
QString terminal(); // vacío = esta caja no usa terminal
// Manda amount a la terminal y espera. true = pagado: deja en sale su uuid y el número de operación, y el cobro sigue guardado
// hasta que registres la venta y llames a PointPayment::clear(). false = no se cobró; ya se explicó por qué.
// Antes resuelve el cobro que haya quedado sin registrar.
bool charge(QWidget *parent, double amount, Sale &sale);
}
