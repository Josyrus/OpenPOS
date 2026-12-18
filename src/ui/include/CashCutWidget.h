#pragma once
#include <QWidget>

class QLabel;
class QDoubleSpinBox;
class QTextEdit;
class QTableWidget;

class CashCutWidget : public QWidget {
    Q_OBJECT
public:
    explicit CashCutWidget(QWidget *parent = nullptr);

private slots:
    void onDoCut();
    void refreshHistory();

private:
    void loadTotals(); // ventas desde el último corte de este vendedor
    QLabel *m_systemTotalLabel;
    QLabel *m_cardTotalLabel;
    QLabel *m_transferTotalLabel;
    QLabel *m_valeTotalLabel;
    QLabel *m_grandTotalLabel;
    QLabel *m_sinceLabel;
    QDoubleSpinBox *m_countedSpin;
    QLabel *m_differenceLabel;
    QTextEdit *m_notesEdit;
    QTableWidget *m_historyTable;

    double m_systemTotal = 0.0; // efectivo
    double m_cardTotal = 0.0;
    double m_transferTotal = 0.0;
    double m_valeTotal = 0.0;
};
