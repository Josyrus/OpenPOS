#include "include/OrdersWidget.h"
#include "include/Authorization.h"
#include "include/Theme.h"
#include "../database/include/DatabaseManager.h"
#include "../database/include/OrderRepository.h"
#include "../database/include/StoreConfigRepository.h"
#include "../services/include/SessionManager.h"
#include "../services/include/TicketPrinter.h"
#include <QButtonGroup>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStyledItemDelegate>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

namespace {
enum Filter { Pending, Completed, Cancelled, All };
enum Col { Folio, Date, CustomerCol, Phone, Kind, Status, Total, Seller, SaleCol };
enum ItemCol { Product, Details, Quantity, Price, Amount };

// Montos guardados como número (para ordenar bien la columna) y mostrados como $0.00. Con zeroPending,
// 0 se lee "Por acordar"; al editarlo, un campo de dinero que no acepta negativos.
class MoneyDelegate : public QStyledItemDelegate {
public:
    MoneyDelegate(bool zeroPending, QObject *parent) : QStyledItemDelegate(parent), m_zeroPending(zeroPending) {}
    QString displayText(const QVariant &value, const QLocale &) const override {
        if (value.typeId() != QMetaType::Double) return value.toString();
        if (m_zeroPending && value.toDouble() < 0.005) return QObject::tr("orders_agreed");
        return QString("$%1").arg(value.toDouble(), 0, 'f', 2);
    }
    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &, const QModelIndex &) const override {
        auto *e = new QDoubleSpinBox(parent);
        e->setRange(0, 999999);
        e->setDecimals(2);
        e->setPrefix("$ ");
        return e;
    }

private:
    bool m_zeroPending;
};

QString statusLabel(const QString &status) {
    if (status == "completado") return QObject::tr("orders_completed");
    if (status == "cancelado") return QObject::tr("orders_cancelled");
    return QObject::tr("common_pending");
}

QTableWidgetItem *cell(const QVariant &value) {
    auto *it = new QTableWidgetItem();
    it->setData(Qt::DisplayRole, value);
    it->setFlags(it->flags() & ~Qt::ItemIsEditable);
    return it;
}
} // namespace

OrdersWidget::OrdersWidget(QWidget *parent) : QWidget(parent) {
    auto *layout = new QVBoxLayout(this);

    auto *title = new QLabel(QObject::tr("orders_orders_quotes"));
    title->setObjectName("panelTitle");
    layout->addWidget(title);
    auto *hint = Theme::help(QObject::tr("orders_brief"), QObject::tr("orders_created_sales_choose_customer_press"));
    layout->addWidget(hint);
    m_offline = new QLabel(QObject::tr("orders_no_connection_central_database_orders"));
    m_offline->setObjectName("hint");
    m_offline->setVisible(false);
    layout->addWidget(m_offline);

    // Filtro por estado (chips, como las categorías de Ventas) y búsqueda.
    auto *filterRow = new QHBoxLayout();
    filterRow->addWidget(Theme::filterMark());
    m_filter = new QButtonGroup(this);
    const std::pair<Filter, QString> filters[] = {{Pending, QObject::tr("orders_pending")}, {Completed, QObject::tr("orders_filter_completed")},
                                                   {Cancelled, QObject::tr("orders_filter_cancelled")}, {All, QObject::tr("common_all")}};
    for (const auto &[id, text] : filters) {
        auto *chip = new QPushButton(text);
        chip->setObjectName("chip");
        chip->setCheckable(true);
        chip->setChecked(id == Pending);
        m_filter->addButton(chip, id);
        filterRow->addWidget(chip);
    }
    filterRow->addSpacing(12);
    m_search = new QLineEdit();
    m_search->setPlaceholderText(QObject::tr("orders_search_customer_phone_number_product"));
    m_search->setClearButtonEnabled(true);
    filterRow->addWidget(m_search, 1);
    layout->addLayout(filterRow);

    m_table = new QTableWidget(0, 9);
    m_table->setHorizontalHeaderLabels({QObject::tr("common_folio"), QObject::tr("common_date"), QObject::tr("common_customer"), QObject::tr("common_phone"),
                                        QObject::tr("printers_type"), QObject::tr("common_status"), QObject::tr("common_total"), QObject::tr("orders_served"),
                                        QObject::tr("common_sale")});
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(CustomerCol, QHeaderView::Stretch);
    m_table->verticalHeader()->hide();
    m_table->setAlternatingRowColors(true);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setItemDelegateForColumn(Total, new MoneyDelegate(false, m_table));
    m_table->setSortingEnabled(true);
    m_table->sortByColumn(Folio, Qt::DescendingOrder);
    m_table->setAccessibleName(QObject::tr("common_orders"));
    layout->addWidget(m_table, 3);

    m_itemsTitle = new QLabel();
    m_itemsTitle->setObjectName("panelTitle");
    layout->addWidget(m_itemsTitle);
    m_items = new QTableWidget(0, 5);
    m_items->setHorizontalHeaderLabels({QObject::tr("common_product"), QObject::tr("orders_requirements"), QObject::tr("common_quantity"),
                                        QObject::tr("common_price"), QObject::tr("orders_amount")});
    m_items->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_items->horizontalHeader()->setSectionResizeMode(Details, QHeaderView::Stretch);
    m_items->verticalHeader()->hide();
    m_items->setAlternatingRowColors(true);
    m_items->setSelectionMode(QAbstractItemView::NoSelection);
    m_items->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::SelectedClicked | QAbstractItemView::EditKeyPressed);
    m_items->setItemDelegateForColumn(Price, new MoneyDelegate(true, m_items));
    m_items->setItemDelegateForColumn(Amount, new MoneyDelegate(false, m_items));
    m_items->setAccessibleName(QObject::tr("orders_order_items"));
    layout->addWidget(m_items, 2);

    auto *btnRow = new QHBoxLayout();
    m_printBtn = new QPushButton(Theme::icon("printer"), QObject::tr("common_print"));
    m_cancelBtn = new QPushButton(Theme::icon("trash"), QObject::tr("orders_cancel_order"));
    Theme::makeDanger(m_cancelBtn);
    m_chargeBtn = new QPushButton(Theme::icon("cash-w"), QObject::tr("orders_charge_sales"));
    m_chargeBtn->setObjectName("primary");
    btnRow->addWidget(m_printBtn);
    btnRow->addStretch();
    btnRow->addWidget(m_cancelBtn);
    btnRow->addWidget(m_chargeBtn);
    layout->addLayout(btnRow);

    connect(m_filter, &QButtonGroup::idClicked, this, &OrdersWidget::applyFilter);
    connect(m_search, &QLineEdit::textChanged, this, &OrdersWidget::applyFilter);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, [this] {
        const int row = m_table->currentRow();
        m_selectedId = row >= 0 && !m_table->selectedItems().isEmpty() ? m_table->item(row, Folio)->data(Qt::DisplayRole).toInt() : -1;
        showItems();
    });

    // Precio escrito en la tabla de líneas: se guarda al terminar de editar la celda.
    connect(m_items, &QTableWidget::itemChanged, this, [this](QTableWidgetItem *item) {
        const Order *order = current();
        if (!order || item->column() != Price) return;
        const int itemId = item->data(Qt::UserRole).toInt();
        if (!OrderRepository::setItemPrice(order->id, itemId, item->data(Qt::DisplayRole).toDouble()))
            QMessageBox::warning(this, QObject::tr("common_orders"), QObject::tr("orders_could_not_save_price_check"));
        QTimer::singleShot(0, this, &OrdersWidget::reload); // no rehacer la tabla mientras termina de editar esa celda
    });

    connect(m_printBtn, &QPushButton::clicked, this, [this] {
        if (const Order *order = current()) TicketPrinter::printOrder(*order, StoreConfigRepository::load(), this);
    });
    connect(m_cancelBtn, &QPushButton::clicked, this, [this] {
        const Order *order = current();
        if (!order) return;
        if (!Theme::confirmDelete(this, QObject::tr("orders_cancel_order"),
                                  QObject::tr("orders_cancel_order_stay_list_cancelled").arg(order->id).arg(order->customerName),
                                  QObject::tr("orders_cancel_order")))
            return;
        if (!Authorization::request(this, Perm::Cancelar, QObject::tr("orders_auth_cancel"))) return;
        if (!OrderRepository::cancel(order->id))
            QMessageBox::warning(this, QObject::tr("common_orders"), QObject::tr("orders_could_not_cancel_no_longer"));
        reload();
    });
    connect(m_chargeBtn, &QPushButton::clicked, this, [this] {
        const Order *order = current();
        if (!order) return;
        if (order->isQuote())
            return void(QMessageBox::information(this, QObject::tr("common_price_agreed"),
                                                 QObject::tr("orders_order_prices_still_agreed_enter")));
        emit chargeRequested(*order);
    });

    showItems();
}

void OrdersWidget::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    reload(); // otro cajero pudo crear, cobrar o cancelar pedidos
}

void OrdersWidget::reload() {
    m_orders = OrderRepository::all();
    m_offline->setVisible(DatabaseManager::instance().isOffline());
    const int keep = m_selectedId;
    {
        const QSignalBlocker block(m_table);
        m_table->setSortingEnabled(false); // si no, cada celda que se pone reordena las filas a media carga
        m_table->setRowCount(m_orders.size());
        for (int r = 0; r < m_orders.size(); ++r) {
            const Order &o = m_orders[r];
            m_table->setItem(r, Folio, cell(o.id));
            m_table->setItem(r, Date, cell(o.createdAt.toString("yyyy-MM-dd HH:mm")));
            m_table->setItem(r, CustomerCol, cell(o.customerName));
            m_table->setItem(r, Phone, cell(o.customerPhone));
            m_table->setItem(r, Kind, cell(o.isQuote() ? QObject::tr("common_quote") : QObject::tr("common_order")));
            m_table->setItem(r, Status, cell(statusLabel(o.status)));
            m_table->setItem(r, Total, cell(o.total()));
            m_table->setItem(r, Seller, cell(o.sellerName));
            m_table->setItem(r, SaleCol, cell(o.saleId > 0 ? QVariant(o.saleId) : QVariant(QString())));
            m_table->item(r, Folio)->setData(Qt::UserRole, o.status);
        }
        m_table->setSortingEnabled(true);
    }
    applyFilter();
    m_selectedId = -1;
    for (int r = 0; r < m_table->rowCount(); ++r)
        if (m_table->item(r, Folio)->data(Qt::DisplayRole).toInt() == keep && !m_table->isRowHidden(r)) {
            m_table->selectRow(r); // vuelve a llamar a showItems
            m_selectedId = keep;
        }
    showItems();
}

void OrdersWidget::applyFilter() {
    static const QString statuses[] = {"pendiente", "completado", "cancelado"};
    const int filter = m_filter->checkedId();
    const QString needle = m_search->text().trimmed();
    for (int r = 0; r < m_table->rowCount(); ++r) {
        const int id = m_table->item(r, Folio)->data(Qt::DisplayRole).toInt();
        const auto it = std::find_if(m_orders.cbegin(), m_orders.cend(), [id](const Order &o) { return o.id == id; });
        bool show = it != m_orders.cend() && (filter == All || it->status == statuses[filter]);
        if (show && !needle.isEmpty()) {
            bool match = QString::number(it->id) == needle || it->customerName.contains(needle, Qt::CaseInsensitive)
                         || it->customerPhone.contains(needle);
            for (const OrderItem &item : it->items)
                match = match || item.title.contains(needle, Qt::CaseInsensitive) || item.details.contains(needle, Qt::CaseInsensitive);
            show = match;
        }
        m_table->setRowHidden(r, !show);
    }
    if (const int row = m_table->currentRow(); row >= 0 && m_table->isRowHidden(row)) m_table->clearSelection();
}

const Order *OrdersWidget::current() const {
    for (const Order &o : m_orders)
        if (o.id == m_selectedId) return &o;
    return nullptr;
}

void OrdersWidget::showItems() {
    const Order *order = current();
    const bool pending = order && order->status == "pendiente";
    m_itemsTitle->setText(!order ? QObject::tr("orders_choose_order_see_what_customer")
                          : pending && order->isQuote()
                              ? QObject::tr("orders_no_double_click_agreed_set").arg(order->id).arg(order->customerName)
                              : QObject::tr("common_no_value").arg(order->id).arg(order->customerName));
    const QSignalBlocker block(m_items);
    m_items->setRowCount(order ? order->items.size() : 0);
    for (int r = 0; order && r < order->items.size(); ++r) {
        const OrderItem &it = order->items[r];
        m_items->setItem(r, Product, cell(it.productId > 0 ? it.title : QObject::tr("orders_custom").arg(it.title)));
        m_items->setItem(r, Details, cell(it.details));
        m_items->setItem(r, Quantity, cell(it.byWeight ? QString::number(it.quantity / 1000, 'f', 3) + unitSuffix(it.byWeight) : QString::number(it.quantity, 'g', 6)));
        auto *price = cell(it.byWeight ? it.unitPrice * 1000 : it.unitPrice);
        price->setData(Qt::UserRole, it.id);
        // Solo lo personalizado de un pedido pendiente: lo del catálogo tiene su precio.
        if (pending && it.productId <= 0) {
            price->setFlags(price->flags() | Qt::ItemIsEditable);
            price->setToolTip(QObject::tr("orders_double_click_enter_agreed_price"));
        }
        m_items->setItem(r, Price, price);
        m_items->setItem(r, Amount, cell(it.subtotal()));
    }
    m_printBtn->setEnabled(order != nullptr);
    m_cancelBtn->setEnabled(pending);
    m_chargeBtn->setEnabled(pending && SessionManager::instance().currentUser().canSell());
}
