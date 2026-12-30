#include "include/StockDialog.h"
#include "include/StatsWidget.h"
#include "include/Theme.h"
#include "../database/include/ProductRepository.h"
#include "../database/include/StoreConfigRepository.h"
#include "../services/include/SessionManager.h"
#include "../services/include/TelegramService.h"
#include "../services/include/TicketPrinter.h"
#include "../models/StoredText.h"
#include <QCheckBox>
#include <QComboBox>
#include <QCompleter>
#include <QDateEdit>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QHash>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QStandardItemModel>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

namespace {
// Cerrar con productos en la lista pregunta antes: Esc por descuido no la pierde.
class ListDialog : public QDialog {
public:
    using QDialog::QDialog;
    QTableWidget *table = nullptr;
    void reject() override {
        if (table->rowCount() > 0
            && QMessageBox::question(this, windowTitle(), QObject::tr("stock_list_not_recorded_discard")) != QMessageBox::Yes)
            return;
        QDialog::reject();
    }
};

void printFolio(int folio, QWidget *parent) {
    QVector<StockEntry> entries;
    for (const StockEntry &e : ProductRepository::stockEntries())
        if (e.folio == folio) entries.prepend(e); // vienen de la más reciente: en el papel, como se capturaron
    if (!entries.isEmpty()) TicketPrinter::printStockEntries(entries, StoreConfigRepository::load(), parent);
}

QTableWidget *makeTable(const QStringList &headers, const QString &name) {
    auto *t = new QTableWidget(0, headers.size());
    t->setHorizontalHeaderLabels(headers);
    t->setAccessibleName(name);
    t->verticalHeader()->hide();
    t->verticalHeader()->setDefaultSectionSize(40); // cabe el control de cantidad
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    return t;
}
} // namespace

QStringList stockEntryHeaders() {
    return {QObject::tr("common_date"), QObject::tr("common_folio"), QObject::tr("printers_type"), QObject::tr("common_product"),
            QObject::tr("common_quantity"), QObject::tr("returns_reason"), QObject::tr("common_username")};
}

QStringList stockEntryCells(const StockEntry &e) {
    return {e.timestamp.toString("dd/MM/yyyy HH:mm"), QString::number(e.folio), e.quantity < 0 ? QObject::tr("common_cash_out") : QObject::tr("common_cash"),
            e.productTitle, (e.quantity > 0 ? "+" : "") + Product::quantityText(e.quantity, e.byWeight), StoredText::showReason(e.reason), e.userName};
}

bool showStockDialog(bool out, QWidget *parent) {
    ListDialog dlg(parent);
    dlg.setWindowTitle(out ? QObject::tr("common_stock_out") : QObject::tr("common_stock_entry"));
    auto *layout = new QVBoxLayout(&dlg);

    QVector<Product> choices = ProductRepository::all();
    const QSet<int> composites = ProductRepository::compositeIds();
    choices.removeIf([&](const Product &p) { return !p.trackStock && !composites.contains(p.id); }); // no se cuentan (servicios)
    auto *model = new QStandardItemModel(&dlg);
    for (Product &p : choices) {
        p.image.clear();
        auto *item = new QStandardItem(p.barcode.isEmpty() ? p.title : p.title + "  —  " + p.barcode);
        item->setData(p.id, Qt::UserRole);
        model->appendRow(item);
    }
    auto *search = new QLineEdit();
    search->setPlaceholderText(QObject::tr("common_search_product_name_barcode_enter"));
    search->setAccessibleName(QObject::tr("stock_find_product"));
    search->addAction(Theme::icon("search"), QLineEdit::LeadingPosition);
    search->setClearButtonEnabled(true);
    auto *completer = new QCompleter(model, &dlg);
    completer->setCaseSensitivity(Qt::CaseInsensitive);
    completer->setFilterMode(Qt::MatchContains);
    completer->setMaxVisibleItems(10);
    Theme::stylePopup(completer);
    search->setCompleter(completer);
    layout->addWidget(search);
    const QString note = QObject::tr("stock_composite_product_moves_products_made");
    auto *hint = new QLabel(note);
    hint->setObjectName("hint");
    hint->setWordWrap(true);
    layout->addWidget(hint);

    auto *table = makeTable({QObject::tr("common_product"), QObject::tr("common_stock"), QObject::tr("common_quantity"), QString()}, dlg.windowTitle());
    table->setSelectionMode(QAbstractItemView::NoSelection);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    dlg.table = table;
    layout->addWidget(table, 1);

    auto *reasonRow = new QHBoxLayout();
    auto *reason = new QComboBox();
    reason->setEditable(true);
    reason->setAccessibleName(QObject::tr("returns_reason"));
    reason->addItems(out ? QStringList{QObject::tr("stock_waste_damaged_product"), QObject::tr("stock_expired_product"), QObject::tr("stock_internal_use"),
                                       QObject::tr("stock_transfer_another_store"), QObject::tr("stock_theft_shortage")}
                         : QStringList{QObject::tr("stock_purchase_supplier"), QObject::tr("stock_transfer_from_store"), QObject::tr("stock_surplus_found_count")});
    reason->setCurrentIndex(-1);
    reason->lineEdit()->setMaxLength(200);
    reason->lineEdit()->setPlaceholderText(out ? QObject::tr("stock_required_choose_one_type") : QObject::tr("stock_optional_choose_one_type"));
    reasonRow->addWidget(new QLabel(QObject::tr("common_reason")));
    reasonRow->addWidget(reason, 1);
    layout->addLayout(reasonRow);

    auto *buttons = new QHBoxLayout();
    auto *print = new QCheckBox(QObject::tr("stock_print_slip"));
    print->setCursor(Qt::PointingHandCursor);
    print->setChecked(out);
    auto *cancel = new QPushButton(QObject::tr("common_cancel"));
    auto *save = new QPushButton(out ? QObject::tr("cut_register_out") : QObject::tr("cut_register_in"));
    save->setObjectName("primary");
    for (QPushButton *b : {cancel, save}) b->setAutoDefault(false); // el Enter del escáner agrega, no registra
    buttons->addWidget(print);
    buttons->addStretch();
    buttons->addWidget(cancel);
    buttons->addWidget(save);
    layout->addLayout(buttons);

    const auto quantityAt = [table](int row) { return static_cast<QDoubleSpinBox *>(table->cellWidget(row, 2)); };
    const auto add = [&](int id) {
        const auto p = ProductRepository::findById(id); // existencias de este momento
        if (!p) return;
        hint->setText(note); // quita el "no se encontró" anterior
        for (int row = 0; row < table->rowCount(); ++row)
            if (table->item(row, 0)->data(Qt::UserRole).toInt() == id) { // ya está: uno más
                quantityAt(row)->stepUp();
                return;
            }
        const int row = table->rowCount();
        table->insertRow(row);
        auto *name = new QTableWidgetItem(p->title);
        name->setData(Qt::UserRole, id);
        name->setData(Qt::UserRole + 1, int(p->soldByWeight));
        name->setToolTip(p->barcode);
        table->setItem(row, 0, name);
        auto *stock = new QTableWidgetItem(composites.contains(id) ? QObject::tr("common_composite") : Product::quantityText(p->stock, p->soldByWeight));
        stock->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        table->setItem(row, 1, stock);
        auto *qty = new QDoubleSpinBox();
        qty->setAccessibleName(QObject::tr("common_quantity_value").arg(p->title));
        qty->setDecimals(p->soldByWeight ? 3 : 0);
        qty->setRange(p->soldByWeight ? 0.001 : 1, 9999999);
        qty->setSuffix(p->soldByWeight ? unitSuffix(p->soldByWeight) : QObject::tr("common_pcs"));
        qty->setValue(1);
        table->setCellWidget(row, 2, qty);
        auto *remove = new QPushButton(QStringLiteral("×"));
        remove->setAutoDefault(false);
        remove->setToolTip(QObject::tr("common_remove_value").arg(p->title));
        remove->setAccessibleName(remove->toolTip());
        table->setCellWidget(row, 3, remove);
        QObject::connect(remove, &QPushButton::clicked, table, [table, remove] {
            for (int r = 0; r < table->rowCount(); ++r)
                if (table->cellWidget(r, 3) == remove) return table->removeRow(r);
        });
        table->scrollToBottom();
    };
    QObject::connect(completer, qOverload<const QModelIndex &>(&QCompleter::activated), &dlg, [&](const QModelIndex &index) {
        add(index.data(Qt::UserRole).toInt());
        QTimer::singleShot(0, search, &QLineEdit::clear); // después de que el completer escriba su texto
    });
    QObject::connect(search, &QLineEdit::returnPressed, &dlg, [&] {
        const QString term = search->text().trimmed();
        if (term.isEmpty()) return;
        int found = -1, matches = 0;
        for (const Product &p : std::as_const(choices)) {
            if (p.barcode == term) { found = p.id; matches = 1; break; } // escáner: código exacto
            if (p.title.contains(term, Qt::CaseInsensitive) || (term.size() >= 3 && p.barcode.contains(term))) { found = p.id; ++matches; }
        }
        if (matches == 0) { // seleccionado: el siguiente escaneo lo reemplaza
            hint->setText(QObject::tr("stock_not_found").arg(term));
            search->selectAll();
        }
        if (matches != 1) return; // varios: la lista de sugerencias sigue abierta para elegir
        add(found);
        search->clear();
    });
    QObject::connect(cancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    QObject::connect(save, &QPushButton::clicked, &dlg, [&] {
        const QString why = StoredText::saveReason(reason->currentText().trimmed());
        if (table->rowCount() == 0) {
            QMessageBox::information(&dlg, dlg.windowTitle(), QObject::tr("stock_find_add_least_one_product"));
            return search->setFocus();
        }
        if (out && why.isEmpty()) {
            QMessageBox::information(&dlg, dlg.windowTitle(), QObject::tr("stock_enter_reason_stock_out"));
            return reason->setFocus();
        }
        QVector<StockEntry> items;
        for (int row = 0; row < table->rowCount(); ++row) {
            const QTableWidgetItem *name = table->item(row, 0);
            StockEntry e;
            e.productId = name->data(Qt::UserRole).toInt();
            e.productTitle = name->text();
            e.byWeight = SaleUnit(name->data(Qt::UserRole + 1).toInt());
            e.quantity = quantityAt(row)->value() * (e.byWeight ? 1000 : 1) * (out ? -1 : 1); // la BD guarda gramos
            items << e;
        }
        QHash<int, double> moved; // por producto: uno puede salir solo y también dentro de un compuesto
        for (const StockEntry &e : ProductRepository::withComponents(items)) moved[e.productId] += e.quantity;
        QStringList negative; // del compuesto no: lo que hay de verdad son sus componentes
        for (auto it = moved.cbegin(); out && it != moved.cend(); ++it)
            if (const auto p = ProductRepository::findById(it.key()); p && !composites.contains(p->id) && p->stock + it.value() < 0)
                negative << QString("• %1: %2").arg(p->title, Product::quantityText(p->stock + it.value(), p->soldByWeight));
        if (!negative.isEmpty()
            && QMessageBox::question(&dlg, dlg.windowTitle(), QObject::tr("stock_not_enough_stock_would_go")
                                         .arg(negative.mid(0, 10).join('\n') + (negative.size() > 10 ? "\n…" : ""))) != QMessageBox::Yes)
            return;
        const int folio = ProductRepository::moveStock(items, why, SessionManager::instance().currentUser());
        if (folio < 0)
            return void(QMessageBox::critical(&dlg, dlg.windowTitle(), QObject::tr("stock_could_not_record_no_product")));
        for (auto it = moved.cbegin(); out && it != moved.cend(); ++it) // como en las ventas: avisa solo al cruzar el mínimo
            if (const auto p = ProductRepository::findById(it.key()); p && p->trackStock && p->stock <= p->minStock && p->stock - it.value() > p->minStock)
                TelegramService::notifyLowStock(*p);
        if (print->isChecked()) printFolio(folio, &dlg);
        dlg.accept();
    });
    dlg.resize(qMin(720, parent->window()->width() - 40), qMin(560, parent->window()->height() - 40));
    search->setFocus();
    return dlg.exec() == QDialog::Accepted;
}

void showStockHistory(QWidget *parent) {
    QDialog dlg(parent);
    dlg.setWindowTitle(QObject::tr("common_stock_history"));
    auto *layout = new QVBoxLayout(&dlg);
    auto *from = new QDateEdit(QDate::currentDate().addDays(-30));
    auto *to = new QDateEdit(QDate::currentDate());
    auto *filter = new QLineEdit();
    filter->setPlaceholderText(QObject::tr("stock_filter_product_number_reason_user"));
    filter->setAccessibleName(QObject::tr("stock_filter_history"));
    filter->setClearButtonEnabled(true);
    auto *table = makeTable(stockEntryHeaders(), dlg.windowTitle());
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setWordWrap(false);
    table->horizontalHeader()->setStretchLastSection(true);
    auto *hint = Theme::help(QObject::tr("stock_history_brief"), QObject::tr("stock_sales_returns_change_stock_see"));

    const QVector<StockEntry> entries = ProductRepository::stockEntries();
    const auto refresh = [&] {
        const QDate a = qMin(from->date(), to->date()), b = qMax(from->date(), to->date());
        const QString term = filter->text().trimmed();
        table->setRowCount(0);
        for (const StockEntry &e : entries) {
            const QStringList cells = stockEntryCells(e);
            if (e.timestamp.date() < a || e.timestamp.date() > b || !cells.join('\n').contains(term, Qt::CaseInsensitive)) continue;
            const int row = table->rowCount();
            table->insertRow(row);
            for (int c = 0; c < cells.size(); ++c) {
                auto *item = new QTableWidgetItem(cells[c]);
                item->setToolTip(cells[c]);
                if (c == 4) item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
                if (c == 4 && e.quantity < 0) item->setForeground(Theme::color("danger"));
                table->setItem(row, c, item);
            }
        }
        table->resizeColumnsToContents();
        for (int c = 0; c < table->columnCount(); ++c) table->setColumnWidth(c, qMin(table->columnWidth(c) + 12, 320));
    };
    auto *top = periodRow(&dlg, from, to, refresh);
    top->addWidget(filter, 1);
    layout->addLayout(top);
    layout->addWidget(table, 1);
    layout->addWidget(hint);
    auto *buttons = new QHBoxLayout();
    auto *print = new QPushButton(Theme::icon("printer"), QObject::tr("stock_print_slip"));
    print->setEnabled(false);
    auto *close = new QPushButton(QObject::tr("sell_close"));
    buttons->addWidget(print);
    buttons->addStretch();
    buttons->addWidget(close);
    layout->addLayout(buttons);
    for (QPushButton *b : dlg.findChildren<QPushButton *>()) b->setAutoDefault(false); // Enter en el filtro no pulsa nada
    QObject::connect(filter, &QLineEdit::textChanged, &dlg, refresh);
    QObject::connect(table, &QTableWidget::itemSelectionChanged, &dlg, [&] { print->setEnabled(!table->selectedItems().isEmpty()); });
    QObject::connect(print, &QPushButton::clicked, &dlg, [&] { printFolio(table->item(table->currentRow(), 1)->text().toInt(), &dlg); });
    QObject::connect(close, &QPushButton::clicked, &dlg, &QDialog::accept);
    refresh();
    dlg.resize(qMin(1000, parent->window()->width() - 40), qMin(620, parent->window()->height() - 40));
    filter->setFocus();
    dlg.exec();
}
