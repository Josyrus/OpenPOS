#pragma once
#include <QWidget>

class QLineEdit;
class QTextEdit;
class QDoubleSpinBox;
class QTableWidget;
class QLabel;

class ReturnsWidget : public QWidget {
    Q_OBJECT
public:
    explicit ReturnsWidget(QWidget *parent = nullptr);

private slots:
    void onRegisterReturn();
    void refreshHistory();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    QLabel *m_productLabel;
    QLineEdit *m_barcodeEdit;
    QLineEdit *m_saleIdEdit;
    QDoubleSpinBox *m_quantitySpin;
    QTextEdit *m_reasonEdit;
    QTableWidget *m_historyTable;
};
