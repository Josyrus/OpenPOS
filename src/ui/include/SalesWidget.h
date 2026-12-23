#pragma once
#include <QWidget>
#include <QHash>
#include <QPixmap>
#include <utility>
#include "../models/Sale.h"
#include "../models/Customer.h"
#include "../models/Restaurant.h"
#include "../models/Promotion.h"
#include "../models/Order.h"
#include <optional>

class QLineEdit;
class QTableWidget;
class QLabel;
class QDoubleSpinBox;
class QListWidget;
class QPushButton;
class QComboBox;
class QButtonGroup;
class QHBoxLayout;
class QScrollArea;

class SalesWidget : public QWidget {
    Q_OBJECT
public:
    explicit SalesWidget(QWidget *parent = nullptr);
    bool hasPendingSale() const { return !m_cart.isEmpty(); }
    QByteArray ticketJson() const; // el ticket abierto, para mostrarlo en el teléfono
    // Pasa esas líneas de la cuenta de la mesa al ticket para cobrarlas aquí (todas, o las de una cuenta separada).
    // Cuando ya no queda nada por cobrar, la mesa queda libre. false si hay otra venta en curso.
    bool loadTable(const DiningTable &table, const QVector<TableItem> &items);
    // Pasa un pedido de Pedidos al ticket para cobrarlo; al cobrar queda completado. false si hay otra venta en curso.
    bool loadOrder(const Order &order);

public slots:
    bool addByBarcode(const QString &code); // false si no existe; no muestra diálogos (lo llama el teléfono)

private slots:
    void onBarcodeEntered();
    void onRemoveSelected();
    void onFinishSale();
    void onApplyLineDiscount();
    void onChooseCustomer();
    void onCreateOrder(); // F8: el ticket, más lo personalizado que pida el cliente, se guarda como pedido y se imprime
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
    // Recalcula los descuentos del ticket. onlyDiner: cuenta separada, el descuento es solo para lo que pidió ese teléfono.
    void setCustomer(const Customer &customer, const QString &onlyDiner = {});
    double customerDiscount(const SaleItem &item) const;
    void applyDiscounts();                     // cliente, F6, promociones vigentes y vale, en ese orden; lo llama refreshCartTable
    void applyVoucher(const QString &code);    // escaneado: lo valida contra la central y lo pone (o lo quita si ya estaba)
    void stepQuantity(int row, int delta); // botones − / + de la línea; − en la última pieza la quita
    static bool canLowerFreely();
    void stepLine(int sign);               // ← →: una pieza o 100 g a la línea elegida; nunca la quita
    void loadCategories();                  // botones de categoría ("Todos" + las que tienen productos)
    void refreshTables(); // restaurante: mesas con cuenta abierta en el selector del ticket
    void setTableLines(const DiningTable &table, const QVector<TableItem> &items); // cambia las líneas de mesa; deja las agregadas aquí

    QLineEdit *m_barcodeEdit;
    QTableWidget *m_cartTable;
    class QTimer *m_holdTimer; // ← → sostenidas: tras 3 s sube sola a ritmo fijo
    int m_holdSign = 0;
    QLabel *m_totalLabel;
    QListWidget *m_productGrid;
    QPushButton *m_chargeBtn;
    QPushButton *m_cancelBtn;
    QPushButton *m_customerBtn;
    QPushButton *m_orderBtn;  // solo con un cliente elegido
    QComboBox *m_sortCombo;   // catálogo: alfabético o por precio
    QPushButton *m_sortBtn;   // marcado = descendente
    QLabel *m_pendingLabel;
    QWidget *m_tableRow;     // solo en modo restaurante: cada ticket va a una mesa
    QComboBox *m_tableCombo;
    QLabel *m_ticketTitle;   // "Ticket", o el nombre de la mesa que se cobra
    QLabel *m_subtotalLabel;
    QHBoxLayout *m_categoryRow;
    QScrollArea *m_categoryScroll;
    QButtonGroup *m_categories;
    QString m_category;      // vacía = todas
    QString m_tableName;

    QVector<SaleItem> m_cart;
    Customer m_customer; // id -1 = público en general
    QString m_customerDiner; // no vacío: el descuento del cliente solo aplica a las líneas de ese teléfono
    int m_tableSession = -1; // visita de mesa que se está cobrando
    int m_orderId = -1;      // pedido que se está cobrando
    std::optional<Voucher> m_voucher; // vale escaneado para este ticket
    double m_voucherAmount = 0.0;     // lo que descuenta ahora
    QHash<QByteArray, QPixmap> m_thumbs; // bytes de la imagen -> miniatura 96x96 (al editarla cambia la clave)
};
