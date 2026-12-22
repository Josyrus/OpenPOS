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

// Estadísticas de la tienda (sección Estadísticas fuera de restaurante): las devoluciones, con el mismo estilo: resumen, productos más devueltos,
// motivos y cajeros, en un rango de fechas.
class ReturnStatsWidget : public QWidget {
    Q_OBJECT
public:
    explicit ReturnStatsWidget(QWidget *parent = nullptr);
    void refresh();

protected:
    void showEvent(QShowEvent *event) override;

private:
    QDateEdit *m_from;
    QDateEdit *m_to;
    QGridLayout *m_summary;
    QGridLayout *m_products;
    QGridLayout *m_reasons;
    QGridLayout *m_sellers;
};
