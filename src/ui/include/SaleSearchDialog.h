#pragma once
#include <QDialog>
#include <QSet>
#include <QVector>
#include "../../models/Sale.h"

class QLineEdit;
class QComboBox;
class QTableWidget;
class QPushButton;

// Ventana para encontrar el ticket de una devolución, o el que se va a reimprimir: ventas por periodo y texto (número, producto, vendedor
// o cliente); abajo, los productos de la elegida para marcar los que se devuelven (al reimprimir, solo para verlos).
class SaleSearchDialog : public QDialog {
    Q_OBJECT
public:
    static QString paymentLabel(const QString &method); // "tarjeta" → "Tarjeta" (también en Registros)
    explicit SaleSearchDialog(QWidget *parent = nullptr, bool reprint = false);
    int saleId() const { return m_sale.id; }
    const Sale &sale() const { return m_sale; } // la elegida, con sus renglones
    bool barOrder() const { return m_barOrder; } // pidió reimprimir la comanda, no el ticket
    QSet<int> productIds() const { return m_productIds; } // los marcados

private:
    void load();      // vuelve a leer las ventas del periodo
    void filter();    // aplica el texto sin volver a la base
    void showItems(); // productos de la venta seleccionada
    void accept() override;

    QVector<Sale> m_sales;
    QVector<int> m_shown; // índice en m_sales de cada fila visible
    Sale m_sale;
    bool m_reprint;
    bool m_barOrder = false;
    QStringList m_prepCategories; // StoreConfig::prepCategories; vacía si no se reimprime
    bool m_restaurant = false;    // la comanda lleva todo, no solo esas categorías
    QPushButton *m_barBtn;
    QSet<int> m_productIds;
    QLineEdit *m_searchEdit;
    QComboBox *m_rangeCombo;
    QTableWidget *m_salesTable;
    QTableWidget *m_itemsTable;
    QPushButton *m_useBtn;
};
