#pragma once
#include <QWidget>
#include <QMap>
#include <QVector>
#include "../../models/Sale.h"

class QLabel;
class QDoubleSpinBox;
class QLineEdit;
class QPushButton;
class QTableWidget;

class CashCutWidget : public QWidget {
    Q_OBJECT
public:
    explicit CashCutWidget(QWidget *parent = nullptr);
    // Pide contar el dinero de la caja y registra la apertura (avisa al administrador). false si se canceló o falló.
    static bool openDrawer(QWidget *parent);
    // Abre el cajón físico tras una entrada o salida ya registrada, si así está en Configuración → Impresora.
    static void popDrawer(QWidget *parent);

private slots:
    void onDoCut();
    void refreshHistory();
    void showCut(); // el corte elegido en el historial, completo

private:
    void loadTotals(); // ventas y movimientos de esta caja desde que se abrió; estado de la caja
    void registerMovement(const QString &kind); // "entrada" o "salida": monto y motivo obligatorios
    void payAccount(); // abono de un cliente que debe: aquí llega también quien no tiene la sección Clientes
    void fitHistoryColumns();
    bool blind() const; // corte a ciegas y no es el administrador: no ve lo esperado ni la diferencia
    void showEvent(QShowEvent *event) override; // el admin pudo cambiar el corte a ciegas
    void resizeEvent(QResizeEvent *event) override;
    QLabel *m_stateLabel;
    QPushButton *m_openBtn;
    QPushButton *m_inBtn;
    QPushButton *m_outBtn;
    QPushButton *m_cutBtn;
    QLabel *m_sinceLabel;
    QLabel *m_openingLabel;
    QLabel *m_systemTotalLabel;
    QLabel *m_cashInLabel;
    QLabel *m_cashOutLabel;
    QLabel *m_expectedLabel;
    QLabel *m_cardTotalLabel;
    QLabel *m_transferTotalLabel;
    QLabel *m_valeTotalLabel;
    QLabel *m_creditTotalLabel;
    QLabel *m_paymentsLabel;    // abonos con tarjeta y por transferencia
    QPushButton *m_payBtn;
    QLabel *m_grandTotalLabel;
    QDoubleSpinBox *m_countedSpin;
    QLabel *m_differenceLabel;
    class QGroupBox *m_totalBox;
    QLineEdit *m_notesEdit;
    QTableWidget *m_historyTable;
    QVector<CashCut> m_cuts;      // los que muestra el historial, en el mismo orden
    int m_historyOffset = 0;      // desde cuál; 0 = el más reciente
    QLabel *m_pageLabel;          // "1–50 de 123"
    QPushButton *m_newerBtn;
    QPushButton *m_olderBtn;
    QPushButton *m_viewCutBtn;
    QTableWidget *m_sellersTable; // cuánto cobró cada usuario en este turno
    QString m_sellers;            // lo mismo en un renglón, como queda en el corte
    QMap<QWidget *, QLabel *> m_captions; // etiqueta de cada valor, para ocultarlas juntas

    double m_systemTotal = 0.0; // ventas en efectivo
    double m_openingTotal = 0.0;
    double m_cashIn = 0.0;
    double m_cashOut = 0.0;
    double m_expectedCash = 0.0;
    double m_cardTotal = 0.0;
    double m_transferTotal = 0.0;
    double m_valeTotal = 0.0;
    double m_creditTotal = 0.0;
};
