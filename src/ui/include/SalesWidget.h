#pragma once
#include <QWidget>
#include <QHash>
#include <QPixmap>
#include <utility>
#include "../models/Sale.h"
#include "../models/Customer.h"

class QLineEdit;
class QTableWidget;
class QLabel;
class QDoubleSpinBox;
class QListWidget;
class QPushButton;

class SalesWidget : public QWidget {
    Q_OBJECT
public:
    explicit SalesWidget(QWidget *parent = nullptr);
    bool hasPendingSale() const { return !m_cart.isEmpty(); }
    QByteArray ticketJson() const; // el ticket abierto, para mostrarlo en el teléfono

public slots:
    bool addByBarcode(const QString &code); // false si no existe; no muestra diálogos (lo llama el teléfono)

private slots:
    void onBarcodeEntered();
    void onRemoveSelected();
    void onFinishSale();
    void onApplyLineDiscount();
    void onChooseCustomer();
    void onChangeQuantity(); // F4: de la línea elegida, o la última

protected:
    void showEvent(QShowEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void loadProducts();
    void addProductToCart(const struct Product &product, bool askQuantity = false, int pieces = 1); // a granel pide el peso
    static std::pair<int, QString> splitQuantity(const QString &text); // "3*código" -> {3, "código"}
    int takePendingPieces(); // si hay "N*" escrito en el buscador lo usa y lo borra; si no, 1
    bool askLineQuantity(SaleItem &item, double initial); // false = canceló
    int currentLine() const; // línea elegida del ticket, o la última; -1 si está vacío
    void refreshCartTable();
    void updateTotalLabel();
    void setCustomer(const Customer &customer); // recalcula los descuentos del ticket
    double customerDiscount(const SaleItem &item) const;

    QLineEdit *m_barcodeEdit;
    QTableWidget *m_cartTable;
    QLabel *m_totalLabel;
    QListWidget *m_productGrid;
    QPushButton *m_chargeBtn;
    QPushButton *m_customerBtn;
    QLabel *m_pendingLabel;

    QVector<SaleItem> m_cart;
    Customer m_customer; // id -1 = público en general
    QHash<QByteArray, QPixmap> m_thumbs; // bytes de la imagen -> miniatura 96x96 (al editarla cambia la clave)
};
