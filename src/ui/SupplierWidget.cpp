#include "include/SupplierWidget.h"
#include "include/Authorization.h"
#include "include/Theme.h"
#include "../database/include/ProductRepository.h"
#include "../database/include/ReportRepository.h"
#include "../database/include/StoreConfigRepository.h"
#include "../database/include/SupplierRepository.h"
#include "../services/include/OrderFile.h"
#include "../services/include/SessionManager.h"
#include <QApplication>
#include <QClipboard>
#include <QDialog>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMap>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

static constexpr int SoldDays = 30; // con lo vendido en estos días se calcula el pedido, como en Estadísticas al abrirla

void copyOrder(QPushButton *button, const QString &order) {
    QApplication::clipboard()->setText(order);
    button->setText(QObject::tr("restock_copied"));
    QTimer::singleShot(2000, button, [button] { button->setText(QObject::tr("restock_copy_order")); });
}

int restockDays() { return QSettings().value("stats/restockDays", 7).toInt(); }

SupplierWidget::SupplierWidget(QWidget *parent) : QWidget(parent) {
    // Como Clientes: formulario a la izquierda y tabla a la derecha.
    auto *mainLayout = new QHBoxLayout(this);
    auto *layout = new QVBoxLayout();
    mainLayout->addLayout(layout, 1);
    m_modeLabel = new QLabel();
    m_modeLabel->setObjectName("panelTitle");
    layout->addWidget(m_modeLabel);

    auto *form = new QFormLayout();
    form->setHorizontalSpacing(14);
    form->setVerticalSpacing(10);
    m_nameEdit = new QLineEdit();
    m_nameEdit->setMaxLength(100);
    m_phoneEdit = new QLineEdit();
    m_phoneEdit->setMaxLength(30);
    m_phoneEdit->setPlaceholderText(QObject::tr("customers_optional"));
    m_notesEdit = new QLineEdit();
    m_notesEdit->setMaxLength(300);
    m_notesEdit->setPlaceholderText(QObject::tr("suppliers_notes_hint"));
    form->addRow(QObject::tr("common_name_label"), m_nameEdit);
    form->addRow(QObject::tr("customers_phone"), m_phoneEdit);
    form->addRow(QObject::tr("suppliers_notes_label"), m_notesEdit);
    layout->addLayout(form);

    auto *btnRow = new QHBoxLayout();
    auto *newBtn = new QPushButton(Theme::icon("plus"), QObject::tr("common_new"));
    auto *deleteBtn = new QPushButton(Theme::icon("trash"), QObject::tr("common_delete"));
    Theme::makeDelete(deleteBtn, this);
    auto *saveBtn = new QPushButton(Theme::icon("device-floppy-w"), QObject::tr("suppliers_save"));
    saveBtn->setObjectName("primary");
    btnRow->addWidget(newBtn);
    btnRow->addStretch();
    btnRow->addWidget(deleteBtn);
    btnRow->addWidget(saveBtn);
    layout->addLayout(btnRow);
    m_orderBtn = new QPushButton(Theme::icon("file-text"), QObject::tr("order_make"));
    layout->addWidget(m_orderBtn);
    auto *hint = new QLabel(QObject::tr("suppliers_hint"));
    hint->setObjectName("hint");
    hint->setWordWrap(true);
    layout->addWidget(hint);
    layout->addStretch();

    m_table = new QTableWidget(0, 4);
    m_table->setHorizontalHeaderLabels({QObject::tr("common_name"), QObject::tr("common_phone"), QObject::tr("suppliers_notes"), QObject::tr("suppliers_products")});
    m_table->setAccessibleName(QObject::tr("suppliers_title"));
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_table->verticalHeader()->hide();
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    mainLayout->addWidget(m_table, 2);

    connect(newBtn, &QPushButton::clicked, this, &SupplierWidget::clearForm);
    connect(saveBtn, &QPushButton::clicked, this, &SupplierWidget::onSave);
    connect(deleteBtn, &QPushButton::clicked, this, &SupplierWidget::onDelete);
    connect(m_orderBtn, &QPushButton::clicked, this, &SupplierWidget::onOrder);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, [this] {
        const int row = m_table->currentRow();
        if (row < 0 || row >= m_suppliers.size() || m_table->selectedItems().isEmpty()) return;
        const Supplier &s = m_suppliers[row];
        m_editingId = s.id;
        m_nameEdit->setText(s.name);
        m_phoneEdit->setText(s.phone);
        m_notesEdit->setText(s.notes);
        m_modeLabel->setText(QObject::tr("common_editing") + s.name);
    });
    clearForm();
}

void SupplierWidget::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    m_orderBtn->setToolTip(QObject::tr("order_make_hint"));
    refreshTable(); // en Productos u otra caja pudieron cambiar
}

void SupplierWidget::clearForm() {
    m_editingId = -1;
    for (QLineEdit *e : {m_nameEdit, m_phoneEdit, m_notesEdit}) e->clear();
    m_modeLabel->setText(QObject::tr("suppliers_new"));
    m_table->clearSelection();
    m_nameEdit->setFocus();
}

void SupplierWidget::refreshTable() {
    const QSignalBlocker block(m_table); // lo que se está escribiendo no se pisa
    m_suppliers = SupplierRepository::all();
    m_table->clearSelection();
    m_table->setRowCount(m_suppliers.size());
    for (int i = 0; i < m_suppliers.size(); ++i) {
        const Supplier &s = m_suppliers[i];
        const QStringList cells{s.name, s.phone, s.notes, QString::number(s.products)};
        for (int c = 0; c < cells.size(); ++c) {
            auto *item = new QTableWidgetItem(cells[c]);
            item->setToolTip(cells[c]);
            if (c == 3) item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            m_table->setItem(i, c, item);
        }
        if (s.id == m_editingId) m_table->selectRow(i);
    }
}

void SupplierWidget::onSave() {
    if (!Authorization::request(this, Perm::Productos, QObject::tr("suppliers_save"))) return;
    Supplier s;
    s.id = m_editingId;
    s.name = m_nameEdit->text();
    s.phone = m_phoneEdit->text().trimmed();
    s.notes = m_notesEdit->text().trimmed();
    QString error;
    if (!SupplierRepository::save(s, &error)) return void(QMessageBox::warning(this, QObject::tr("common_check_data"), error));
    clearForm();
    refreshTable();
}

void SupplierWidget::onDelete() {
    if (m_editingId < 0 || !Authorization::request(this, Perm::Productos, QObject::tr("suppliers_delete"))) return;
    const auto s = std::find_if(m_suppliers.cbegin(), m_suppliers.cend(), [this](const Supplier &x) { return x.id == m_editingId; });
    if (s == m_suppliers.cend()
        || !Theme::confirmDelete(this, QObject::tr("suppliers_delete"), QObject::tr("suppliers_delete_question").arg(s->name).arg(s->products))) return;
    if (!SupplierRepository::remove(m_editingId, SessionManager::instance().currentUser()))
        QMessageBox::critical(this, QObject::tr("suppliers_delete"), QObject::tr("suppliers_could_not_save"));
    clearForm();
    refreshTable();
}

void SupplierWidget::onOrder() {
    const QString title = QObject::tr("order_make");
    const auto supplier = std::find_if(m_suppliers.cbegin(), m_suppliers.cend(), [this](const Supplier &s) { return s.id == m_editingId; });
    if (supplier == m_suppliers.cend()) return void(QMessageBox::information(this, title, QObject::tr("suppliers_choose")));
    const Supplier to = *supplier;
    const QDate today = QDate::currentDate();
    QVector<RestockItem> items = ReportRepository::restock(today.addDays(-SoldDays), today, restockDays(), true);
    items.removeIf([&](const RestockItem &r) { return r.supplierId != to.id; });
    std::stable_partition(items.begin(), items.end(), [](const RestockItem &r) { return r.stock <= 0; }); // lo agotado, arriba

    const QSet<int> composites = ProductRepository::compositeIds();
    int uncounted = 0; // sin inventario no se sabe si faltan
    for (const Product &p : ProductRepository::all()) uncounted += p.supplierId == to.id && !p.trackStock && !composites.contains(p.id);
    const QString note = uncounted ? "\n\n" + QObject::tr("order_uncounted").arg(uncounted) : QString();
    if (items.isEmpty()) return void(QMessageBox::information(this, title, QObject::tr("order_nothing").arg(to.name) + note));

    QDialog dlg(this);
    dlg.setWindowTitle(title + " · " + to.name);
    auto *layout = new QVBoxLayout(&dlg);
    auto *hint = new QLabel(QObject::tr("order_hint").arg(SoldDays).arg(restockDays()) + note);
    hint->setWordWrap(true);
    hint->setObjectName("hint");
    layout->addWidget(hint);
    auto *table = new QTableWidget(items.size(), 5);
    table->setHorizontalHeaderLabels({QObject::tr("common_product"), QObject::tr("common_stock"), QObject::tr("report_minimum"),
                                      QObject::tr("restock_per_day"), QObject::tr("restock_order")});
    table->setAccessibleName(dlg.windowTitle());
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->verticalHeader()->hide();
    table->verticalHeader()->setDefaultSectionSize(40); // cabe el control de cantidad
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionMode(QAbstractItemView::NoSelection);
    QVector<QDoubleSpinBox *> amounts;
    for (int i = 0; i < items.size(); ++i) {
        const RestockItem &r = items[i];
        const QStringList cells{r.title, Product::quantityText(r.stock, r.byWeight), Product::quantityText(r.minStock, r.byWeight),
                                r.perDay > 0 ? Product::quantityText(r.byWeight ? r.perDay : std::round(r.perDay * 100) / 100, r.byWeight) : QObject::tr("restock_not_sold")};
        for (int c = 0; c < cells.size(); ++c) {
            auto *item = new QTableWidgetItem(cells[c]);
            if (c > 0) item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            if (c == 1 && r.stock <= 0) item->setForeground(Theme::color("danger"));
            item->setToolTip(cells[c]);
            table->setItem(i, c, item);
        }
        auto *spin = new QDoubleSpinBox();
        spin->setRange(0, 1000000);
        spin->setDecimals(r.byWeight ? 3 : 0);
        spin->setSuffix(r.byWeight ? " " + unitName(r.byWeight) : QObject::tr("common_pcs"));
        spin->setValue(r.byWeight ? r.suggested / 1000 : r.suggested);
        spin->setAccessibleName(QObject::tr("restock_order") + " " + r.title);
        table->setCellWidget(i, 4, spin);
        amounts << spin;
    }
    layout->addWidget(table, 1);

    auto *buttons = new QHBoxLayout();
    auto *cancel = new QPushButton(QObject::tr("common_cancel"));
    auto *copy = new QPushButton(QObject::tr("restock_copy_order"));
    auto *save = new QPushButton(Theme::icon("device-floppy-w"), QObject::tr("order_save"));
    save->setObjectName("primary");
    for (QPushButton *b : {cancel, copy, save}) {
        b->setAutoDefault(false); // Enter en una cantidad no guarda
        b->setCursor(Qt::PointingHandCursor);
    }
    buttons->addStretch();
    buttons->addWidget(cancel);
    buttons->addWidget(copy);
    buttons->addWidget(save);
    layout->addLayout(buttons);

    const QString store = StoreConfigRepository::load().storeName;
    const auto chosen = [&] { // lo que lleva cantidad; vacío = ya avisó
        QVector<RestockItem> order;
        for (int i = 0; i < items.size(); ++i) {
            amounts[i]->interpretText();
            RestockItem r = items[i];
            r.suggested = r.byWeight ? std::round(amounts[i]->value() * 1000) : amounts[i]->value();
            if (r.suggested > 0) order << r;
        }
        if (order.isEmpty()) QMessageBox::information(&dlg, title, QObject::tr("order_no_amounts"));
        return order;
    };
    connect(cancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    connect(copy, &QPushButton::clicked, &dlg, [&] {
        if (const auto order = chosen(); !order.isEmpty()) copyOrder(copy, ReportRepository::orderText(order, to.id, store));
    });
    connect(save, &QPushButton::clicked, &dlg, [&] {
        const auto order = chosen();
        if (order.isEmpty()) return;
        QString name = to.name;
        name.replace(QRegularExpression(R"([\\/:*?"<>|])"), "-"); // no valen en un nombre de archivo de Windows
        const QMap<QString, QString> types{{".odt", QObject::tr("order_odt")}, {".ods", QObject::tr("order_ods")}, {".xlsx", QObject::tr("order_xlsx")},
                                           {".csv", QObject::tr("products_csv_csv")}};
        const QString folder = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
        QString filter = types[".odt"];
        QString path = QFileDialog::getSaveFileName(&dlg, title, folder + "/" + QObject::tr("order_file_name").arg(name, today.toString(Qt::ISODate)) + ".odt",
                                                    types.values().join(";;"), &filter);
        if (path.isEmpty()) return;
        // Manda el tipo elegido, aunque el nombre propuesto traiga la extensión de otro.
        const QString wanted = types.key(filter, ".odt");
        if (!path.endsWith(wanted, Qt::CaseInsensitive)) {
            for (const QString &other : types.keys())
                if (path.endsWith(other, Qt::CaseInsensitive)) path.chop(other.size());
            path += wanted;
            if (QFile::exists(path) && QMessageBox::question(&dlg, title, QObject::tr("order_replace").arg(QFileInfo(path).fileName())) != QMessageBox::Yes) return;
        }
        QStringList heading{QObject::tr("restock_order_from").arg(store), QObject::tr("suppliers_label") + " " + to.name};
        if (!to.phone.isEmpty()) heading << QObject::tr("customers_phone") + " " + to.phone;
        heading << QLocale().toString(today, QLocale::ShortFormat);
        if (!saveOrderFile(path, heading, ReportRepository::orderRows(order), 2))
            return void(QMessageBox::critical(&dlg, title, QObject::tr("products_could_not_save_file")));
        QMessageBox::information(&dlg, title, QObject::tr("order_saved").arg(QDir::toNativeSeparators(path)));
        dlg.accept();
    });
    dlg.resize(qMin(820, window()->width() - 40), qMin(560, window()->height() - 40));
    dlg.exec();
}
