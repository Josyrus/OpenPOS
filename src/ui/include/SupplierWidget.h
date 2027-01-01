#pragma once
#include <QWidget>
#include <QVector>
#include "../models/Supplier.h"

class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;

// Proveedores: alta, cambios, borrado, y el pedido de lo que le falta a cada uno.
class SupplierWidget : public QWidget {
    Q_OBJECT
public:
    explicit SupplierWidget(QWidget *parent = nullptr);

private:
    void showEvent(QShowEvent *event) override;
    void clearForm();
    void refreshTable();
    void onSave();
    void onDelete();
    void onOrder(); // ventana con lo que falta y cuánto pedir

    QLabel *m_modeLabel;
    QLineEdit *m_nameEdit;
    QLineEdit *m_phoneEdit;
    QLineEdit *m_notesEdit;
    QPushButton *m_orderBtn;
    QTableWidget *m_table;
    QVector<Supplier> m_suppliers;
    int m_editingId = -1;
};

// Al portapapeles, para pegarlo en WhatsApp o en un correo; el botón lo confirma un momento.
void copyOrder(QPushButton *button, const QString &order);
// Para cuántos días se surte, como se dejó en Estadísticas → Qué resurtir.
int restockDays();
