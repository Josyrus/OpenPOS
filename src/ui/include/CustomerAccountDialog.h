#pragma once
#include <QString>

class QWidget;

// "Debe $120.00", "$20.00 a favor" o "—".
QString balanceText(double balance);
// Estado de cuenta de un cliente: lo fiado, sus abonos y devoluciones; desde aquí abona y se corrige su saldo.
void showCustomerAccount(int customerId, QWidget *parent);
