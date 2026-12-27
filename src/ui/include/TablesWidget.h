#pragma once
#include <QWidget>
#include <QHash>
#include "../models/Restaurant.h"

class QGridLayout;
class QPushButton;
class QLabel;

// Modo restaurante: plano de mesas por estado. Gris libre, rojo ocupada, verde pide la cuenta.
// Desde aquí el recepcionista asigna mesero y comensales, junta mesas y manda a Ventas la cuenta (o una parte).
class TablesWidget : public QWidget {
    Q_OBJECT
public:
    static constexpr int Columns = 6, CellWidth = 170; // el mapa de calor de Estadísticas usa la misma cuadrícula
    explicit TablesWidget(QWidget *parent = nullptr);

signals:
    void chargeRequested(const DiningTable &table, const QVector<TableItem> &items);

protected:
    void showEvent(QShowEvent *event) override;

private:
    void refresh();
    void onTableClicked(const DiningTable &table);
    void assign(const DiningTable &table);
    void showBill(const DiningTable &table);

    QGridLayout *m_grid;
    QVector<QPushButton *> m_qrButtons;                  // solo con el menú de clientes encendido
    QVector<int> m_ids;                                  // mesas dibujadas, en orden
    QHash<int, std::pair<QPushButton *, QLabel *>> m_cells; // mesa -> botón y cadena de juntadas
};
