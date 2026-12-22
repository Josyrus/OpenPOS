#pragma once
#include <QDate>
#include <QWidget>

class QDateEdit;
class QLabel;
class QTableWidget;

// Vista de solo lectura para el administrador, con lo de todos los vendedores: un registro por pestaña,
// para que cada tabla use toda la pantalla. Las fechas de arriba filtran todos; se vuelve a leer al entrar.
class AdminLogsWidget : public QWidget {
    Q_OBJECT
public:
    explicit AdminLogsWidget(QWidget *parent = nullptr);

protected:
    void showEvent(QShowEvent *event) override;

private:
    void refresh();
    QDateEdit *m_from;
    QDateEdit *m_to;
    QDate m_today = QDate::currentDate(); // el día en que se vio por última vez
    QLabel *m_limitNote;
    QTableWidget *m_salesTable;
    QTableWidget *m_cutsTable;
    QTableWidget *m_movementsTable; // aperturas, entradas y salidas de efectivo, con motivo
    QTableWidget *m_returnsTable;
    QTableWidget *m_stockTable;
    QTableWidget *m_deletionsTable;
    QTableWidget *m_authorizationsTable;
};
