#pragma once
#include <QWidget>
#include <functional>

class QDateEdit;
class QGridLayout;
class QHBoxLayout;
class QVBoxLayout;

// Fila "Hoy · 7 días · 30 días · Del __ al __" de las estadísticas y de Registros; refresh corre al cambiar una fecha.
QHBoxLayout *periodRow(QWidget *owner, QDateEdit *from, QDateEdit *to, const std::function<void()> &refresh);

// Estadísticas del restaurante (administrador y gerente), en un rango de fechas: ganancias, resumen, mapa de calor de mesas,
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
    QGridLayout *m_money;   // ganancias: resumen
    QGridLayout *m_profits; // los productos que más dejan
    QGridLayout *m_losses;  // y los que dejan pérdida
    std::function<void()> m_restock; // vuelve a calcular qué resurtir
    QGridLayout *m_summary;
    QGridLayout *m_heat;
    QGridLayout *m_dishes;
    QVBoxLayout *m_waiters;
    QVBoxLayout *m_comments;
};

// Estadísticas de la tienda (sección Estadísticas fuera de restaurante): las ganancias y las devoluciones, con el mismo estilo: resumen, productos más devueltos,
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
    QGridLayout *m_money;   // ganancias: resumen
    QGridLayout *m_profits; // los productos que más dejan
    QGridLayout *m_losses;  // y los que dejan pérdida
    std::function<void()> m_restock; // vuelve a calcular qué resurtir
    QGridLayout *m_summary;
    QGridLayout *m_products;
    QGridLayout *m_reasons;
    QGridLayout *m_sellers;
};
