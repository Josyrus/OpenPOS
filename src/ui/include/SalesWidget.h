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
class QTimer;
class QTableWidget;
class QLabel;
class QDoubleSpinBox;
class QListWidget;
class QPushButton;
class QComboBox;
class QButtonGroup;
class QHBoxLayout;
class QScrollArea;
class QTabBar;

class SalesWidget : public QWidget {
    Q_OBJECT
public:
    explicit SalesWidget(QWidget *parent = nullptr);
    bool hasPendingSale() const; // en cualquiera de los tickets abiertos
    QByteArray ticketJson() const; // el ticket abierto, para mostrarlo en el teléfono
    // Pasa esas líneas de la cuenta de la mesa al ticket para cobrarlas aquí (todas, o las de una cuenta separada).
    // Cuando ya no queda nada por cobrar, la mesa queda libre. Con otra venta en curso, abre otro ticket.
    // false si esa mesa ya está en un ticket abierto (se cobraría dos veces): queda a la vista.
    bool loadTable(const DiningTable &table, const QVector<TableItem> &items);
    // Pasa un pedido de Pedidos al ticket para cobrarlo; al cobrar queda completado. Lo demás, como loadTable.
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
    void newTicket(); // F5: el actual queda en espera en su pestaña y se empieza otro
    void onBarOrder(); // F10: nombre y notas para la comanda de barra (opcional)
    void onDelivery(); // a domicilio: a quién y a dónde se lleva el ticket de mostrador
    void onReprint(); // F9: busca una venta ya cobrada y vuelve a imprimir su ticket
    void onChangeQuantity(); // F4: de la línea elegida, o la última

protected:
    void showEvent(QShowEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    // Un ticket abierto. El que está a la vista vive en los m_ de abajo; los demás esperan en m_tickets.
    struct Ticket {
        int number = 1;
        QVector<SaleItem> cart;
        Customer customer;
        QString customerDiner;
        int tableSession = -1;
        QString tableName;
        int orderId = -1;
        std::optional<Voucher> voucher;
        QString orderName;
        bool takeaway = false;
        bool counter = false;
        Delivery delivery;
    };
    Ticket currentTicket() const;
    void switchTicket(int index); // guarda el actual (si está vacío, su pestaña se quita) y muestra ese
    bool showOpenTicket(int tableSession, int orderId); // si esa mesa o pedido ya está en un ticket, lo muestra
    void refreshTabs();
    void printBarOrder(const Sale &sale, const struct StoreConfig &config); // en restaurante, a cocina; si falla, ofrece reintentar
    void loadProducts();
    void addProductToCart(const struct Product &product, bool askQuantity = false, int pieces = 1); // a granel pide el peso
    static std::pair<int, QString> splitQuantity(const QString &text); // "3*código" -> {3, "código"}
    int takePendingPieces(); // si hay "N*" escrito en el buscador lo usa y lo borra; si no, 1
    // others: lo que ya hay del mismo producto en las demás líneas (cuenta para el mayoreo). false = canceló
    void jumpToTicket(int productId, int row); // animación (ver Motion)
    bool askLineQuantity(SaleItem &item, double initial, double others, bool weigh = false); // weigh: toma el peso de la báscula, si hay
    double cartQuantity(int productId) const; // piezas o gramos de ese producto en todo el ticket
    int currentLine() const; // línea elegida del ticket, o la última; -1 si está vacío
    void refreshCartTable();
    void updateTotalLabel();
    // Recalcula los descuentos del ticket. onlyDiner: cuenta separada, el descuento es solo para lo que pidió ese teléfono.
    void setCustomer(const Customer &customer, const QString &onlyDiner = {});
    double customerDiscount(const SaleItem &item) const;
    void applyDiscounts();                     // mayoreo, cliente, F6, promociones vigentes y vale, en ese orden; lo llama refreshCartTable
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
    QLabel *m_cartEmpty;     // qué hacer, con el ticket vacío
    QLabel *m_gridEmpty;     // por qué no hay tarjetas de producto
    QListWidget *m_productGrid;
    QPushButton *m_chargeBtn;
    QPushButton *m_cancelBtn;
    QPushButton *m_customerBtn;
    QPushButton *m_orderBtn;  // solo con un cliente elegido
    QPushButton *m_barBtn;    // solo con algo que preparar en el ticket
    class QCheckBox *m_takeawayCheck; // para llevar: sale en la comanda de barra; se ve junto con m_barBtn
    QPushButton *m_deliveryBtn; // a domicilio: solo en el mostrador de un restaurante
    Delivery m_delivery;
    QStringList m_prepCategories; // StoreConfig::prepCategories; vacía en restaurante
    bool m_counter = false;       // restaurante: "Mostrador" en vez de una mesa; sigue puesto en la siguiente venta
    bool toPrepare(const SaleItem &item) const { return m_counter || m_prepCategories.contains(item.category); } // sale en la comanda al cobrar
    QString m_orderName;      // para la comanda de barra
    QComboBox *m_sortCombo;   // catálogo: alfabético o por precio
    QPushButton *m_sortBtn;   // marcado = descendente
    QLabel *m_pendingLabel;
    QWidget *m_tableRow;     // solo en modo restaurante: cada ticket va a una mesa o al mostrador
    QComboBox *m_tableCombo;
    QLabel *m_ticketTitle;   // "Ticket", o el nombre de la mesa que se cobra
    QLabel *m_subtotalLabel;
    QHBoxLayout *m_categoryRow;
    QScrollArea *m_categoryScroll;
    class QToolButton *m_filterBtn; // embudo: categorías y existencias
    bool m_lowStockOnly = false;    // solo lo que está en su mínimo o agotado
    QButtonGroup *m_categories;
    QString m_category;      // vacía = todas
    QString m_tableName;

    QTabBar *m_tabs;         // solo a la vista con más de un ticket abierto
    QVector<Ticket> m_tickets{Ticket{}}; // en el orden de las pestañas
    int m_current = 0;       // cuál está a la vista
    QVector<SaleItem> m_cart;
    Customer m_customer; // id -1 = público en general
    QString m_customerDiner; // no vacío: el descuento del cliente solo aplica a las líneas de ese teléfono
    int m_tableSession = -1; // visita de mesa que se está cobrando
    int m_orderId = -1;      // pedido que se está cobrando
    std::optional<Voucher> m_voucher; // vale escaneado para este ticket
    double m_voucherAmount = 0.0;     // lo que descuenta ahora
    // shortcut: id y tamaño de la foto -> miniatura; una foto nueva que pese justo lo mismo se ve hasta reabrir. Si pasa, guardar su fecha.
    QHash<std::pair<int, int>, QPixmap> m_thumbs;
    QTimer *m_searchTimer; // un lector escribe todo el código de golpe: se busca al terminar, no en cada tecla
};
