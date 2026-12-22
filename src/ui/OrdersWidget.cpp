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
enum Col { Folio, Date, Customer, Phone, Kind, Status, Total, Seller, SaleCol };
enum ItemCol { Product, Details, Quantity, Price, Amount };

// Montos guardados como número (para ordenar bien la columna) y mostrados como $0.00. Con zeroPending,
// 0 se lee "Por acordar"; al editarlo, un campo de dinero que no acepta negativos.
class MoneyDelegate : public QStyledItemDelegate {
public:
    MoneyDelegate(bool zeroPending, QObject *parent) : QStyledItemDelegate(parent), m_zeroPending(zeroPending) {}
    QString displayText(const QVariant &value, const QLocale &) const override {
        if (value.typeId() != QMetaType::Double) return value.toString();
        if (m_zeroPending && value.toDouble() < 0.005) return QObject::tr("Por acordar");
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
    if (status == "completado") return QObject::tr("Completado");
    if (status == "cancelado") return QObject::tr("Cancelado");
    return QObject::tr("Pendiente");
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

    auto *title = new QLabel(QObject::tr("Pedidos y cotizaciones"));
    title->setObjectName("panelTitle");
    layout->addWidget(title);
    auto *hint = new QLabel(QObject::tr("Se crean en Ventas: elige al cliente y pulsa \"Crear pedido\". "
                                        "Clic en el encabezado de una columna para ordenar."));
    hint->setObjectName("hint");
    hint->setWordWrap(true);
    layout->addWidget(hint);
    m_offline = new QLabel(QObject::tr("Sin conexión con la base central: los pedidos no están disponibles por ahora."));
    m_offline->setObjectName("hint");
    m_offline->setVisible(false);
    layout->addWidget(m_offline);

    // Filtro por estado (chips, como las categorías de Ventas) y búsqueda.
    auto *filterRow = new QHBoxLayout();
    m_filter = new QButtonGroup(this);
    const std::pair<Filter, QString> filters[] = {{Pending, QObject::tr("Pendientes")}, {Completed, QObject::tr("Completados")},
                                                   {Cancelled, QObject::tr("Cancelados")}, {All, QObject::tr("Todos")}};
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
    m_search->setPlaceholderText(QObject::tr("Buscar por cliente, teléfono, folio o producto…"));
    m_search->setClearButtonEnabled(true);
    filterRow->addWidget(m_search, 1);
    layout->addLayout(filterRow);

    m_table = new QTableWidget(0, 9);
    m_table->setHorizontalHeaderLabels({QObject::tr("Folio"), QObject::tr("Fecha"), QObject::tr("Cliente"), QObject::tr("Teléfono"),
                                        QObject::tr("Tipo"), QObject::tr("Estado"), QObject::tr("Total"), QObject::tr("Atendió"),
                                        QObject::tr("Venta")});
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(Customer, QHeaderView::Stretch);
    m_table->verticalHeader()->hide();
    m_table->setAlternatingRowColors(true);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setItemDelegateForColumn(Total, new MoneyDelegate(false, m_table));
    m_table->setSortingEnabled(true);
    m_table->sortByColumn(Folio, Qt::DescendingOrder);
    m_table->setAccessibleName(QObject::tr("Pedidos"));
    layout->addWidget(m_table, 3);

    m_itemsTitle = new QLabel();
    m_itemsTitle->setObjectName("panelTitle");
    layout->addWidget(m_itemsTitle);
    m_items = new QTableWidget(0, 5);
    m_items->setHorizontalHeaderLabels({QObject::tr("Producto"), QObject::tr("Requerimientos"), QObject::tr("Cantidad"),
                                        QObject::tr("Precio"), QObject::tr("Importe")});
    m_items->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_items->horizontalHeader()->setSectionResizeMode(Details, QHeaderView::Stretch);
    m_items->verticalHeader()->hide();
    m_items->setAlternatingRowColors(true);
    m_items->setSelectionMode(QAbstractItemView::NoSelection);
    m_items->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::SelectedClicked | QAbstractItemView::EditKeyPressed);
    m_items->setItemDelegateForColumn(Price, new MoneyDelegate(true, m_items));
    m_items->setItemDelegateForColumn(Amount, new MoneyDelegate(false, m_items));
    m_items->setAccessibleName(QObject::tr("Productos del pedido"));
    layout->addWidget(m_items, 2);

    auto *btnRow = new QHBoxLayout();
    m_printBtn = new QPushButton(Theme::icon("printer"), QObject::tr("Imprimir"));
    m_cancelBtn = new QPushButton(Theme::icon("trash"), QObject::tr("Cancelar pedido"));
    Theme::makeDanger(m_cancelBtn);
    m_chargeBtn = new QPushButton(Theme::icon("cash-w"), QObject::tr("Cobrar en Ventas"));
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
            QMessageBox::warning(this, QObject::tr("Pedidos"), QObject::tr("No se pudo guardar el precio. Revisa la conexión e inténtalo de nuevo."));
        QTimer::singleShot(0, this, &OrdersWidget::reload); // no rehacer la tabla mientras termina de editar esa celda
    });

    connect(m_printBtn, &QPushButton::clicked, this, [this] {
        if (const Order *order = current()) TicketPrinter::printOrder(*order, StoreConfigRepository::load(), this);
    });
    connect(m_cancelBtn, &QPushButton::clicked, this, [this] {
        const Order *order = current();
        if (!order) return;
        if (!Theme::confirmDelete(this, QObject::tr("Cancelar pedido"),
                                  QObject::tr("¿Cancelar el pedido %1 de %2? Seguirá en la lista, como cancelado.").arg(order->id).arg(order->customerName),
                                  QObject::tr("Cancelar pedido")))
            return;
        if (!Authorization::request(this, Perm::Cancelar, QObject::tr("Cancelar un pedido"))) return;
        if (!OrderRepository::cancel(order->id))
            QMessageBox::warning(this, QObject::tr("Pedidos"), QObject::tr("No se pudo cancelar: ya no está pendiente o no hay conexión."));
        reload();
    });
    connect(m_chargeBtn, &QPushButton::clicked, this, [this] {
        const Order *order = current();
        if (!order) return;
        if (order->isQuote())
            return void(QMessageBox::information(this, QObject::tr("Precio por acordar"),
                                                 QObject::tr("Este pedido tiene precios por acordar. Escríbelos en la columna Precio (doble clic) antes de cobrarlo.")));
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
            m_table->setItem(r, Customer, cell(o.customerName));
            m_table->setItem(r, Phone, cell(o.customerPhone));
            m_table->setItem(r, Kind, cell(o.isQuote() ? QObject::tr("Cotización") : QObject::tr("Pedido")));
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
    m_itemsTitle->setText(!order ? QObject::tr("Elige un pedido para ver lo que pidió el cliente")
                          : pending && order->isQuote()
                              ? QObject::tr("Folio %1 · %2 — doble clic en \"Por acordar\" para poner el precio").arg(order->id).arg(order->customerName)
                              : QObject::tr("Folio %1 · %2").arg(order->id).arg(order->customerName));
    const QSignalBlocker block(m_items);
    m_items->setRowCount(order ? order->items.size() : 0);
    for (int r = 0; order && r < order->items.size(); ++r) {
        const OrderItem &it = order->items[r];
        m_items->setItem(r, Product, cell(it.productId > 0 ? it.title : QObject::tr("%1 (personalizado)").arg(it.title)));
        m_items->setItem(r, Details, cell(it.details));
        m_items->setItem(r, Quantity, cell(it.byWeight ? QObject::tr("%1 kg").arg(it.quantity / 1000, 0, 'f', 3) : QString::number(it.quantity, 'g', 6)));
        auto *price = cell(it.byWeight ? it.unitPrice * 1000 : it.unitPrice);
        price->setData(Qt::UserRole, it.id);
        // Solo lo personalizado de un pedido pendiente: lo del catálogo tiene su precio.
        if (pending && it.productId <= 0) {
            price->setFlags(price->flags() | Qt::ItemIsEditable);
            price->setToolTip(QObject::tr("Doble clic para escribir el precio acordado"));
        }
        m_items->setItem(r, Price, price);
        m_items->setItem(r, Amount, cell(it.subtotal()));
    }
    m_printBtn->setEnabled(order != nullptr);
    m_cancelBtn->setEnabled(pending);
    m_chargeBtn->setEnabled(pending && SessionManager::instance().currentUser().canSell());
}
