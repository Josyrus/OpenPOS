#include "include/SalesWidget.h"
#include "../database/include/ProductRepository.h"
#include "../database/include/SaleRepository.h"
#include "../database/include/CustomerRepository.h"
#include "../database/include/StoreConfigRepository.h"
#include "../services/include/SessionManager.h"
#include "../services/include/TicketPrinter.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QLineEdit>
#include <QTableWidget>
#include <QHeaderView>
#include <QPushButton>
#include <QLabel>
#include <QDoubleSpinBox>
#include <QMessageBox>
#include <QInputDialog>
#include <QListWidget>
#include <QFrame>
#include <QPainter>
#include <utility>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QScopeGuard>
#include <QRegularExpression>
#include <QShortcut>
#include <QJsonObject>
#include <QJsonDocument>
#include <QJsonArray>

SalesWidget::SalesWidget(QWidget *parent) : QWidget(parent) {
    auto *mainLayout = new QHBoxLayout(this);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);

    // ---- Izquierda: búsqueda/escaneo + cuadrícula de productos ----
    auto *left = new QVBoxLayout();
    left->setContentsMargins(16, 16, 16, 16);
    left->setSpacing(12);

    auto *inputRow = new QHBoxLayout();
    m_barcodeEdit = new QLineEdit();
    m_barcodeEdit->setPlaceholderText("Escanea o busca y presiona Enter (1 pieza) · Varias: escribe 3* y escanea · Esc: borrar");
    m_barcodeEdit->setClearButtonEnabled(true);
    m_barcodeEdit->installEventFilter(this); // flechas, Supr y Esc sin soltar el teclado

    inputRow->addWidget(m_barcodeEdit, 1);
    m_pendingLabel = new QLabel();
    m_pendingLabel->setStyleSheet("background: #e8f5e9; color: #2e7d32; font-weight: bold; border-radius: 6px; padding: 6px 10px;");
    m_pendingLabel->hide();
    inputRow->addWidget(m_pendingLabel);
    left->addLayout(inputRow);
    auto *keysHint = new QLabel("↑↓ elegir línea del ticket   ·   F4 cantidad   ·   Supr quitar   ·   F6 descuento   ·   "
                                "F7 cliente   ·   F12 cobrar   ·   3* antes de escanear: 3 piezas   ·   Shift+clic en un producto: elegir cantidad");
    keysHint->setStyleSheet("color: #5b6a62;");
    keysHint->setWordWrap(true);
    left->addWidget(keysHint);

    m_productGrid = new QListWidget();
    m_productGrid->setObjectName("productGrid");
    m_productGrid->setViewMode(QListView::IconMode);
    m_productGrid->setResizeMode(QListView::Adjust);
    m_productGrid->setMovement(QListView::Static);
    m_productGrid->setIconSize(QSize(96, 96));
    m_productGrid->setGridSize(QSize(156, 170));
    m_productGrid->setSpacing(6);
    m_productGrid->setWordWrap(true);
    m_productGrid->setUniformItemSizes(true);
    m_productGrid->setFocusPolicy(Qt::NoFocus); // el foco se queda en el campo del escáner
    left->addWidget(m_productGrid, 1);
    mainLayout->addLayout(left, 1);

    // ---- Derecha: ticket ----
    auto *panel = new QFrame();
    panel->setObjectName("ticketPanel");
    panel->setFixedWidth(400);
    auto *right = new QVBoxLayout(panel);
    right->setContentsMargins(0, 0, 0, 0);
    right->setSpacing(0);

    auto *ticketTitle = new QLabel("Ticket");
    ticketTitle->setObjectName("panelTitle");
    ticketTitle->setContentsMargins(16, 14, 16, 14);
    right->addWidget(ticketTitle);

    m_cartTable = new QTableWidget(0, 5);
    m_cartTable->setHorizontalHeaderLabels({"Producto", "Cant.", "Precio", "Desc.", "Subtotal"});
    m_cartTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_cartTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_cartTable->verticalHeader()->hide();
    m_cartTable->setShowGrid(false);
    m_cartTable->setAlternatingRowColors(true);
    m_cartTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_cartTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_cartTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    right->addWidget(m_cartTable, 1);

    auto *btnRow = new QGridLayout(); // 2 x 2: con el atajo escrito, tres en fila no caben en 400 px
    btnRow->setContentsMargins(16, 10, 16, 6);
    // Cada atajo va escrito en su botón; funcionan solo mientras Ventas está a la vista.
    auto *quantityBtn = new QPushButton(QIcon(":/icons/plus.svg"), "Cantidad (F4)");
    auto *removeBtn = new QPushButton(QIcon(":/icons/trash.svg"), "Quitar (Supr)");
    auto *discountBtn = new QPushButton(QIcon(":/icons/discount.svg"), "Descuento (F6)");
    btnRow->addWidget(quantityBtn, 0, 0);
    btnRow->addWidget(removeBtn, 0, 1);
    btnRow->addWidget(discountBtn, 1, 0, 1, 2);
    right->addLayout(btnRow);

    m_customerBtn = new QPushButton(QIcon(":/icons/address-book.svg"), QString());
    m_customerBtn->setToolTip("Elegir cliente: su descuento se aplica a cada producto del ticket");
    auto *customerRow = new QHBoxLayout();
    customerRow->setContentsMargins(16, 0, 16, 6);
    customerRow->addWidget(m_customerBtn, 1);
    right->addLayout(customerRow);

    auto *totalRow = new QHBoxLayout();
    totalRow->setContentsMargins(16, 4, 16, 12);
    totalRow->addWidget(new QLabel("Total"));
    totalRow->addStretch();
    m_totalLabel = new QLabel("$0.00");
    m_totalLabel->setObjectName("total");
    totalRow->addWidget(m_totalLabel);
    right->addLayout(totalRow);

    m_chargeBtn = new QPushButton(QIcon(":/icons/cash-w.svg"), "COBRAR");
    m_chargeBtn->setObjectName("charge");
    m_chargeBtn->setIconSize(QSize(24, 24));
    right->addWidget(m_chargeBtn);
    mainLayout->addWidget(panel);

    connect(m_barcodeEdit, &QLineEdit::returnPressed, this, &SalesWidget::onBarcodeEntered);
    connect(m_barcodeEdit, &QLineEdit::textChanged, this, &SalesWidget::loadProducts);
    connect(m_barcodeEdit, &QLineEdit::textChanged, this, [this](const QString &text) {
        // Que se vea que "3*" se entendió antes de escanear.
        const auto [pieces, rest] = splitQuantity(text);
        const bool pending = text.contains(QRegularExpression("^\\s*\\d{1,4}\\s*[*xX]"));
        m_pendingLabel->setText(pending ? QString("Siguiente producto: %1 pieza%2").arg(pieces).arg(pieces == 1 ? "" : "s") : QString());
        m_pendingLabel->setVisible(pending);
    });
    connect(m_productGrid, &QListWidget::itemClicked, this, [this](QListWidgetItem *it) {
        auto product = ProductRepository::findById(it->data(Qt::UserRole).toInt());
        const int pieces = takePendingPieces(); // "3*" escrito y luego clic: 3
        if (product) addProductToCart(*product, QGuiApplication::keyboardModifiers() & Qt::ShiftModifier, pieces);
        m_productGrid->clearSelection();
        m_barcodeEdit->setFocus();
    });
    connect(removeBtn, &QPushButton::clicked, this, &SalesWidget::onRemoveSelected);
    connect(quantityBtn, &QPushButton::clicked, this, &SalesWidget::onChangeQuantity);
    connect(discountBtn, &QPushButton::clicked, this, &SalesWidget::onApplyLineDiscount);
    connect(m_customerBtn, &QPushButton::clicked, this, &SalesWidget::onChooseCustomer);
    setCustomer({}); // al final: también pinta el total
    connect(m_chargeBtn, &QPushButton::clicked, this, &SalesWidget::onFinishSale);

    // Atajos aparte del botón: QPushButton::setText borra el atajo del botón, y el de Cobrar y el de
    // Cliente cambian de texto. Solo responden mientras Ventas está a la vista (su padre es este widget).
    const std::pair<QKeySequence, QPushButton *> keys[] = {
        {Qt::Key_F4, quantityBtn}, {Qt::Key_Delete, removeBtn}, {Qt::Key_F6, discountBtn},
        {Qt::Key_F7, m_customerBtn}, {Qt::Key_F12, m_chargeBtn}};
    for (const auto &[key, button] : keys)
        connect(new QShortcut(key, this), &QShortcut::activated, button, &QPushButton::click);
}

void SalesWidget::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    loadProducts(); // refleja altas/cambios hechos en "Productos"
    m_barcodeEdit->setFocus();
}

void SalesWidget::loadProducts() {
    m_productGrid->clear();
    for (const Product &p : ProductRepository::search(splitQuantity(m_barcodeEdit->text()).second)) {
        QPixmap pix;
        if (!p.image.isEmpty()) {
            // Cada tecla recarga la cuadrícula: decodifica y escala cada imagen una sola vez.
            auto it = m_thumbs.find(p.image);
            if (it == m_thumbs.end()) {
                QPixmap raw;
                raw.loadFromData(p.image);
                if (!raw.isNull())
                    raw = raw.scaled(96, 96, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation).copy(0, 0, 96, 96);
                it = m_thumbs.insert(p.image, raw);
            }
            pix = *it;
        }
        if (pix.isNull()) {
            // Sin imagen: mosaico de color con las iniciales del producto.
            static const QColor palette[] = {"#66bb6a", "#42a5f5", "#ffa726", "#ab47bc", "#ef5350", "#26a69a", "#8d6e63"};
            pix = QPixmap(96, 96);
            pix.fill(Qt::transparent);
            QPainter painter(&pix);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(Qt::NoPen);
            painter.setBrush(palette[qAbs(p.id) % 7]);
            painter.drawRoundedRect(pix.rect(), 12, 12);
            painter.setPen(Qt::white);
            QFont f = painter.font();
            f.setPixelSize(34);
            f.setBold(true);
            painter.setFont(f);
            painter.drawText(pix.rect(), Qt::AlignCenter, p.title.left(2).toUpper());
        }
        QString price = p.soldByWeight ? QString::number(p.price * 1000, 'f', 2) + " /kg" : QString::number(p.price, 'f', 2);
        auto *item = new QListWidgetItem(QIcon(pix), QString("%1\n$%2").arg(p.title, price));
        item->setData(Qt::UserRole, p.id);
        item->setTextAlignment(Qt::AlignHCenter | Qt::AlignTop);
        item->setToolTip(p.description.isEmpty() ? p.title : p.description);
        m_productGrid->addItem(item);
    }
}

void SalesWidget::onBarcodeEntered() {
    const auto [pieces, code] = splitQuantity(m_barcodeEdit->text());
    // búsqueda por nombre con un solo resultado: Enter lo agrega
    int singleId = m_productGrid->count() == 1 ? m_productGrid->item(0)->data(Qt::UserRole).toInt() : -1;
    m_barcodeEdit->clear();
    if (code.isEmpty()) return;
    if (auto product = ProductRepository::findByBarcode(code)) {
        addProductToCart(*product, false, pieces);
        return;
    }
    if (singleId >= 0) {
        if (auto p = ProductRepository::findById(singleId)) addProductToCart(*p, false, pieces);
        return;
    }
    QMessageBox::warning(this, "No encontrado", QString("No existe un producto con el código %1.").arg(code));
}

bool SalesWidget::addByBarcode(const QString &code) {
    auto product = ProductRepository::findByBarcode(code);
    if (product) addProductToCart(*product, false, takePendingPieces()); // "3*" en la PC y escanear con el teléfono
    return product.has_value();
}

int SalesWidget::takePendingPieces() {
    const QString text = m_barcodeEdit->text();
    const int pieces = splitQuantity(text).first;
    if (!text.contains(QRegularExpression("^\\s*\\d{1,4}\\s*[*xX]"))) return 1; // no hay "N*" escrito
    m_barcodeEdit->clear(); // se usó: el siguiente producto vuelve a ser 1
    return pieces;
}

// "3*750..." o "3x750..." = 3 piezas: se escribe antes de escanear, sin teclas sostenidas que
// le cambien los números al lector. Sin prefijo, 1.
std::pair<int, QString> SalesWidget::splitQuantity(const QString &text) {
    static const QRegularExpression prefix("^\\s*(\\d{1,4})\\s*[*xX]\\s*(.*)$");
    const auto m = prefix.match(text);
    if (m.hasMatch() && m.captured(1).toInt() > 0) return {m.captured(1).toInt(), m.captured(2).trimmed()};
    return {1, text.trimmed()};
}

void SalesWidget::addProductToCart(const Product &product, bool askQuantity, int pieces) {
    SaleItem item;
    item.productId = product.id;
    item.title = product.title;
    item.byWeight = product.soldByWeight;
    item.unitPrice = product.price;
    item.quantity = pieces; // escanear = 1 pieza, o las del prefijo "3*"
    // A granel siempre se pide el peso; por pieza solo con Shift+clic.
    if ((item.byWeight || askQuantity) && !askLineQuantity(item, item.byWeight ? 100 : 1)) {
        m_barcodeEdit->setFocus();
        return; // cancelar = no agregar
    }
    item.discount = customerDiscount(item);
    m_cart.append(item);
    refreshCartTable();
    m_cartTable->selectRow(m_cart.size() - 1); // F4 y Supr actúan sobre lo último que entró
    m_barcodeEdit->setFocus();
}

bool SalesWidget::askLineQuantity(SaleItem &item, double initial) {
    // En pantalla todo es kg; por dentro la cantidad y el precio siguen en gramos.
    QInputDialog dlg(this);
    dlg.setInputMode(QInputDialog::DoubleInput);
    dlg.setWindowTitle(item.byWeight ? "Peso" : "Cantidad");
    dlg.setDoubleRange(item.byWeight ? 0.001 : 1, item.byWeight ? 100 : 9999); // 1 g a 100 kg
    dlg.setDoubleDecimals(item.byWeight ? 3 : 0);
    const double scale = item.byWeight ? 1000 : 1;
    auto text = [&](double shown) {
        return QString("%1  ($%2%3)\n\nTotal: $%4\n\n%5 (Enter para aceptar, Esc para cancelar):")
            .arg(item.title).arg(item.unitPrice * scale, 0, 'f', 2).arg(item.byWeight ? " /kg" : " c/u")
            .arg(shown * scale * item.unitPrice, 0, 'f', 2).arg(item.byWeight ? "Kg a vender" : "Piezas a vender");
    };
    connect(&dlg, &QInputDialog::doubleValueChanged, &dlg, [&](double v) { dlg.setLabelText(text(v)); });
    dlg.setOkButtonText("Aceptar (Enter)");
    dlg.setCancelButtonText("Cancelar (Esc)");
    dlg.setDoubleValue(initial / scale);
    dlg.setLabelText(text(dlg.doubleValue()));
    if (dlg.exec() != QDialog::Accepted) return false;
    item.quantity = item.byWeight ? qRound(dlg.doubleValue() * 1000) : qRound(dlg.doubleValue());
    return true;
}

int SalesWidget::currentLine() const {
    const int row = m_cartTable->currentRow();
    return row >= 0 && row < m_cart.size() ? row : m_cart.size() - 1; // sin selección: la última
}

void SalesWidget::onChangeQuantity() {
    const int row = currentLine();
    if (row < 0) return;
    SaleItem item = m_cart[row];
    if (askLineQuantity(item, item.quantity)) {
        item.discount = customerDiscount(item);
        m_cart[row] = item;
        refreshCartTable();
        m_cartTable->selectRow(row);
    }
    m_barcodeEdit->setFocus();
}

bool SalesWidget::eventFilter(QObject *watched, QEvent *event) {
    if (watched == m_barcodeEdit && event->type() == QEvent::KeyPress) {
        auto *key = static_cast<QKeyEvent *>(event);
        if ((key->key() == Qt::Key_Up || key->key() == Qt::Key_Down) && !m_cart.isEmpty()) {
            const int row = qBound(0, currentLine() + (key->key() == Qt::Key_Up ? -1 : 1), int(m_cart.size()) - 1);
            m_cartTable->selectRow(row);
            return true;
        }
        if (key->key() == Qt::Key_Delete && m_barcodeEdit->text().isEmpty()) {
            onRemoveSelected();
            return true;
        }
        if (key->key() == Qt::Key_Escape) {
            m_barcodeEdit->clear();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void SalesWidget::refreshCartTable() {
    m_cartTable->setRowCount(m_cart.size());
    for (int i = 0; i < m_cart.size(); ++i) {
        const auto &item = m_cart[i];
        m_cartTable->setItem(i, 0, new QTableWidgetItem(item.title));
        m_cartTable->setItem(i, 1, new QTableWidgetItem(item.byWeight ? QString::number(item.quantity / 1000, 'f', 3) + " kg"
                                                                      : QString::number(item.quantity, 'g', 6)));
        m_cartTable->setItem(i, 2, new QTableWidgetItem(item.byWeight ? QString::number(item.unitPrice * 1000, 'f', 2) + "/kg"
                                                                      : QString::number(item.unitPrice, 'f', 2)));
        m_cartTable->setItem(i, 3, new QTableWidgetItem(QString::number(item.discount, 'f', 2)));
        m_cartTable->setItem(i, 4, new QTableWidgetItem(QString::number(item.subtotal(), 'f', 2)));
    }
    updateTotalLabel();
}

QByteArray SalesWidget::ticketJson() const {
    QJsonArray lines;
    double total = 0;
    for (const SaleItem &it : m_cart) {
        total += it.subtotal();
        lines.append(QJsonObject{{"title", it.title}, {"qty", it.quantity}, {"byWeight", it.byWeight}, {"total", it.subtotal()}});
    }
    return QJsonDocument(QJsonObject{{"lines", lines}, {"total", total}, {"customer", m_customer.id < 0 ? QString() : m_customer.name}})
        .toJson(QJsonDocument::Compact);
}

void SalesWidget::updateTotalLabel() {
    double total = 0;
    for (const auto &it : m_cart) total += it.subtotal();
    m_totalLabel->setText(QString("$%1").arg(total, 0, 'f', 2));
    m_chargeBtn->setText(QString("COBRAR (F12)  $%1").arg(total, 0, 'f', 2));
}

void SalesWidget::onRemoveSelected() {
    const int row = currentLine();
    if (row < 0) return;
    m_cart.remove(row);
    refreshCartTable();
    if (!m_cart.isEmpty()) m_cartTable->selectRow(qMin(row, int(m_cart.size()) - 1));
    m_barcodeEdit->setFocus();
}

void SalesWidget::onApplyLineDiscount() {
    const int row = currentLine();
    if (row < 0) return;

    bool ok;
    double discount = QInputDialog::getDouble(this, "Descuento", "Monto de descuento para esta línea:",
                                                m_cart[row].discount, 0, 999999, 2, &ok);
    if (ok) {
        m_cart[row].discount = discount;
        refreshCartTable();
        m_cartTable->selectRow(row);
    }
    m_barcodeEdit->setFocus();
}

void SalesWidget::onFinishSale() {
    const auto refocus = qScopeGuard([this] { m_barcodeEdit->setFocus(); }); // cobrado o cancelado: a escanear
    if (m_cart.isEmpty()) {
        QMessageBox::information(this, "Carrito vacío", "Agrega al menos un producto antes de cobrar.");
        return;
    }

    double due = 0;
    for (const auto &it : m_cart) due += it.subtotal();
    QMessageBox ask(QMessageBox::Question, "Cobrar", QString("Total a cobrar: $%1\n\n¿Cómo paga el cliente?").arg(due, 0, 'f', 2),
                    QMessageBox::Cancel, this);
    QPushButton *cashBtn = ask.addButton("Efectivo (E / Enter)", QMessageBox::AcceptRole);
    QPushButton *cardBtn = ask.addButton("Tarjeta (T)", QMessageBox::AcceptRole);
    QPushButton *mixedBtn = ask.addButton("Mixto (M)", QMessageBox::AcceptRole);
    cashBtn->setShortcut(Qt::Key_E);
    cardBtn->setShortcut(Qt::Key_T);
    mixedBtn->setShortcut(Qt::Key_M);
    ask.button(QMessageBox::Cancel)->setText("Cancelar (Esc)");
    cashBtn->setIcon(QIcon(":/icons/cash-register.svg"));
    ask.setDefaultButton(cashBtn);
    ask.exec();
    double cardPart = 0;
    if (ask.clickedButton() == mixedBtn) {
        if (due < 0.02) {
            QMessageBox::information(this, "Pago mixto", "El total es muy chico para dividirlo; cóbralo en efectivo o con tarjeta.");
            return;
        }
        bool ok = false;
        QInputDialog dlg(this);
        dlg.setWindowTitle("Pago mixto");
        dlg.setInputMode(QInputDialog::DoubleInput);
        dlg.setDoubleRange(0.01, due - 0.01);
        dlg.setDoubleDecimals(2);
        dlg.setDoubleValue(qRound(due * 50) / 100.0); // mitad, a centavos
        dlg.setOkButtonText("Aceptar (Enter)");
        dlg.setCancelButtonText("Cancelar (Esc)");
        auto text = [due](double card) {
            return QString("Total: $%1\n\nEn efectivo: $%2\n\n¿Cuánto se paga con tarjeta?")
                .arg(due, 0, 'f', 2).arg(due - card, 0, 'f', 2);
        };
        dlg.setLabelText(text(dlg.doubleValue()));
        connect(&dlg, &QInputDialog::doubleValueChanged, &dlg, [&](double card) { dlg.setLabelText(text(card)); });
        ok = dlg.exec() == QDialog::Accepted;
        if (!ok) return;
        cardPart = dlg.doubleValue();
    } else if (ask.clickedButton() != cashBtn && ask.clickedButton() != cardBtn) {
        return;
    }

    // Efectivo (o su parte en un mixto): con cuánto paga el cliente y cuánto cambio se le da.
    const double cashDue = ask.clickedButton() == cardBtn ? 0 : qRound((due - cardPart) * 100) / 100.0;
    double received = cashDue;
    if (cashDue > 0) {
        QInputDialog dlg(this);
        dlg.setWindowTitle("Pago en efectivo");
        dlg.setInputMode(QInputDialog::DoubleInput);
        dlg.setDoubleRange(cashDue, 999999); // menos de lo que se debe no alcanza
        dlg.setDoubleDecimals(2);
        dlg.setDoubleValue(cashDue);
        dlg.setOkButtonText("Cobrar (Enter)");
        dlg.setCancelButtonText("Cancelar (Esc)");
        auto text = [cashDue](double paid) {
            return QString("A pagar en efectivo: $%1\n\nCambio: $%2\n\n¿Con cuánto paga el cliente?")
                .arg(cashDue, 0, 'f', 2).arg(paid - cashDue, 0, 'f', 2);
        };
        dlg.setLabelText(text(cashDue));
        connect(&dlg, &QInputDialog::doubleValueChanged, &dlg, [&](double paid) { dlg.setLabelText(text(paid)); });
        if (dlg.exec() != QDialog::Accepted) return;
        received = dlg.doubleValue();
    }

    Sale sale;
    sale.timestamp = QDateTime::currentDateTime();
    sale.userId = SessionManager::instance().currentUser().id;
    sale.sellerName = SessionManager::instance().currentUser().fullName;
    StoreConfig cfg = StoreConfigRepository::load();
    sale.storeDescription = cfg.ticketDescription;
    double totalDiscount = 0;
    for (const auto &it : m_cart) totalDiscount += it.discount;
    sale.totalDiscount = totalDiscount;
    sale.paymentMethod = ask.clickedButton() == cardBtn ? "tarjeta" : ask.clickedButton() == mixedBtn ? "mixto" : "efectivo";
    sale.cardAmount = cardPart; // tarjeta: el repositorio pone el total
    sale.cashReceived = received;

    if (m_customer.id >= 0) {
        sale.customerName = m_customer.name;
        sale.customerRfc = m_customer.rfc;
    }
    // Vacía el carrito antes de los diálogos: lo que llegue del teléfono mientras tanto es del siguiente cliente.
    sale.items = std::exchange(m_cart, {});
    refreshCartTable();

    if (!SaleRepository::create(sale)) {
        m_cart = sale.items + m_cart;
        refreshCartTable();
        QMessageBox::critical(this, "Error", "No se pudo registrar la venta.");
        return;
    }

    setCustomer({}); // el siguiente cobro empieza sin cliente
    TicketPrinter::printSaleTicket(sale, cfg, this);
    const double change = received - cashDue;
    QMessageBox::information(this, "Venta completada",
                             change >= 0.005 ? QString("La venta se registró correctamente.\n\nCambio a entregar: $%1").arg(change, 0, 'f', 2)
                                             : QString("La venta se registró correctamente."));
}

double SalesWidget::customerDiscount(const SaleItem &item) const {
    return qRound(item.quantity * item.unitPrice * m_customer.discount) / 100.0; // % del importe, a centavos
}

void SalesWidget::setCustomer(const Customer &customer) {
    m_customer = customer;
    m_customerBtn->setText(customer.id < 0 ? "Cliente (F7): público en general"
                                           : QString("Cliente (F7): %1 (%2 % desc.)").arg(customer.name).arg(customer.discount, 0, 'g', 4));
    for (auto &item : m_cart) item.discount = customerDiscount(item);
    refreshCartTable();
}

void SalesWidget::onChooseCustomer() {
    const QVector<Customer> customers = CustomerRepository::all();
    QStringList names{"Público en general (sin descuento)"};
    for (const Customer &c : customers)
        names << QString("%1 · %2 · %3 %").arg(c.name, c.phone).arg(c.discount, 0, 'g', 4);
    bool ok = false;
    const QString chosen = QInputDialog::getItem(this, "Cliente", "Elige al cliente (al cambiarlo se recalculan los descuentos del ticket):",
                                                 names, 0, false, &ok);
    if (!ok) return;
    const int index = names.indexOf(chosen) - 1;
    setCustomer(index >= 0 ? customers[index] : Customer{});
    m_barcodeEdit->setFocus();
}
