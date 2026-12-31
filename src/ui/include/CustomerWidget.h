#pragma once
#include <QWidget>
#include <QVector>
#include "../models/Customer.h"

class QLineEdit;
class QDoubleSpinBox;
class QTableWidget;
class QLabel;

// Alta, edición y baja de clientes (gerente y admin). El vendedor solo los elige al cobrar.
class CustomerWidget : public QWidget {
    Q_OBJECT
public:
    explicit CustomerWidget(QWidget *parent = nullptr);

private:
    void showEvent(QShowEvent *event) override;
    void clearForm();
    void refreshTable();
    void onSave();
    void onDelete();
    void onAccount(); // estado de cuenta del elegido

    QLabel *m_modeLabel;
    QLineEdit *m_numberEdit;
    QLineEdit *m_nameEdit;
    QLineEdit *m_phoneEdit;
    QLineEdit *m_emailEdit;
    QLineEdit *m_rfcEdit;
    QDoubleSpinBox *m_discountSpin;
    QTableWidget *m_table;
    QLabel *m_owedLabel; // lo que deben entre todos
    QVector<Customer> m_customers;
    int m_editingId = -1;
};
