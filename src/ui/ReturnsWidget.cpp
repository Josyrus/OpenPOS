#include "include/Theme.h"
#include "include/Authorization.h"
#include "include/ReturnsWidget.h"
#include "include/SaleSearchDialog.h"
#include "../database/include/ProductRepository.h"
#include "../database/include/PromotionRepository.h"
#include "../services/include/TicketPrinter.h"
#include "../database/include/SaleRepository.h"
#include "../database/include/StoreConfigRepository.h"
#include "../services/include/SessionManager.h"
#include "../services/include/TelegramService.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QDoubleSpinBox>
#include <QComboBox>
#include <QPushButton>
#include <QButtonGroup>
#include <QTableWidget>
#include <QHeaderView>
#include <QMessageBox>
#include <QLabel>
#include <QFrame>
#include <QShortcut>
#include <QHash>

static QLabel *fieldLabel(const QString &text) {
    auto *l = new QLabel(text);
    l->setObjectName("hint");
    return l;
}

// Píldoras excluyentes (como las categorías de Ventas): la marcada, en el color del tema.
static QHBoxLayout *chips(QButtonGroup *group, const QList<QPair<QString, int>> &items, bool stretch) {
    auto *row = new QHBoxLayout();
    row->setSpacing(6);
    for (const auto &[text, id] : items) {
        auto *b = new QPushButton(text);
        b->setObjectName("chip");
        b->setCheckable(true);
        b->setCursor(Qt::PointingHandCursor);
        group->addButton(b, id);
        row->addWidget(b, stretch ? 1 : 0);
    }
    if (!stretch) row->addStretch();
    group->setExclusive(true);
    return row;
}

static QFrame *kpiCard(const QString &title, QLabel **value, const QString &icon) {
    auto *frame = new QFrame();
    frame->setObjectName("card");
    auto *v = new QVBoxLayout(frame);
    v->setContentsMargins(16, 12, 16, 12);
    auto *top = new QHBoxLayout();
    top->addWidget(fieldLabel(title));
    top->addStretch();
    auto *i = new QLabel();
    i->setPixmap(Theme::icon(icon).pixmap(20, 20));
    top->addWidget(i);
    v->addLayout(top);
    *value = new QLabel("0");
    (*value)->setObjectName("kpi");
    v->addWidget(*value);
    return frame;
}

// La base guarda gramos en lo que se vende por peso: se muestra en kg.
static QString qtyText(double quantity, bool byWeight) {
    return byWeight ? QObject::tr("%1 kg").arg(quantity / 1000, 0, 'f', 3) : QObject::tr("%1 pzas").arg(quantity, 0, 'g', 6);
}

ReturnsWidget::ReturnsWidget(QWidget *parent) : QWidget(parent) {
    auto *outer = new QHBoxLayout(this);
    outer->setSpacing(14);

    // ---------- Registrar ----------
    auto *form = new QFrame();
    form->setObjectName("card");
    form->setFixedWidth(460);
    auto *f = new QVBoxLayout(form);
    f->setContentsMargins(16, 14, 16, 14);
    f->setSpacing(6);
    auto *title = new QLabel(QObject::tr("Registrar devolución"));
    title->setObjectName("cardTitle");
    f->addWidget(title);

    f->addWidget(fieldLabel(QObject::tr("No. de venta")));
    auto *saleRow = new QHBoxLayout();
    m_saleIdEdit = new QLineEdit();
    m_saleIdEdit->setPlaceholderText(QObject::tr("Número del ticket original"));
    m_saleIdEdit->setAccessibleName(QObject::tr("Número de venta"));
    auto *searchBtn = new QPushButton(Theme::icon("search"), QObject::tr("Buscar"));
    searchBtn->setCursor(Qt::PointingHandCursor);
    searchBtn->setToolTip(QObject::tr("Muestra los productos de ese ticket (o Enter)"));
    auto *listBtn = new QPushButton(Theme::icon("file-text"), QObject::tr("Ventas…"));
    listBtn->setCursor(Qt::PointingHandCursor);
    listBtn->setToolTip(QObject::tr("Buscar el ticket entre las ventas"));
    saleRow->addWidget(m_saleIdEdit, 1);
    saleRow->addWidget(searchBtn);
    saleRow->addWidget(listBtn);
    f->addLayout(saleRow);
    m_saleInfo = fieldLabel(QString());
    m_saleInfo->setWordWrap(true);
    f->addWidget(m_saleInfo);

    // Los productos de la venta: se marcan los que se devuelven, con cuánto. Escanear uno lo marca.
    f->addWidget(fieldLabel(QObject::tr("Productos a devolver")));
    m_barcodeEdit = new QLineEdit();
    m_barcodeEdit->setPlaceholderText(QObject::tr("Escanea un producto para marcarlo…"));
    m_barcodeEdit->setAccessibleName(QObject::tr("Código de barras del producto devuelto"));
    f->addWidget(m_barcodeEdit);
    m_itemsTable = new QTableWidget(0, 4);
    m_itemsTable->setHorizontalHeaderLabels({QObject::tr("Producto"), QObject::tr("Vendido"), QObject::tr("Disponible"), QObject::tr("A devolver")});
    m_itemsTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_itemsTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_itemsTable->verticalHeader()->hide();
    m_itemsTable->verticalHeader()->setDefaultSectionSize(38); // cabe el campo de cantidad
    m_itemsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_itemsTable->setSelectionMode(QAbstractItemView::NoSelection);
    m_itemsTable->setMinimumHeight(120);
    m_itemsTable->setObjectName("checkTable");
    m_itemsTable->setAccessibleName(QObject::tr("Productos de la venta"));
    f->addWidget(m_itemsTable, 1);

    // Por falla siempre (plazo de ley o garantía); sin falla, solo si el dueño puso una política en Configuración.
    f->addWidget(fieldLabel(QObject::tr("Tipo de devolución")));
    m_typeGroup = new QButtonGroup(this);
    f->addLayout(chips(m_typeGroup, {{QObject::tr("Falla del producto"), 1}, {QObject::tr("Política de la tienda"), 0}}, true));
    const int policyDays = StoreConfigRepository::load().returnDays;
    m_typeGroup->button(1)->setToolTip(QObject::tr("Falla del producto (hasta %1 días naturales, o los de su garantía)").arg(StoreConfig::DefectReturnDays));
    m_typeGroup->button(0)->setEnabled(policyDays > 0);
    m_typeGroup->button(0)->setToolTip(policyDays > 0 ? QObject::tr("Política de la tienda, sin falla (hasta %1 días naturales)").arg(policyDays)
                                                      : QObject::tr("La tienda no ofrece devoluciones sin falla (Configuración → Política de devoluciones)"));

    f->addWidget(fieldLabel(QObject::tr("Destino del producto")));
    m_destGroup = new QButtonGroup(this);
    f->addLayout(chips(m_destGroup, {{QObject::tr("Reingresar a stock"), 1}, {QObject::tr("Merma / Dañado"), 0}}, true));

    f->addWidget(fieldLabel(QObject::tr("Método de reembolso")));
    m_methodCombo = new QComboBox();
    m_methodCombo->setCursor(Qt::PointingHandCursor);
    m_methodCombo->setAccessibleName(QObject::tr("Método de reembolso"));
    m_methodCombo->addItem(QObject::tr("Efectivo (sale de la caja)"), "efectivo");
    m_methodCombo->addItem(QObject::tr("Tarjeta"), "tarjeta");
    m_methodCombo->addItem(QObject::tr("Transferencia"), "transferencia");
    m_methodCombo->addItem(QObject::tr("Vales"), "vales");
    // Vale de despensa de la tienda por lo devuelto: solo a quien tiene el permiso (con candado, pide autorización).
    if (SessionManager::instance().currentUser().has(Perm::ValesDevolucion))
        m_methodCombo->addItem(QObject::tr("Vale de despensa de la tienda (se imprime)"), "vale");
    f->addWidget(m_methodCombo);

    f->addWidget(fieldLabel(QObject::tr("Motivo de la devolución")));
    m_reasonGroup = new QButtonGroup(this);
    f->addLayout(chips(m_reasonGroup, {{QObject::tr("Caducado"), 0}, {QObject::tr("Dañado"), 1}, {QObject::tr("Error de cobro"), 2}, {QObject::tr("Otro"), 3}}, false));
    for (QAbstractButton *b : m_reasonGroup->buttons()) b->setStyleSheet("padding: 6px 12px;"); // caben los cuatro en una fila
    m_reasonEdit = new QLineEdit();
    m_reasonEdit->setPlaceholderText(QObject::tr("Motivo o comentarios adicionales…"));
    m_reasonEdit->setAccessibleName(QObject::tr("Motivo de la devolución"));
    m_reasonEdit->setMaxLength(500);
    f->addWidget(m_reasonEdit);

    auto *amountRow = new QHBoxLayout();
    amountRow->addWidget(new QLabel(QObject::tr("Monto a devolver:")));
    amountRow->addStretch();
    m_amountLabel = new QLabel();
    m_amountLabel->setObjectName("total");
    amountRow->addWidget(m_amountLabel);
    f->addLayout(amountRow);
    m_amountError = new QLabel();
    m_amountError->setObjectName("error");
    m_amountError->setWordWrap(true);
    f->addWidget(m_amountError);
    auto *buttons = new QHBoxLayout();
    auto *clearBtn = new QPushButton(QObject::tr("Limpiar (Esc)"));
    clearBtn->setCursor(Qt::PointingHandCursor);
    Theme::makeDanger(clearBtn); // el rojo de borrar de toda la app
    auto *registerBtn = new QPushButton(Theme::icon("receipt-refund-w"), QObject::tr("Registrar devolución (Ctrl+Enter)"));
    registerBtn->setObjectName("primary");
    registerBtn->setCursor(Qt::PointingHandCursor);
    buttons->addWidget(clearBtn);
    buttons->addWidget(registerBtn, 1);
    f->addLayout(buttons);
    outer->addWidget(form);

    // ---------- Resumen e historial ----------
    auto *right = new QVBoxLayout();
    right->setSpacing(14);
    auto *kpis = new QHBoxLayout();
    kpis->addWidget(kpiCard(QObject::tr("Devoluciones hoy"), &m_todayCount, "receipt-refund"), 1);
    kpis->addWidget(kpiCard(QObject::tr("Monto devuelto hoy"), &m_todayAmount, "cash-register"), 1);
    kpis->addWidget(kpiCard(QObject::tr("Pendientes de notificar"), &m_pendingCount, "send"), 1);
    right->addLayout(kpis);

    auto *history = new QFrame();
    history->setObjectName("card");
    auto *h = new QVBoxLayout(history);
    h->setContentsMargins(16, 14, 16, 14);
    auto *historyTitle = new QLabel(QObject::tr("Historial de devoluciones"));
    historyTitle->setObjectName("cardTitle");
    h->addWidget(historyTitle);
    auto *filters = new QHBoxLayout();
    m_searchEdit = new QLineEdit();
    m_searchEdit->setPlaceholderText(QObject::tr("Buscar producto, ticket, vendedor o motivo…"));
    m_searchEdit->addAction(Theme::icon("search"), QLineEdit::LeadingPosition);
    m_searchEdit->setClearButtonEnabled(true);
    m_searchEdit->setAccessibleName(QObject::tr("Buscar en el historial"));
    m_filterCombo = new QComboBox();
    m_filterCombo->setCursor(Qt::PointingHandCursor);
    m_filterCombo->setAccessibleName(QObject::tr("Filtrar por destino"));
    m_filterCombo->addItems({QObject::tr("Todas"), QObject::tr("Reingresadas a stock"), QObject::tr("Merma"), QObject::tr("Pendientes de notificar")});
    m_rangeCombo = new QComboBox();
    m_rangeCombo->setCursor(Qt::PointingHandCursor);
    m_rangeCombo->setAccessibleName(QObject::tr("Periodo"));
    m_rangeCombo->addItem(QObject::tr("Hoy"), 0);
    m_rangeCombo->addItem(QObject::tr("Últimos 7 días"), 6);
    m_rangeCombo->addItem(QObject::tr("Últimos 30 días"), 29);
    m_rangeCombo->addItem(QObject::tr("Todo"), -1);
    m_rangeCombo->setCurrentIndex(2);
    filters->addWidget(m_searchEdit, 1);
    filters->addWidget(m_filterCombo);
    filters->addWidget(m_rangeCombo);
    h->addLayout(filters);
    m_historyTable = new QTableWidget(0, 7);
    m_historyTable->setHorizontalHeaderLabels({QObject::tr("Fecha"), QObject::tr("Producto / Ticket"), QObject::tr("Cant."), QObject::tr("Vendedor"),
                                               QObject::tr("Monto"), QObject::tr("Destino"), QObject::tr("Notificado")});
    m_historyTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_historyTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_historyTable->verticalHeader()->hide();
    m_historyTable->verticalHeader()->setDefaultSectionSize(38); // cabe el botón Reenviar
    m_historyTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_historyTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    h->addWidget(m_historyTable, 1);
    right->addWidget(history, 1);
    outer->addLayout(right, 1);

    // ---------- Comportamiento ----------
    connect(searchBtn, &QPushButton::clicked, this, [this] { searchSale(); });
    connect(m_saleIdEdit, &QLineEdit::returnPressed, this, [this] { searchSale(); });
    connect(listBtn, &QPushButton::clicked, this, &ReturnsWidget::openSaleSearch);
    connect(m_barcodeEdit, &QLineEdit::returnPressed, this, &ReturnsWidget::scanProduct);
    connect(m_itemsTable, &QTableWidget::itemChanged, this, [this](QTableWidgetItem *item) {
        if (item->column() != 0 || item->row() >= m_lines.size()) return;
        m_lines[item->row()].spin->setEnabled(item->checkState() == Qt::Checked);
        updateAmount();
    });
    connect(m_typeGroup, &QButtonGroup::idClicked, this, &ReturnsWidget::updateAmount);
    // El destino decide los motivos: lo que vuelve a stock está bien (error de cobro u otro); la merma es lo que
    // no se puede vender (caducado, dañado u otro). Los que no aplican no se muestran.
    connect(m_destGroup, &QButtonGroup::idClicked, this, &ReturnsWidget::syncReasons);
    connect(m_reasonGroup, &QButtonGroup::idClicked, m_reasonEdit, qOverload<>(&QWidget::setFocus));
    connect(clearBtn, &QPushButton::clicked, this, &ReturnsWidget::clearForm);
    connect(registerBtn, &QPushButton::clicked, this, &ReturnsWidget::registerReturn);
    for (const QKeySequence &key : {QKeySequence("Ctrl+Return"), QKeySequence("Ctrl+Enter")})
        connect(new QShortcut(key, this, nullptr, nullptr, Qt::WidgetWithChildrenShortcut), &QShortcut::activated, this, &ReturnsWidget::registerReturn);
    connect(new QShortcut(QKeySequence(Qt::Key_Escape), form, nullptr, nullptr, Qt::WidgetWithChildrenShortcut),
            &QShortcut::activated, this, &ReturnsWidget::clearForm);
    connect(m_searchEdit, &QLineEdit::textChanged, this, &ReturnsWidget::refreshHistory);
    connect(m_filterCombo, &QComboBox::currentIndexChanged, this, &ReturnsWidget::refreshHistory);
    connect(m_rangeCombo, &QComboBox::currentIndexChanged, this, &ReturnsWidget::refreshHistory);
    connect(&TelegramService::instance(), &TelegramService::returnNotified, this, &ReturnsWidget::refreshHistory); // Telegram contesta después

    clearForm();
}

void ReturnsWidget::openSaleSearch() {
    SaleSearchDialog dlg(this);
    if (dlg.exec() != QDialog::Accepted) return;
    m_saleIdEdit->setText(QString::number(dlg.saleId()));
    searchSale(dlg.productIds());
}

void ReturnsWidget::searchSale(const QSet<int> &checked) {
    m_sale = SaleRepository::findSale(m_saleIdEdit->text().remove('#').trimmed().toInt());
    m_lines.clear();
    m_itemsTable->setRowCount(0);
    m_saleInfo->show();
    if (!m_sale) {
        m_saleInfo->setText(QObject::tr("✘ No existe esa venta"));
        m_saleInfo->setStyleSheet(QString("color: %1; font-weight: bold;").arg(Theme::color("danger").name()));
        m_saleIdEdit->selectAll();
        return updateAmount();
    }
    m_saleInfo->setStyleSheet(QString());
    m_saleInfo->setText(QObject::tr("✔ Venta #%1 del %2 (hace %3 días) · %4")
                            .arg(m_sale->id).arg(m_sale->timestamp.toString("dd/MM/yyyy HH:mm"))
                            .arg(m_sale->timestamp.date().daysTo(QDate::currentDate())).arg(m_sale->sellerName));
    // Se propone reembolsar como pagó; lo mixto, en efectivo.
    m_methodCombo->setCurrentIndex(qMax(0, m_methodCombo->findData(m_sale->paymentMethod)));

    // Un renglón por producto (si se cobró en varios renglones, sumados); "Varios" sin producto no se devuelve.
    for (const SaleItem &it : m_sale->items) {
        if (it.productId <= 0) continue;
        auto line = std::find_if(m_lines.begin(), m_lines.end(), [&](const Line &l) { return l.productId == it.productId; });
        if (line == m_lines.end()) {
            const auto product = ProductRepository::findById(it.productId);
            m_lines.append({it.productId, it.title, 0, 0, product && product->soldByWeight});
            line = m_lines.end() - 1;
        }
        line->sold += it.quantity;
    }
    const QHash<int, double> returned = SaleRepository::returnedQuantities(m_sale->id);
    const QSignalBlocker block(m_itemsTable); // itemChanged mientras se llena
    m_itemsTable->setRowCount(m_lines.size());
    for (int r = 0; r < m_lines.size(); ++r) {
        Line &l = m_lines[r];
        l.available = qMax(0.0, l.sold - returned.value(l.productId));
        auto *title = new QTableWidgetItem(l.title);
        title->setFlags(Qt::ItemIsEnabled | (l.available > 1e-6 ? Qt::ItemIsUserCheckable : Qt::NoItemFlags));
        title->setCheckState(l.available > 1e-6 && checked.contains(l.productId) ? Qt::Checked : Qt::Unchecked);
        if (l.available <= 1e-6) title->setToolTip(QObject::tr("Ya se devolvió todo"));
        m_itemsTable->setItem(r, 0, title);
        m_itemsTable->setItem(r, 1, new QTableWidgetItem(qtyText(l.sold, l.byWeight)));
        m_itemsTable->setItem(r, 2, new QTableWidgetItem(qtyText(l.available, l.byWeight)));
        // Por peso se captura en kg (la base guarda gramos); de entrada, todo lo que queda.
        l.spin = new QDoubleSpinBox();
        l.spin->setDecimals(l.byWeight ? 3 : 0);
        l.spin->setRange(l.byWeight ? 0.001 : 1, qMax(l.byWeight ? 0.001 : 1.0, l.byWeight ? l.available / 1000 : l.available));
        l.spin->setSingleStep(l.byWeight ? 0.1 : 1);
        l.spin->setValue(l.byWeight ? l.available / 1000 : 1);
        l.spin->setSuffix(l.byWeight ? QObject::tr(" kg") : QString());
        l.spin->setEnabled(title->checkState() == Qt::Checked);
        l.spin->setAccessibleName(QObject::tr("Cantidad a devolver de %1").arg(l.title));
        connect(l.spin, &QDoubleSpinBox::valueChanged, this, &ReturnsWidget::updateAmount);
        m_itemsTable->setCellWidget(r, 3, l.spin);
    }
    updateAmount();
    m_barcodeEdit->setFocus();
}

void ReturnsWidget::scanProduct() {
    const QString code = m_barcodeEdit->text().trimmed();
    m_barcodeEdit->clear();
    if (code.isEmpty()) return;
    const auto product = ProductRepository::findByBarcode(code);
    for (int r = 0; product && r < m_lines.size(); ++r) {
        Line &l = m_lines[r];
        if (l.productId != product->id) continue;
        if (l.available <= 1e-6) {
            m_amountError->setText(QObject::tr("De %1 ya se devolvió todo.").arg(l.title));
            return m_amountError->show();
        }
        QTableWidgetItem *item = m_itemsTable->item(r, 0);
        if (item->checkState() == Qt::Checked && !l.byWeight) l.spin->stepUp(); // otra pieza del mismo
        else item->setCheckState(Qt::Checked);
        return;
    }
    m_amountError->setText(!m_sale ? QObject::tr("Busca primero la venta del ticket original.")
                           : product ? QObject::tr("%1 no está en la venta #%2.").arg(product->title).arg(m_sale->id)
                                     : QObject::tr("✘ No existe un producto con ese código"));
    m_amountError->show();
}

bool ReturnsWidget::plan(QVector<ReturnRecord> *returns, QVector<QVector<ReturnRecord>> *rows, QString *error) const {
    const User &me = SessionManager::instance().currentUser();
    const QString chip = m_reasonGroup->checkedButton() ? m_reasonGroup->checkedButton()->text() : QString();
    const QString note = m_reasonEdit->text().trimmed();
    QSet<int> covered; // ya entran por la promoción de uno anterior
    for (int r = 0; r < m_lines.size(); ++r) {
        const Line &l = m_lines[r];
        if (m_itemsTable->item(r, 0)->checkState() != Qt::Checked || covered.contains(l.productId)) continue;
        ReturnRecord ret;
        ret.saleId = m_sale->id;
        ret.productId = l.productId;
        ret.productTitle = l.title;
        ret.quantity = l.byWeight ? l.spin->value() * 1000 : l.spin->value();
        ret.reason = chip.isEmpty() ? note : note.isEmpty() ? chip : chip + " — " + note;
        ret.defect = m_typeGroup->checkedId() != 0;
        ret.restock = m_destGroup->checkedId() != 0;
        ret.refundMethod = m_methodCombo->currentData().toString();
        ret.userId = me.id;
        ret.sellerName = me.fullName;
        ret.timestamp = QDateTime::currentDateTime();
        QVector<ReturnRecord> planned;
        if (!SaleRepository::previewReturn(ret, &planned, error)) return false;
        for (const ReturnRecord &p : planned) covered.insert(p.productId);
        returns->append(ret);
        rows->append(planned);
    }
    return true;
}

void ReturnsWidget::updateAmount() {
    QVector<ReturnRecord> returns;
    QVector<QVector<ReturnRecord>> rows;
    QString error;
    const bool ok = m_sale && plan(&returns, &rows, &error);
    double refund = 0;
    for (const auto &planned : rows)
        for (const ReturnRecord &r : planned) refund += r.refund;
    m_amountLabel->setText(QString("$%1").arg(ok ? refund : 0, 0, 'f', 2));
    m_amountError->setText(error);
    m_amountError->setVisible(!error.isEmpty());
}

void ReturnsWidget::registerReturn() {
    if (!m_sale) return void(QMessageBox::warning(this, QObject::tr("Falta información"), QObject::tr("Busca primero la venta del ticket original.")));
    QVector<ReturnRecord> returns;
    QVector<QVector<ReturnRecord>> rows;
    QString error;
    if (!plan(&returns, &rows, &error))
        return void(QMessageBox::warning(this, QObject::tr("Devolución"), QObject::tr("No se registró la devolución: %1").arg(error)));
    if (returns.isEmpty())
        return void(QMessageBox::warning(this, QObject::tr("Falta información"), QObject::tr("Marca los productos que se devuelven.")));
    if (!m_reasonGroup->checkedButton() && m_reasonEdit->text().trimmed().isEmpty())
        return void(QMessageBox::warning(this, QObject::tr("Falta información"), QObject::tr("Indica el motivo de la devolución.")));
    // NxM de categoría: entran productos que no se marcaron; que el cajero los tenga en la mano antes de registrar.
    QStringList extra;
    for (int i = 0; i < returns.size(); ++i)
        for (const ReturnRecord &r : rows[i])
            if (r.productId != returns[i].productId) extra << QString("• %1 ×%2").arg(r.productTitle).arg(r.quantity, 0, 'g', 6);
    if (!extra.isEmpty()
        && QMessageBox::question(this, QObject::tr("Promoción completa"),
                                 QObject::tr("Hay productos que entraron en una promoción y se devuelve completa. Recibe también:\n\n%1\n\n¿Lo tienes todo?")
                                     .arg(extra.join("\n"))) != QMessageBox::Yes)
        return;
    if (!Authorization::request(this, Perm::Devoluciones, QObject::tr("Registrar una devolución"))) return;
    const bool voucher = m_methodCombo->currentData().toString() == "vale";
    if (voucher && !Authorization::request(this, Perm::ValesDevolucion, QObject::tr("Reembolsar con vale de despensa"))) return;
    // Con vale: uno solo por todo lo que sí se registró, en pesos y sobre cualquier producto (es dinero del cliente).
    const auto issueVoucher = [this, voucher](double amount) -> QString {
        if (!voucher || amount <= 0) return QString();
        const QVector<Voucher> v = PromotionRepository::createVouchers(1, false, amount, true);
        if (v.isEmpty()) return QObject::tr("\n\n✘ No se pudo generar el vale: reembolsa $%1 de otra forma.").arg(amount, 0, 'f', 2);
        TicketPrinter::printVouchers(v, StoreConfigRepository::load(), this);
        return QObject::tr("\n\nVale de despensa %1 por $%2.").arg(v.first().code).arg(amount, 0, 'f', 2);
    };

    // Cada producto en su transacción: si uno falla, los anteriores ya quedaron y se dice cuáles.
    double refund = 0;
    QStringList done;
    for (ReturnRecord &ret : returns) {
        QVector<ReturnRecord> saved;
        if (!SaleRepository::createReturn(ret, &error, &saved)) {
            QMessageBox::warning(this, QObject::tr("Devolución"),
                                 (done.isEmpty() ? QString() : QObject::tr("Se registró: %1. Reembolsa $%2.\n\n").arg(done.join(", ")).arg(refund, 0, 'f', 2))
                                     + QObject::tr("No se registró %1: %2").arg(ret.productTitle, error) + issueVoucher(refund));
            searchSale();
            return refreshHistory();
        }
        for (const ReturnRecord &r : saved) {
            TelegramService::notifyReturn(r); // si el admin lo pidió, por Telegram; siempre queda en su log
            refund += r.refund;
            done << r.productTitle;
        }
    }
    QMessageBox::information(this, QObject::tr("Listo"), QObject::tr("Devolución registrada.\n\nReembolsa al cliente: $%1 (%2).")
                                                             .arg(refund, 0, 'f', 2).arg(m_methodCombo->currentText()) + issueVoucher(refund));
    clearForm();
    refreshHistory();
}

void ReturnsWidget::clearForm() {
    m_sale.reset();
    m_lines.clear();
    m_itemsTable->setRowCount(0);
    m_saleIdEdit->clear();
    m_saleInfo->hide();
    m_barcodeEdit->clear();
    m_typeGroup->button(1)->setChecked(true);
    m_destGroup->button(1)->setChecked(true);
    m_methodCombo->setCurrentIndex(0);
    if (QAbstractButton *b = m_reasonGroup->checkedButton()) { // excluyente no deja desmarcar: se apaga un momento
        m_reasonGroup->setExclusive(false);
        b->setChecked(false);
        m_reasonGroup->setExclusive(true);
    }
    m_reasonEdit->clear();
    syncReasons();
    updateAmount();
    m_saleIdEdit->setFocus();
}

void ReturnsWidget::syncReasons() {
    const bool restock = m_destGroup->checkedId() != 0;
    m_reasonGroup->button(0)->setVisible(!restock); // caducado
    m_reasonGroup->button(1)->setVisible(!restock); // dañado
    m_reasonGroup->button(2)->setVisible(restock);  // error de cobro
    if (QAbstractButton *b = m_reasonGroup->checkedButton(); b && b->isHidden()) { // excluyente no deja desmarcar: se apaga un momento
        m_reasonGroup->setExclusive(false);
        b->setChecked(false);
        m_reasonGroup->setExclusive(true);
    }
}

void ReturnsWidget::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    refreshHistory(); // también las registradas desde el teléfono o en otra caja
    m_saleIdEdit->setFocus();
}

void ReturnsWidget::refreshHistory() {
    const QVector<ReturnRecord> all = SaleRepository::allReturns();
    QHash<int, bool> byWeight;
    for (const Product &p : ProductRepository::all(false)) byWeight.insert(p.id, p.soldByWeight);

    const QDate today = QDate::currentDate();
    int todayCount = 0, pending = 0;
    double todayAmount = 0;
    for (const ReturnRecord &r : all) {
        if (r.timestamp.date() == today) ++todayCount, todayAmount += r.refund;
        if (!r.adminNotified) ++pending;
    }
    m_todayCount->setText(QString::number(todayCount));
    m_todayAmount->setText(QString("$%1").arg(todayAmount, 0, 'f', 2));
    m_pendingCount->setText(QString::number(pending));
    m_pendingCount->setStyleSheet(pending ? QString("color: %1;").arg(Theme::color("warning").name()) : QString());

    const int range = m_rangeCombo->currentData().toInt(); // días hacia atrás; -1 = todo
    const QString search = m_searchEdit->text().trimmed().remove('#');
    const int filter = m_filterCombo->currentIndex();     // 0 todas, 1 stock, 2 merma, 3 pendientes
    QVector<ReturnRecord> shown;
    for (const ReturnRecord &r : all) {
        if (range >= 0 && r.timestamp.date().daysTo(today) > range) continue;
        if ((filter == 1 && !r.restock) || (filter == 2 && r.restock) || (filter == 3 && r.adminNotified)) continue;
        if (!search.isEmpty() && QString::number(r.saleId) != search && !r.productTitle.contains(search, Qt::CaseInsensitive)
            && !r.sellerName.contains(search, Qt::CaseInsensitive) && !r.reason.contains(search, Qt::CaseInsensitive))
            continue;
        shown << r;
    }

    m_historyTable->setRowCount(0); // quita también los botones Reenviar
    m_historyTable->setRowCount(shown.size());
    for (int i = 0; i < shown.size(); ++i) {
        const ReturnRecord &r = shown[i];
        m_historyTable->setItem(i, 0, new QTableWidgetItem(r.timestamp.toString("dd/MM/yyyy HH:mm")));
        auto *product = new QTableWidgetItem(QString("%1 (#%2)").arg(r.productTitle).arg(r.saleId));
        product->setToolTip(r.reason);
        m_historyTable->setItem(i, 1, product);
        m_historyTable->setItem(i, 2, new QTableWidgetItem(qtyText(r.quantity, byWeight.value(r.productId))));
        m_historyTable->setItem(i, 3, new QTableWidgetItem(r.sellerName));
        auto *amount = new QTableWidgetItem(r.refund > 0 ? QString("$%1").arg(r.refund, 0, 'f', 2) : QString("—")); // las de antes no lo guardaban
        amount->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_historyTable->setItem(i, 4, amount);
        auto *dest = new QTableWidgetItem(r.restock ? QObject::tr("Stock") : QObject::tr("Merma"));
        dest->setForeground(Theme::color(r.restock ? "accent-text" : "danger"));
        m_historyTable->setItem(i, 5, dest);
        if (r.adminNotified) {
            m_historyTable->setItem(i, 6, new QTableWidgetItem(QObject::tr("✓ Sí")));
            continue;
        }
        auto *cell = new QWidget();
        auto *row = new QHBoxLayout(cell);
        row->setContentsMargins(4, 2, 4, 2);
        auto *pill = new QLabel(QObject::tr("Pendiente"));
        pill->setStyleSheet(QString("color: %1; font-weight: bold;").arg(Theme::color("warning").name()));
        auto *resend = new QPushButton(QObject::tr("Reenviar"));
        resend->setObjectName("small");
        resend->setCursor(Qt::PointingHandCursor);
        row->addWidget(pill);
        row->addWidget(resend);
        m_historyTable->setCellWidget(i, 6, cell);
        connect(resend, &QPushButton::clicked, this, [this, r] {
            TelegramService::notifyReturn(r);
            QMetaObject::invokeMethod(this, &ReturnsWidget::refreshHistory, Qt::QueuedConnection); // no borrar el botón mientras se pulsa
        });
    }
}
