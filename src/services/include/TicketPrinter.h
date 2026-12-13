#pragma once
#include "../models/Sale.h"
#include "../models/StoreConfig.h"
#include <QWidget>

// Genera e imprime el ticket de venta en una impresora térmica (o cualquier
// impresora del sistema/PDF). El logo se dibuja en blanco y negro, igual que
// en el resto del POS.
namespace TicketPrinter {
    // Muestra un diálogo de vista previa de impresión y permite imprimir el ticket.
    void printSaleTicket(const Sale &sale, const StoreConfig &config, QWidget *parentWidget = nullptr);
}
