#pragma once
#include "../../models/Sale.h"
#include "../../models/StoreConfig.h"

class QScrollArea;
class QWidget;

// El ticket dibujado como sale en papel, un poco más grande y con barra si es largo.
QScrollArea *ticketPreview(const Sale &sale, const StoreConfig &config, qreal devicePixelRatio);
// Registros: el ticket original completo y, al lado, cada producto comparado con lo que se ha devuelto de él.
// returnId: la devolución desde la que se abrió, para resaltarla.
void showSaleTicket(int saleId, QWidget *parent, int returnId = -1);
