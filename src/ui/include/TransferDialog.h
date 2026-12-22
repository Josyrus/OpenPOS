#pragma once
#include "../../models/StoreConfig.h"

class QWidget;

// Cobro por transferencia: el QR de CoDi grande y los datos de la cuenta, cada uno en su renglón.
// true si el cajero confirma que la transferencia llegó.
bool confirmTransfer(QWidget *parent, double amount, const StoreConfig &cfg);
