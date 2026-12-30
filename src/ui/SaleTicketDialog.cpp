#include "include/SaleTicketDialog.h"
#include "include/Theme.h"
#include "../database/include/SaleRepository.h"
#include "../database/include/StoreConfigRepository.h"
#include "../models/Product.h"
#include "../services/include/TicketPrinter.h"
#include "../models/StoredText.h"
#include <QDialog>
#include <QHBoxLayout>
#include <QHash>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QScrollArea>
#include <QTableWidget>
#include <QVBoxLayout>

QScrollArea *ticketPreview(const Sale &sale, const StoreConfig &config, qreal devicePixelRatio) {
    const QImage ticket = TicketPrinter::previewSaleTicket(sale, config);
    QPixmap pixmap = QPixmap::fromImage(ticket.scaledToWidth(qRound(ticket.width() * 0.6 * devicePixelRatio), Qt::SmoothTransformation)); // ~1.3 veces el tamaño real
    pixmap.setDevicePixelRatio(devicePixelRatio);
    auto *paper = new QLabel();
    paper->setPixmap(pixmap);
    auto *scroll = new QScrollArea();
    scroll->setWidget(paper);
    scroll->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    return scroll;
}

static QTableWidget *makeTable(const QStringList &headers, const QString &name, int stretch) {
    auto *t = new QTableWidget(0, headers.size());
    t->setHorizontalHeaderLabels(headers);
    t->setAccessibleName(name);
    t->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    t->horizontalHeader()->setSectionResizeMode(stretch, QHeaderView::Stretch);
    t->verticalHeader()->hide();
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->setSelectionMode(QAbstractItemView::SingleSelection);
    return t;
}

static void addRow(QTableWidget *t, const QStringList &cells, const QList<int> &numeric) {
    const int row = t->rowCount();
    t->insertRow(row);
    for (int c = 0; c < cells.size(); ++c) {
        auto *item = new QTableWidgetItem(cells[c]);
        item->setToolTip(cells[c]); // completo aunque la columna lo recorte
        if (numeric.contains(c)) item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        t->setItem(row, c, item);
    }
}

void showSaleTicket(int saleId, QWidget *parent, int returnId) {
    const auto sale = SaleRepository::findSale(saleId);
    if (!sale)
        return void(QMessageBox::warning(parent, QObject::tr("common_ticket"), QObject::tr("sale_ticket_original_sale_record_not_found")));
    QVector<ReturnRecord> returns = SaleRepository::allReturns();
    returns.removeIf([saleId](const ReturnRecord &r) { return r.saleId != saleId; });

    QDialog dlg(parent);
    dlg.setWindowTitle(QObject::tr("sale_ticket_receipt_sale").arg(saleId));
    auto *layout = new QVBoxLayout(&dlg);
    auto *columns = new QHBoxLayout();
    layout->addLayout(columns, 1);
    auto *ticket = ticketPreview(*sale, StoreConfigRepository::load(), parent->devicePixelRatioF());
    ticket->setAccessibleName(QObject::tr("sale_ticket_original_receipt"));
    ticket->setFixedWidth(ticket->widget()->sizeHint().width() + 30); // el papel y su barra
    columns->addWidget(ticket);
    auto *side = new QVBoxLayout();
    columns->addLayout(side, 1);

    const auto title = [side](const QString &text) {
        auto *l = new QLabel(text);
        l->setObjectName("panelTitle");
        side->addWidget(l);
    };
    const auto money = [](double v) { return QString("$%1").arg(v, 0, 'f', 2); };

    title(QObject::tr("sale_ticket_comparison_original_receipt"));
    auto *compare = makeTable({QObject::tr("common_product"), QObject::tr("common_sold"), QObject::tr("sale_ticket_returned"), QObject::tr("common_paid"),
                               QObject::tr("returns_amount"), QObject::tr("sale_ticket_result")}, QObject::tr("sale_ticket_comparison_original_receipt"), 0);
    double paid = 0, refunded = 0;
    int productId = -1;
    bool cancelled = true; // se devolvió todo
    for (const ReturnRecord &r : std::as_const(returns)) if (r.id == returnId) productId = r.productId;
    for (const TicketLine &l : SaleRepository::compareWithReturns(*sale, returns)) {
        paid += l.paid;
        refunded += l.refunded;
        const bool wrong = l.returned > l.sold + 1e-6;
        cancelled = cancelled && l.returned >= l.sold - 1e-6;
        const QString result = l.sold <= 0            ? QObject::tr("sale_ticket_not_receipt")
                               : wrong                ? QObject::tr("sale_ticket_too_many_returned")
                               : l.returned <= 0      ? QObject::tr("sale_ticket_not_returned")
                               : l.returned >= l.sold - 1e-6 ? QObject::tr("sale_ticket_fully_returned")
                                                      : QObject::tr("sale_ticket_partly_returned");
        addRow(compare, {l.title, Product::quantityText(l.sold, l.byWeight), Product::quantityText(l.returned, l.byWeight), money(l.paid),
                         money(l.refunded), result}, {1, 2, 3, 4});
        const int row = compare->rowCount() - 1;
        if (wrong) compare->item(row, 5)->setForeground(Theme::color("danger"));
        if (returnId > 0 && l.productId == productId) compare->selectRow(row);
    }
    side->addWidget(compare, 3);
    auto *summary = new QLabel(QObject::tr("sale_ticket_paid_refunded_remaining").arg(money(paid), money(refunded), money(paid - refunded)));
    side->addWidget(summary);
    if (cancelled && !returns.isEmpty()) {
        auto *note = new QLabel(QObject::tr("sale_ticket_receipt_canceled_everything_returned"));
        note->setObjectName("error");
        side->addWidget(note);
    }

    if (returns.isEmpty()) {
        auto *none = new QLabel(QObject::tr("sale_ticket_sale_no_returns"));
        none->setObjectName("hint");
        side->addWidget(none);
    } else {
        title(QObject::tr("sale_ticket_returns_sale"));
        auto *list = makeTable({QObject::tr("common_date"), QObject::tr("common_product"), QObject::tr("common_quantity"), QObject::tr("common_refund"), QObject::tr("sale_ticket_stock"),
                                QObject::tr("common_cashier"), QObject::tr("returns_reason")}, QObject::tr("sale_ticket_returns_sale"), 6);
        QHash<int, SaleUnit> byWeight;
        for (const SaleItem &it : sale->items) byWeight[it.productId] = it.byWeight;
        for (const ReturnRecord &r : std::as_const(returns)) {
            addRow(list, {r.timestamp.toString("dd/MM/yyyy HH:mm"), r.productTitle, Product::quantityText(r.quantity, byWeight.value(r.productId)),
                          money(r.refund), r.restock ? QObject::tr("sale_ticket_restocked") : QObject::tr("returns_waste"), r.sellerName, StoredText::showReason(r.reason)}, {2, 3});
            if (r.id == returnId) list->selectRow(list->rowCount() - 1);
        }
        side->addWidget(list, 2);
    }
    auto *close = new QPushButton(QObject::tr("sell_close"));
    close->setDefault(true);
    QObject::connect(close, &QPushButton::clicked, &dlg, &QDialog::accept);
    layout->addWidget(close, 0, Qt::AlignRight);
    dlg.resize(qMin(1150, parent->window()->width() - 40), qMin(680, parent->window()->height() - 40));
    dlg.exec();
}
