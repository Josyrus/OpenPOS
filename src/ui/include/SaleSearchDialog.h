#pragma once
#include <QDialog>
#include <QSet>
#include <QVector>
#include "../../models/Sale.h"

class QLineEdit;
class QComboBox;
class QTableWidget;
class QPushButton;

// Ventana para encontrar el ticket de una devolución: ventas por periodo y texto (número, producto, vendedor
// o cliente); abajo, los productos de la elegida para marcar los que se devuelven.
class SaleSearchDialog : public QDialog {
    Q_OBJECT
public:
    static QString paymentLabel(const QString &method); // "tarjeta" → "Tarjeta" (también en Registros)
    explicit SaleSearchDialog(QWidget *parent = nullptr);
    int saleId() const { return m_saleId; }
    QSet<int> productIds() const { return m_productIds; } // los marcados

private:
    void load();      // vuelve a leer las ventas del periodo
    void filter();    // aplica el texto sin volver a la base
    void showItems(); // productos de la venta seleccionada
    void accept() override;

    QVector<Sale> m_sales;
    QVector<int> m_shown; // índice en m_sales de cada fila visible
    int m_saleId = -1;
    QSet<int> m_productIds;
    QLineEdit *m_searchEdit;
    QComboBox *m_rangeCombo;
    QTableWidget *m_salesTable;
    QTableWidget *m_itemsTable;
    QPushButton *m_useBtn;
};
