#pragma once
#include <QWidget>

class QDateEdit;
class QGridLayout;
class QVBoxLayout;

// Estadísticas del restaurante (administrador y gerente), en un rango de fechas: resumen, mapa de calor de mesas,
// platillos más pedidos (barras), ranking de meseros y comentarios de los clientes.
class StatsWidget : public QWidget {
    Q_OBJECT
public:
    explicit StatsWidget(QWidget *parent = nullptr);

protected:
    void showEvent(QShowEvent *event) override;

private:
    void refresh();

    QDateEdit *m_from;
    QDateEdit *m_to;
    QGridLayout *m_summary;
    QGridLayout *m_heat;
    QGridLayout *m_dishes;
    QVBoxLayout *m_waiters;
    QVBoxLayout *m_comments;
};
