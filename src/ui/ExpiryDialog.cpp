#include "include/ExpiryDialog.h"
#include "include/Authorization.h"
#include "include/LabelDialog.h"
#include "include/Theme.h"
#include "../database/include/DatabaseManager.h"
#include "../database/include/LotRepository.h"
#include "../database/include/ProductRepository.h"
#include "../database/include/StoreConfigRepository.h"
#include "../models/StoredText.h"
#include "../services/include/SessionManager.h"
#include "../services/include/TelegramService.h"
#include <QApplication>
#include <QCheckBox>
#include <QDateEdit>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QTableWidget>
#include <QVBoxLayout>

static QString expiryText(const ProductLot &lot, const QDate &today) {
    if (!lot.expires.isValid()) return QObject::tr("expiry_no_date");
    const qint64 days = today.daysTo(lot.expires);
    return days < 0 ? QObject::tr("expiry_expired_ago").arg(-days) : days == 0 ? QObject::tr("expiry_today") : QObject::tr("expiry_in_days").arg(days);
}

// Lo que se puede poner en un lote: lo suyo más lo que no tiene fecha.
static void editLot(ProductLot lot, double undated, QWidget *parent) {
    const double scale = lot.byWeight ? 1000 : 1; // la BD guarda gramos
    QDialog dlg(parent);
    dlg.setWindowTitle(lot.productTitle);
    auto *form = new QFormLayout(&dlg);
    auto *date = new QDateEdit(lot.expires.isValid() ? lot.expires : QDate::currentDate());
    date->setCalendarPopup(true);
    date->setDisplayFormat("dd/MM/yyyy");
    auto *code = new QLineEdit(lot.code);
    code->setMaxLength(60);
    code->setPlaceholderText(QObject::tr("customers_optional"));
    auto *quantity = new QDoubleSpinBox();
    quantity->setCursor(Qt::PointingHandCursor);
    quantity->setDecimals(3);
    quantity->setRange(0, (lot.id < 0 ? undated : lot.quantity + undated) / scale);
    quantity->setSuffix(lot.byWeight ? unitSuffix(lot.byWeight) : QObject::tr("common_pcs"));
    quantity->setValue(lot.quantity / scale);
    auto *hint = new QLabel(lot.id < 0 ? QObject::tr("expiry_set_date_hint") : QObject::tr("expiry_edit_hint"));
    hint->setObjectName("hint");
    hint->setWordWrap(true);
    form->addRow(QObject::tr("expiry_date_label"), date);
    form->addRow(QObject::tr("expiry_lot_label"), code);
    form->addRow(QObject::tr("expiry_left_label"), quantity);
    form->addRow(hint);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Cancel)->setText(QObject::tr("common_cancel"));
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(buttons);
    if (dlg.exec() != QDialog::Accepted) return;
    lot.expires = date->date();
    lot.code = code->text().trimmed();
    lot.quantity = quantity->value() * scale;
    if (!LotRepository::save(lot)) QMessageBox::critical(parent, dlg.windowTitle(), QObject::tr("expiry_could_not_save"));
}

static void discardLot(const ProductLot &lot, QWidget *parent) {
    const double scale = lot.byWeight ? 1000 : 1;
    bool ok = false;
    const double quantity = QInputDialog::getDouble(parent, QObject::tr("expiry_discard"),
        QObject::tr("expiry_discard_how_much").arg(lot.productTitle, Product::quantityText(lot.quantity, lot.byWeight)),
        lot.quantity / scale, 0.001, lot.quantity / scale, 3, &ok);
    if (!ok) return;
    StockEntry e;
    e.productId = lot.productId;
    e.productTitle = lot.productTitle;
    e.byWeight = lot.byWeight;
    e.quantity = -quantity * scale;
    e.lotId = lot.id;
    const auto before = ProductRepository::findById(lot.productId);
    if (ProductRepository::moveStock({e}, StoredText::saveReason(QObject::tr("stock_expired_product")), SessionManager::instance().currentUser()) < 0)
        return void(QMessageBox::critical(parent, QObject::tr("expiry_discard"), QObject::tr("expiry_could_not_save")));
    const auto p = ProductRepository::findById(lot.productId);
    if (before && p && p->stock <= p->minStock && before->stock > p->minStock) TelegramService::notifyLowStock(*p);
}

// Con su propio código: al escanearla se sabe de qué lote es la pieza. La fecha va primero: un nombre largo se corta por el final.
static void printLotLabels(const ProductLot &lot, QWidget *parent) {
    auto p = ProductRepository::findById(lot.productId);
    if (!p) return;
    p->title = QObject::tr("expiry_label_title").arg(lot.expires.toString("dd/MM/yyyy"), p->title);
    p->barcode = LotRepository::labelCode(lot.id);
    showLabelDialog({*p}, StoreConfigRepository::load().storeName, parent, {lot.byWeight ? 1 : int(lot.quantity)});
}

void showExpirations(QWidget *parent) {
    if (!Authorization::request(parent, Perm::Productos, QObject::tr("expiry_title"))) return;
    QDialog dlg(parent);
    dlg.setWindowTitle(QObject::tr("expiry_title"));
    auto *layout = new QVBoxLayout(&dlg);
    auto *all = new QCheckBox(QObject::tr("expiry_show_all"));
    all->setCursor(Qt::PointingHandCursor);
    layout->addWidget(all);
    auto *table = new QTableWidget(0, 5);
    table->setHorizontalHeaderLabels({QObject::tr("common_product"), QObject::tr("expiry_lot"), QObject::tr("expiry_date"), QObject::tr("expiry_status"),
                                      QObject::tr("expiry_left")});
    table->setAccessibleName(dlg.windowTitle());
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->verticalHeader()->hide();
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    layout->addWidget(table, 1);
    auto *empty = new QLabel(QObject::tr("expiry_nothing"));
    empty->setWordWrap(true);
    layout->addWidget(empty);
    layout->addWidget(Theme::help(QObject::tr("expiry_brief"), QObject::tr("expiry_help")));
    auto *row = new QHBoxLayout();
    auto *discard = new QPushButton(Theme::icon("package"), QObject::tr("expiry_discard"));
    auto *edit = new QPushButton(QObject::tr("expiry_edit"));
    auto *labels = new QPushButton(Theme::icon("tag"), QObject::tr("expiry_labels"));
    labels->setToolTip(QObject::tr("expiry_labels_hint"));
    auto *close = new QPushButton(QObject::tr("sell_close"));
    for (QPushButton *b : {discard, edit, labels, close}) b->setAutoDefault(false);
    row->addWidget(discard);
    row->addWidget(edit);
    row->addWidget(labels);
    row->addStretch();
    row->addWidget(close);
    layout->addLayout(row);

    QVector<ProductLot> lots, shown;
    const auto updateButtons = [&] {
        const int r = table->selectedItems().isEmpty() ? -1 : table->currentRow();
        edit->setEnabled(r >= 0 && r < shown.size());
        discard->setEnabled(edit->isEnabled() && shown[r].id > 0);
        labels->setEnabled(discard->isEnabled());
    };
    const auto refresh = [&] {
        const QDate today = QDate::currentDate();
        lots = shown = LotRepository::all();
        // Sin fecha también sale: es lo que falta por revisar.
        if (!all->isChecked()) shown.removeIf([&](const ProductLot &l) { return l.expires.isValid() && today.daysTo(l.expires) > l.warnDays; });
        table->clearSelection();
        table->setRowCount(shown.size());
        for (int i = 0; i < shown.size(); ++i) {
            const ProductLot &l = shown[i];
            const QStringList cells{l.productTitle, l.code, l.expires.toString("dd/MM/yyyy"), expiryText(l, today), Product::quantityText(l.quantity, l.byWeight)};
            for (int c = 0; c < cells.size(); ++c) {
                auto *item = new QTableWidgetItem(cells[c]);
                if (c == 4) item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
                if (c == 3 && l.expires.isValid() && l.expires < today) item->setForeground(Theme::color("danger"));
                table->setItem(i, c, item);
            }
        }
        empty->setVisible(shown.isEmpty());
        updateButtons();
    };
    const auto editSelected = [&] {
        if (!edit->isEnabled()) return;
        const ProductLot lot = shown[table->currentRow()];
        double undated = 0;
        for (const ProductLot &l : std::as_const(lots)) if (l.productId == lot.productId && l.id < 0) undated = l.quantity;
        editLot(lot, undated, &dlg);
        refresh();
    };
    QObject::connect(all, &QCheckBox::toggled, &dlg, refresh);
    QObject::connect(table, &QTableWidget::itemSelectionChanged, &dlg, updateButtons);
    QObject::connect(table, &QTableWidget::cellDoubleClicked, &dlg, editSelected);
    QObject::connect(edit, &QPushButton::clicked, &dlg, editSelected);
    QObject::connect(discard, &QPushButton::clicked, &dlg, [&] { discardLot(shown[table->currentRow()], &dlg); refresh(); });
    QObject::connect(labels, &QPushButton::clicked, &dlg, [&] { printLotLabels(shown[table->currentRow()], &dlg); });
    QObject::connect(close, &QPushButton::clicked, &dlg, &QDialog::accept);
    refresh();
    dlg.resize(qMin(820, parent->window()->width() - 40), qMin(560, parent->window()->height() - 40));
    dlg.exec();
}

void checkExpirations() {
    static QDate telegramDay; // en este arranque; entre cajas lo decide claimNotice
    const QDate today = QDate::currentDate();
    const QString key = "expiry/shown", day = today.toString(Qt::ISODate);
    const bool seen = QSettings().value(key).toString() == day;
    if (seen && telegramDay == today) return;
    DatabaseManager::instance().db(); // detecta si se cayó la central
    if (DatabaseManager::instance().isOffline()) return;
    const QVector<ProductLot> lots = LotRepository::expiring(today);
    QStringList lines;
    for (const ProductLot &l : lots)
        lines << QString("• %1%2: %3 (%4)").arg(l.productTitle, l.code.isEmpty() ? QString() : " [" + l.code + "]", Product::quantityText(l.quantity, l.byWeight),
                                               expiryText(l, today));
    if (telegramDay != today) {
        telegramDay = today;
        if (!lots.isEmpty() && LotRepository::claimNotice(today))
            TelegramService::notify("inventario", QObject::tr("expiry_telegram").arg(lines.join('\n').left(3000))); // Telegram: 4096 letras
    }
    // Con otra ventana abierta (un cobro) no interrumpe: queda para la siguiente revisión.
    QWidget *window = QApplication::activeWindow();
    if (seen || lots.isEmpty() || !window || QApplication::activeModalWidget() || !SessionManager::instance().currentUser().has(Perm::Productos)) return;
    QSettings().setValue(key, day);
    QMessageBox box(QMessageBox::Warning, QObject::tr("expiry_title"),
                    QObject::tr("expiry_notice").arg(lines.mid(0, 10).join('\n') + (lines.size() > 10 ? "\n…" : "")), QMessageBox::Ok, window);
    box.setTextFormat(Qt::PlainText);
    QPushButton *view = box.addButton(QObject::tr("expiry_view"), QMessageBox::ActionRole);
    box.setEscapeButton(QMessageBox::Ok);
    box.exec();
    if (box.clickedButton() == view) showExpirations(window);
}
