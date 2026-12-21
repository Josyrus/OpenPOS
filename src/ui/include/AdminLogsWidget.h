#pragma once
#include <QWidget>

class QTableWidget;

// Vista de solo lectura para el administrador: todos los cortes de caja
// y todas las devoluciones registradas por cualquier vendedor.
class AdminLogsWidget : public QWidget {
    Q_OBJECT
public:
    explicit AdminLogsWidget(QWidget *parent = nullptr);

private:
    void refresh();
    QTableWidget *m_cutsTable;
    QTableWidget *m_movementsTable; // aperturas, entradas y salidas de efectivo, con motivo
    QTableWidget *m_returnsTable;
    QTableWidget *m_stockTable;
    QTableWidget *m_deletionsTable;
    QTableWidget *m_authorizationsTable;
};
