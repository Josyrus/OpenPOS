#pragma once
#include <QWidget>
#include <QVector>
#include "../models/Order.h"

class QButtonGroup;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;

// Pedidos y cotizaciones, como en una hoja de cálculo: filtro por estado, búsqueda y columnas ordenables.
// Abajo, las líneas del elegido; el precio de lo personalizado se escribe ahí mismo.
class OrdersWidget : public QWidget {
    Q_OBJECT
public:
    explicit OrdersWidget(QWidget *parent = nullptr);

signals:
    void chargeRequested(const Order &order); // MainWindow lo pasa al ticket de Ventas

protected:
    void showEvent(QShowEvent *event) override;

private:
    void reload();       // de la base, conservando el pedido elegido
    void applyFilter();  // estado y búsqueda: oculta las filas que no van
    void showItems();    // líneas del pedido elegido y qué botones aplican
    const Order *current() const;

    QVector<Order> m_orders;
    int m_selectedId = -1;
    QButtonGroup *m_filter;
    QLineEdit *m_search;
    QTableWidget *m_table;
    QTableWidget *m_items;
    QLabel *m_itemsTitle;
    QLabel *m_offline;
    QPushButton *m_chargeBtn;
    QPushButton *m_printBtn;
    QPushButton *m_cancelBtn;
};
