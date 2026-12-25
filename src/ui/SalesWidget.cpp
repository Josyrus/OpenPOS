#include "../services/include/BarcodeGenerator.h"
#include "include/Theme.h"
#include "include/SalesWidget.h"
#include "include/TransferDialog.h"
#include "include/SaleSearchDialog.h"
#include "include/CashCutWidget.h"
#include "../database/include/RestaurantRepository.h"
#include "../database/include/ProductRepository.h"
#include "../services/include/TelegramService.h"
#include <QSettings>
#include <QHash>
#include "../database/include/SaleRepository.h"
#include "../database/include/CustomerRepository.h"
#include "include/Authorization.h"
#include "../database/include/StoreConfigRepository.h"
#include "../database/include/PromotionRepository.h"
#include "../database/include/OrderRepository.h"
#include "../database/include/DatabaseManager.h"
#include "../services/include/SessionManager.h"
#include "../services/include/TicketPrinter.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QScrollBar>
#include <QScrollArea>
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
#include <algorithm>
#include <utility>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QScopeGuard>
#include <QSignalBlocker>
#include <QDialogButtonBox>
#include <QDialog>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QShortcut>
#include <QSignalBlocker>
#include <QTabBar>
#include <QGroupBox>
#include <QSpinBox>
#include <QFormLayout>
#include <QCheckBox>
#include <QTimer>
#include <QJsonObject>
#include <QJsonDocument>
#include <QJsonArray>
#include <QComboBox>
#include <QButtonGroup>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QPainterPath>

namespace {
constexpr int CardW = 168, ImageH = 112; // tarjeta de producto: foto arriba, nombre y precio abajo

// Encabezado de la ventana de cantidad: foto del producto (o el color del tema) con degradado, nombre y precio centrados.
QPixmap productBanner(const QString &title, const QString &price, const QByteArray &imageBytes, const QFont &base, qreal dpr) {
    const QSize size(360, 110);
    const QRectF r(QPointF(0, 0), size);
    QPixmap pm(size * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    QPainterPath clip;
    clip.addRoundedRect(r, 8, 8);
    p.setClipPath(clip);
    const QImage img = QImage::fromData(imageBytes);
    if (img.isNull()) {
        const QColor accent = Theme::color("accent");
        QLinearGradient g(r.topLeft(), r.bottomRight());
        g.setColorAt(0, accent.lighter(120));
        g.setColorAt(1, accent.darker(150));
        p.fillRect(r, g);
    } else {
        const QImage cover = img.scaled(size * dpr, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        const QSize px = size * dpr; // recorte centrado: llena el encabezado sin deformar la foto
        p.drawImage(r, cover, QRect((cover.width() - px.width()) / 2, (cover.height() - px.height()) / 2, px.width(), px.height()));
        QLinearGradient g(r.topLeft(), r.bottomLeft()); // oscurece hacia abajo: el texto blanco se lee sobre cualquier foto
        g.setColorAt(0, QColor(0, 0, 0, 50));
        g.setColorAt(1, QColor(0, 0, 0, 185));
        p.fillRect(r, g);
    }
    QFont big = base;
    big.setBold(true);
    big.setPointSizeF(base.pointSizeF() * 1.6);
    QFont small = base;
    small.setPointSizeF(base.pointSizeF() * 1.1);
    p.setPen(Qt::white);
    p.setFont(big);
    const QString shown = QFontMetrics(big).elidedText(title, Qt::ElideRight, size.width() - 24);
    p.drawText(QRectF(12, 0, size.width() - 24, size.height() * 0.62), Qt::AlignHCenter | Qt::AlignBottom, shown);
    p.setFont(small);
    p.drawText(QRectF(12, size.height() * 0.64, size.width() - 24, size.height() * 0.3), Qt::AlignHCenter | Qt::AlignTop, price);
    return pm;
}

// Dibuja cada producto como tarjeta (foto a todo lo ancho, nombre en negritas y precio en verde), como en la referencia.
class ProductCardDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override { return {CardW, ImageH + 72}; }
    void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &index) const override {
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        const QRectF card = QRectF(opt.rect).adjusted(0.5, 0.5, -0.5, -0.5);
        QPainterPath shape;
        shape.addRoundedRect(card, 10, 10);
        const bool hot = opt.state & (QStyle::State_MouseOver | QStyle::State_Selected);
        p->fillPath(shape, opt.palette.base());
        p->setClipPath(shape);
        const QPixmap img = qvariant_cast<QIcon>(index.data(Qt::DecorationRole)).pixmap(CardW, ImageH);
        p->drawPixmap(QRect(opt.rect.x(), opt.rect.y(), opt.rect.width(), ImageH), img);
        p->setClipping(false);
        p->setPen(QPen(Theme::color(hot ? "accent" : "border"), hot ? 2 : 1));
        p->drawPath(shape);
        QFont f = opt.font;
        f.setBold(true);
        p->setFont(f);
        p->setPen(opt.palette.text().color());
        const QRect text = opt.rect.adjusted(10, ImageH + 6, -10, -26);
        p->drawText(text, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap,
                    QFontMetrics(f).elidedText(index.data(Qt::DisplayRole).toString(), Qt::ElideRight, text.width() * 2 - 20));
        p->setPen(Theme::color("accent-text"));
        p->drawText(opt.rect.adjusted(10, 0, -10, -8), Qt::AlignLeft | Qt::AlignBottom, index.data(Qt::UserRole + 1).toString());
        p->restore();
    }
};
// Para los avisos: "Pan ×2, Jamón 0.347 kg". Recortado: Telegram acepta hasta 4096 letras.
QString productList(const QVector<SaleItem> &items) {
    QStringList list;
    for (const SaleItem &it : items)
        list << (it.byWeight ? QString("%1 %2 kg").arg(it.title, QString::number(it.quantity / 1000, 'f', 3))
                             : QString("%1 ×%2").arg(it.title, QString::number(it.quantity, 'g', 6)));
    const QString text = list.join(", ");
    return text.size() > 3000 ? text.left(3000) + "…" : text;
}

} // namespace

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
    m_barcodeEdit->setPlaceholderText(QObject::tr("Buscar producto o escanear código…   (3* antes: 3 piezas · Esc: borrar)"));
    m_barcodeEdit->addAction(Theme::icon("search"), QLineEdit::LeadingPosition);
    m_barcodeEdit->setClearButtonEnabled(true);
    m_barcodeEdit->installEventFilter(this); // flechas, Supr y Esc sin soltar el teclado

    inputRow->addWidget(m_barcodeEdit, 1);
    m_sortCombo = new QComboBox();
    m_sortCombo->addItems({QObject::tr("Alfabético"), QObject::tr("Precio")});
    m_sortCombo->setAccessibleName(QObject::tr("Ordenar productos"));
    m_sortCombo->setToolTip(m_sortCombo->accessibleName());
    m_sortCombo->setCurrentIndex(QSettings().value("sales/sortByPrice").toBool() ? 1 : 0);
    m_sortBtn = new QPushButton();
    m_sortBtn->setCheckable(true);
    m_sortBtn->setChecked(QSettings().value("sales/sortDescending").toBool());
    for (QWidget *w : {static_cast<QWidget *>(m_sortCombo), static_cast<QWidget *>(m_sortBtn)}) {
        w->setFocusPolicy(Qt::NoFocus); // el foco se queda en el campo del escáner
        w->setCursor(Qt::PointingHandCursor);
        inputRow->addWidget(w);
    }
    const auto showDirection = [this] {
        const bool descending = m_sortBtn->isChecked();
        m_sortBtn->setText(descending ? "↓" : "↑");
        m_sortBtn->setToolTip(descending ? QObject::tr("Descendente (clic para invertir)") : QObject::tr("Ascendente (clic para invertir)"));
        m_sortBtn->setAccessibleName(m_sortBtn->toolTip());
    };
    showDirection();
    connect(m_sortCombo, &QComboBox::activated, this, [this](int index) {
        QSettings().setValue("sales/sortByPrice", index == 1);
        loadProducts();
    });
    connect(m_sortBtn, &QPushButton::clicked, this, [this, showDirection](bool descending) {
        QSettings().setValue("sales/sortDescending", descending);
        showDirection();
        loadProducts();
    });
    m_pendingLabel = new QLabel();
    m_pendingLabel->setObjectName("pendingPill");
    m_pendingLabel->hide();
    inputRow->addWidget(m_pendingLabel);
    left->addLayout(inputRow);
    // Categorías como en la referencia: "Todos" y una por cada categoría con productos (se rehacen al entrar).
    // En su propia franja desplazable: con muchas categorías, una fila fija hacía la ventana más ancha que la pantalla.
    auto *chips = new QWidget();
    chips->setAutoFillBackground(false);
    m_categoryRow = new QHBoxLayout(chips);
    m_categoryRow->setContentsMargins(0, 0, 0, 0);
    m_categoryRow->setSpacing(8);
    m_categories = new QButtonGroup(this);
    m_categoryScroll = new QScrollArea();
    m_categoryScroll->setWidget(chips);
    m_categoryScroll->setWidgetResizable(true);
    m_categoryScroll->setFrameShape(QFrame::NoFrame);
    m_categoryScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_categoryScroll->viewport()->setAutoFillBackground(false);
    left->addWidget(m_categoryScroll);

    m_productGrid = new QListWidget();
    m_productGrid->setObjectName("productGrid");
    m_productGrid->setViewMode(QListView::IconMode);
    m_productGrid->setResizeMode(QListView::Adjust);
    m_productGrid->setMovement(QListView::Static);
    m_productGrid->setItemDelegate(new ProductCardDelegate(m_productGrid));
    m_productGrid->setGridSize(QSize(CardW + 14, ImageH + 72 + 14));
    m_productGrid->setMouseTracking(true); // resalta la tarjeta bajo el mouse
    m_productGrid->setWordWrap(true);
    m_productGrid->setUniformItemSizes(true);
    m_productGrid->setFocusPolicy(Qt::NoFocus); // el foco se queda en el campo del escáner
    left->addWidget(m_productGrid, 1);
    auto *keysHint = new QLabel(QObject::tr("↑↓ línea del ticket  ·  F4 cantidad  ·  Supr quitar  ·  F6 descuento  ·  F7 cliente  ·  F12 cobrar  ·  "
                                "Shift+clic: elegir cantidad"));
    keysHint->setObjectName("hint");
    keysHint->setWordWrap(true);
    left->addWidget(keysHint);
    mainLayout->addLayout(left, 1);

    // ---- Derecha: ticket ----
    auto *panel = new QFrame();
    panel->setObjectName("ticketPanel");
    panel->setFixedWidth(400);
    auto *right = new QVBoxLayout(panel);
    right->setContentsMargins(0, 0, 0, 0);
    right->setSpacing(0);

    m_ticketTitle = new QLabel(QObject::tr("Ticket"));
    m_ticketTitle->setObjectName("panelTitle");
    m_ticketTitle->setWordWrap(true); // el nombre de la mesa puede ser largo y comparte el renglón
    auto *reprintBtn = new QPushButton(Theme::icon("printer"), QObject::tr("Reimprimir (F9)"));
    reprintBtn->setObjectName("small");
    reprintBtn->setCursor(Qt::PointingHandCursor);
    reprintBtn->setFocusPolicy(Qt::NoFocus); // el foco se queda en el campo del escáner
    reprintBtn->setToolTip(QObject::tr("Volver a imprimir el ticket de una venta ya cobrada"));
    reprintBtn->setVisible(SessionManager::instance().currentUser().has(Perm::Reimprimir));
    auto *newBtn = new QPushButton(Theme::icon("plus"), QObject::tr("Nuevo (F5)"));
    newBtn->setObjectName("small");
    newBtn->setCursor(Qt::PointingHandCursor);
    newBtn->setFocusPolicy(Qt::NoFocus);
    newBtn->setToolTip(QObject::tr("Dejar este ticket en espera y empezar otro"));
    connect(newBtn, &QPushButton::clicked, this, &SalesWidget::newTicket);
    auto *titleRow = new QHBoxLayout();
    titleRow->setContentsMargins(16, 14, 16, 10);
    titleRow->setSpacing(6);
    titleRow->addWidget(m_ticketTitle, 1);
    titleRow->addWidget(newBtn);
    titleRow->addWidget(reprintBtn);
    right->addLayout(titleRow);

    m_tabs = new QTabBar();
    m_tabs->setAccessibleName(QObject::tr("Tickets abiertos"));
    m_tabs->setExpanding(false);
    m_tabs->setElideMode(Qt::ElideRight);
    m_tabs->setUsesScrollButtons(true);
    m_tabs->setFocusPolicy(Qt::NoFocus);
    m_tabs->setCursor(Qt::PointingHandCursor);
    right->addWidget(m_tabs);
    connect(m_tabs, &QTabBar::currentChanged, this, &SalesWidget::switchTicket);
    connect(new QShortcut(QKeySequence("Ctrl+Tab"), this), &QShortcut::activated, this, [this] { switchTicket((m_current + 1) % m_tickets.size()); });

    // Restaurante: el ticket es la cuenta de una mesa; lo que se agregue aquí se suma a esa cuenta al cobrar.
    m_tableRow = new QWidget();
    m_tableCombo = new QComboBox();
    m_tableCombo->setCursor(Qt::PointingHandCursor);
    m_tableCombo->setAccessibleName(QObject::tr("Mesa del ticket"));
    auto *tableRow = new QHBoxLayout(m_tableRow);
    tableRow->setContentsMargins(16, 0, 16, 8);
    tableRow->addWidget(new QLabel(QObject::tr("Mesa:")));
    tableRow->addWidget(m_tableCombo, 1);
    right->addWidget(m_tableRow);
    m_tableRow->hide();
    connect(m_tableCombo, &QComboBox::activated, this, [this] {
        const int id = m_tableCombo->currentData().toInt();
        const auto table = id < 0 ? std::nullopt : RestaurantRepository::billTable(id);
        if (!table || table->sessionId < 0) return setTableLines({}, {}); // "Elige mesa" o ya se cerró
        if (table->sessionId != m_tableSession && showOpenTicket(table->sessionId, -1)) return;
        setTableLines(*table, RestaurantRepository::items(table->sessionId));
    });

    // Líneas como en la referencia: − cantidad + · producto · importe (precio y descuento en la ayuda de la línea).
    m_cartTable = new QTableWidget(0, 3);
    m_cartTable->horizontalHeader()->hide();
    m_cartTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_cartTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_cartTable->verticalHeader()->hide();
    m_cartTable->verticalHeader()->setDefaultSectionSize(48);
    m_cartTable->setShowGrid(false);
    m_cartTable->setFocusPolicy(Qt::NoFocus); // el foco se queda en el buscador; ↑↓ eligen la línea
    m_cartTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_cartTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_cartTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    right->addWidget(m_cartTable, 1);
    // Doble clic en una línea: cambiar su cantidad o peso (lo mismo que F4).
    connect(m_cartTable, &QTableWidget::cellDoubleClicked, this, [this](int row) {
        m_cartTable->selectRow(row);
        onChangeQuantity();
    });
    // ← → sostenidas: un paso al presionar, y tras 3 s uno cada 100 ms hasta soltar.
    m_holdTimer = new QTimer(this);
    connect(m_holdTimer, &QTimer::timeout, this, [this] {
        m_holdTimer->setInterval(100);
        stepLine(m_holdSign);
    });

    auto *btnRow = new QGridLayout(); // 2 x 2: con el atajo escrito, tres en fila no caben en 400 px
    btnRow->setContentsMargins(16, 10, 16, 6);
    // Cada atajo va escrito en su botón; funcionan solo mientras Ventas está a la vista.
    auto *quantityBtn = new QPushButton(Theme::icon("plus"), QObject::tr("Cantidad (F4)"));
    auto *removeBtn = new QPushButton(Theme::icon("trash"), QObject::tr("Quitar (Supr)"));
    auto *discountBtn = new QPushButton(Theme::icon("discount"), QObject::tr("Desc. (F6)"));
    for (QPushButton *b : {quantityBtn, removeBtn, discountBtn}) b->setObjectName("small");
    Theme::makeDanger(removeBtn);
    Theme::tint(quantityBtn, "success");
    quantityBtn->setIcon(Theme::icon("plus-w"));
    Theme::tint(discountBtn, "warning");
    discountBtn->setIcon(Theme::icon("discount-k")); // oscuro fijo: sobre amarillo, también en modo oscuro
    const User &me = SessionManager::instance().currentUser();
    discountBtn->setVisible(me.has(Perm::Descuentos)); // sin el permiso, ni el botón (el atajo avisa que no puede)
    removeBtn->setVisible(me.has(Perm::Cancelar));
    btnRow->addWidget(quantityBtn, 0, 0);
    btnRow->addWidget(removeBtn, 0, 1);
    btnRow->addWidget(discountBtn, 0, 2);
    right->addLayout(btnRow);

    m_customerBtn = new QPushButton(Theme::icon("address-book-w"), QString());
    m_customerBtn->setObjectName("small");
    Theme::tint(m_customerBtn, "customer");
    auto *customerRow = new QVBoxLayout(); // uno sobre otro: juntos no caben en 400 px con el nombre del cliente
    customerRow->setContentsMargins(16, 0, 16, 6);
    customerRow->setSpacing(6);
    customerRow->addWidget(m_customerBtn);
    m_orderBtn = new QPushButton(Theme::icon("file-text-w"), QObject::tr("Crear pedido (F8)"));
    m_orderBtn->setObjectName("small");
    Theme::tint(m_orderBtn, "order");
    m_orderBtn->setToolTip(QObject::tr("Guardar el ticket como pedido o cotización del cliente; se puede agregar lo que no está registrado"));
    customerRow->addWidget(m_orderBtn);
    right->addLayout(customerRow);

    // Subtotal, descuento (si hay) y total; abajo Cancelar y Cobrar, como en la referencia.
    m_subtotalLabel = new QLabel();
    m_subtotalLabel->setObjectName("hint");
    m_subtotalLabel->setContentsMargins(16, 6, 16, 0);
    right->addWidget(m_subtotalLabel);
    auto *totalRow = new QHBoxLayout();
    totalRow->setContentsMargins(16, 0, 16, 10);
    auto *totalCaption = new QLabel(QObject::tr("Total"));
    totalCaption->setObjectName("totalCaption");
    totalRow->addWidget(totalCaption);
    totalRow->addStretch();
    m_totalLabel = new QLabel("$0.00");
    m_totalLabel->setObjectName("total");
    totalRow->addWidget(m_totalLabel);
    right->addLayout(totalRow);

    auto *payRow = new QHBoxLayout();
    payRow->setContentsMargins(16, 0, 16, 16);
    auto *cancelBtn = m_cancelBtn = new QPushButton(QObject::tr("Cancelar (Esc)"));
    cancelBtn->setObjectName("cancel");
    Theme::makeDanger(cancelBtn);
    cancelBtn->setToolTip(QObject::tr("Vaciar el ticket"));
    cancelBtn->setVisible(me.has(Perm::Cancelar));
    m_chargeBtn = new QPushButton(Theme::icon("cash-w"), QObject::tr("Cobrar"));
    m_chargeBtn->setObjectName("charge");
    m_chargeBtn->setIconSize(QSize(22, 22));
    payRow->addWidget(cancelBtn);
    payRow->addWidget(m_chargeBtn, 1);
    right->addLayout(payRow);
    connect(cancelBtn, &QPushButton::clicked, this, [this] {
        if (m_cart.isEmpty()) return;
        const QString note = m_tableSession >= 0 ? QObject::tr("\n\nLa cuenta de la mesa no se borra: sigue abierta en Mesas.")
                             : m_orderId >= 0    ? QObject::tr("\n\nEl pedido no se borra: sigue pendiente en Pedidos.")
                                                 : QString();
        if (!Theme::confirmDelete(this, QObject::tr("Cancelar el ticket"), QObject::tr("¿Vaciar el ticket?") + note, QObject::tr("Vaciar ticket")))
            return m_barcodeEdit->setFocus();
        if (!Authorization::request(this, Perm::Cancelar, QObject::tr("Cancelar el ticket"))) return m_barcodeEdit->setFocus();
        double total = 0;
        for (const SaleItem &it : std::as_const(m_cart)) total += it.subtotal();
        TelegramService::notify("cancelaciones", QObject::tr("*Ticket cancelado sin cobrar*\nLo canceló: %1\nTotal: $%2\nProductos: %3")
                                                     .arg(SessionManager::instance().currentUser().fullName, QString::number(total, 'f', 2), productList(m_cart)));
        m_cart.clear();
        m_tableSession = -1;
        m_orderId = -1;
        setCustomer({}); // también repinta
        if (m_tableRow->isVisible()) refreshTables();
        m_barcodeEdit->setFocus();
    });
    mainLayout->addWidget(panel);

    connect(m_barcodeEdit, &QLineEdit::returnPressed, this, &SalesWidget::onBarcodeEntered);
    connect(m_barcodeEdit, &QLineEdit::textChanged, this, &SalesWidget::loadProducts);
    connect(m_barcodeEdit, &QLineEdit::textChanged, this, [this](const QString &text) {
        // Que se vea que "3*" se entendió antes de escanear.
        const auto [pieces, rest] = splitQuantity(text);
        const bool pending = text.contains(QRegularExpression("^\\s*\\d{1,4}\\s*[*xX]"));
        m_pendingLabel->setText(pending ? QObject::tr("Siguiente producto: %1 pieza%2").arg(pieces).arg(pieces == 1 ? "" : "s") : QString());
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
    connect(m_orderBtn, &QPushButton::clicked, this, &SalesWidget::onCreateOrder);
    connect(reprintBtn, &QPushButton::clicked, this, &SalesWidget::onReprint);
    setCustomer({}); // al final: también pinta el total
    connect(m_chargeBtn, &QPushButton::clicked, this, &SalesWidget::onFinishSale);

    // Atajos aparte del botón: QPushButton::setText borra el atajo del botón, y el de Cobrar y el de
    // Cliente cambian de texto. Solo responden mientras Ventas está a la vista (su padre es este widget).
    const std::pair<QKeySequence, QPushButton *> keys[] = {
        {Qt::Key_F4, quantityBtn}, {Qt::Key_F5, newBtn}, {Qt::Key_Delete, removeBtn}, {Qt::Key_F6, discountBtn},
        {Qt::Key_F7, m_customerBtn}, {Qt::Key_F8, m_orderBtn}, {Qt::Key_F9, reprintBtn}, {Qt::Key_F12, m_chargeBtn}};
    for (const auto &[key, button] : keys)
        connect(new QShortcut(key, this), &QShortcut::activated, button, &QPushButton::click);
}

void SalesWidget::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    loadCategories();
    loadProducts(); // refleja altas/cambios hechos en "Productos"
    refreshTables();
    m_barcodeEdit->setFocus();
}

void SalesWidget::loadProducts() {
    m_productGrid->clear();
    auto products = ProductRepository::search(splitQuantity(m_barcodeEdit->text()).second);
    const bool byPrice = m_sortCombo->currentIndex() == 1, descending = m_sortBtn->isChecked();
    std::stable_sort(products.begin(), products.end(), [&](const Product &x, const Product &y) {
        const Product &a = descending ? y : x, &b = descending ? x : y;
        // A granel se guarda por gramo: se compara por kg, como se ve en la tarjeta.
        const double pa = a.soldByWeight ? a.price * 1000 : a.price, pb = b.soldByWeight ? b.price * 1000 : b.price;
        if (byPrice && pa != pb) return pa < pb;
        return QString::localeAwareCompare(a.title.toLower(), b.title.toLower()) < 0; // la base pone "Ácido" después de la Z
    });
    for (const Product &p : std::as_const(products)) {
        if (!m_category.isEmpty() && p.category != m_category) continue;
        QPixmap pix;
        if (!p.image.isEmpty()) {
            // Cada tecla recarga la cuadrícula: decodifica y escala cada imagen una sola vez.
            auto it = m_thumbs.find(p.image);
            if (it == m_thumbs.end()) {
                QPixmap raw;
                raw.loadFromData(p.image);
                if (!raw.isNull()) { // llena la foto de la tarjeta, recortada al centro
                    raw = raw.scaled(CardW, ImageH, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
                    raw = raw.copy((raw.width() - CardW) / 2, (raw.height() - ImageH) / 2, CardW, ImageH);
                }
                it = m_thumbs.insert(p.image, raw);
            }
            pix = *it;
        }
        if (pix.isNull()) {
            // Sin imagen: mosaico de color con las iniciales del producto.
            static const QColor palette[] = {"#66bb6a", "#42a5f5", "#ffa726", "#ab47bc", "#ef5350", "#26a69a", "#8d6e63"};
            pix = QPixmap(CardW, ImageH);
            pix.fill(Qt::transparent);
            QPainter painter(&pix);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(Qt::NoPen);
            painter.setBrush(palette[qAbs(p.id) % 7]);
            painter.drawRect(pix.rect());
            painter.setPen(Qt::white);
            QFont f = painter.font();
            f.setPixelSize(34);
            f.setBold(true);
            painter.setFont(f);
            painter.drawText(pix.rect(), Qt::AlignCenter, p.title.left(2).toUpper());
        }
        QString price = p.soldByWeight ? QString::number(p.price * 1000, 'f', 2) + QObject::tr(" /kg") : QString::number(p.price, 'f', 2);
        auto *item = new QListWidgetItem(QIcon(pix), p.title);
        item->setData(Qt::UserRole, p.id);
        item->setData(Qt::UserRole + 1, "$" + price);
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
    if (code.startsWith("VALE", Qt::CaseInsensitive)) return applyVoucher(code.toUpper());
    if (singleId >= 0) {
        if (auto p = ProductRepository::findById(singleId)) addProductToCart(*p, false, pieces);
        return;
    }
    QMessageBox::warning(this, QObject::tr("No encontrado"), QObject::tr("No existe un producto con el código %1.").arg(code));
}

void SalesWidget::applyVoucher(const QString &code) {
    if (m_voucher && m_voucher->code == code) {
        if (QMessageBox::question(this, QObject::tr("Vale"), QObject::tr("El vale %1 ya está aplicado. ¿Quitarlo del ticket?").arg(code)) == QMessageBox::Yes) {
            m_voucher.reset();
            refreshCartTable();
        }
        return;
    }
    if (m_cart.isEmpty())
        return void(QMessageBox::information(this, QObject::tr("Vale"), QObject::tr("Agrega los productos antes de escanear el vale.")));
    auto &mgr = DatabaseManager::instance();
    mgr.db(); // detecta si se cayó la central
    if (mgr.isOffline())
        return void(QMessageBox::warning(this, QObject::tr("Vale"), QObject::tr("Sin conexión con la base central no se puede saber si el vale ya se usó en otra caja. "
                                                                               "Cobra sin vale o espera a que vuelva la conexión.")));
    const auto v = PromotionRepository::findVoucher(code);
    if (!v) return void(QMessageBox::warning(this, QObject::tr("Vale"), QObject::tr("No existe el vale %1.").arg(code)));
    if (v->usedAt.isValid())
        return void(QMessageBox::warning(this, QObject::tr("Vale"), QObject::tr("El vale %1 ya se usó el %2.").arg(code, v->usedAt.toString("dd/MM/yyyy HH:mm"))));
    m_voucher = v;
    refreshCartTable();
    if (m_voucherAmount < 0.005)
        QMessageBox::information(this, QObject::tr("Vale"), QObject::tr("El vale solo aplica a productos sin oferta, y todos los del ticket ya tienen una. "
                                                                        "Queda puesto por si agregas otros."));
}

void SalesWidget::applyDiscounts() {
    if (m_cart.isEmpty()) m_voucher.reset(); // ticket nuevo: sin vale
    for (SaleItem &it : m_cart) it.discount = it.manualDiscount >= 0 ? it.manualDiscount : customerDiscount(it);
    m_voucherAmount = PromotionRepository::apply(m_cart, PromotionRepository::activeOn(QDate::currentDate()), m_voucher);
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
    if (!product.active) { // el código de barras sigue existiendo aunque esté desactivado
        QMessageBox::warning(this, QObject::tr("Producto desactivado"), QObject::tr("\"%1\" está desactivado y no se puede vender.").arg(product.title));
        m_barcodeEdit->setFocus();
        return;
    }
    SaleItem item;
    item.productId = product.id;
    item.title = product.title;
    item.category = product.category;
    item.byWeight = product.soldByWeight;
    item.unitPrice = product.price;
    item.quantity = pieces; // escanear = 1 pieza, o las del prefijo "3*"
    // A granel siempre se pide el peso; por pieza solo con Shift+clic.
    if ((item.byWeight || askQuantity) && !askLineQuantity(item, item.byWeight ? 100 : 1)) {
        m_barcodeEdit->setFocus();
        return; // cancelar = no agregar
    }
    if (product.trackStock) {
        double before = 0; // lo que ya estaba en el ticket
        for (const SaleItem &line : std::as_const(m_cart))
            if (line.productId == product.id) before += line.quantity;
        const double left = product.stock - before - item.quantity;
        // Solo al cruzar el mínimo, no en cada pieza: ya bajo el mínimo no vuelve a interrumpir. Solo avisa: la venta sigue.
        if (left <= product.minStock && product.stock - before > product.minStock)
            QMessageBox::warning(this, QObject::tr("Inventario en mínimo crítico"),
                QObject::tr("\"%1\" está llegando a su mínimo crítico: con esta venta quedan %2 (mínimo: %3).\nSe agrega a la venta de todos modos.")
                    .arg(product.title).arg(left, 0, 'g', 6).arg(product.minStock, 0, 'g', 6));
    }
    // Mismo producto por pieza: se suma a su línea. No se juntan los pesados (cada pesada es una línea), los de la cuenta
    // de una mesa, ni una línea con descuento puesto a mano (F6), que se perdería al recalcularlo.
    int row = -1;
    for (int i = 0; i < m_cart.size() && !item.byWeight; ++i) {
        const SaleItem &line = m_cart[i];
        if (line.productId == item.productId && line.tableItemId < 0 && line.unitPrice == item.unitPrice
            && line.manualDiscount < 0)
            row = i;
    }
    if (row >= 0) {
        m_cart[row].quantity += item.quantity;
    } else {
        m_cart.append(item);
        row = m_cart.size() - 1;
    }
    refreshCartTable();
    m_cartTable->selectRow(row); // F4 y Supr actúan sobre lo último que entró
    m_barcodeEdit->setFocus();
}

bool SalesWidget::askLineQuantity(SaleItem &item, double initial) {
    // En pantalla todo es kg; por dentro la cantidad y el precio siguen en gramos.
    // QDialog armado aquí (no QInputDialog): así la fila del importe no depende de cómo arma Qt su ventana.
    QDialog dlg(this);
    dlg.setWindowTitle(item.byWeight ? QObject::tr("Peso") : QObject::tr("Cantidad"));
    auto *box = new QVBoxLayout(&dlg);
    auto *banner = new QLabel(&dlg);
    auto *qty = new QDoubleSpinBox(&dlg);
    qty->setCursor(Qt::PointingHandCursor);
    qty->setRange(item.byWeight ? 0.001 : 1, item.byWeight ? 100 : 9999); // 1 g a 100 kg
    qty->setDecimals(item.byWeight ? 3 : 0);
    qty->setAccessibleName(item.byWeight ? QObject::tr("Kg a vender") : QObject::tr("Piezas a vender"));
    const double scale = item.byWeight ? 1000 : 1;
    const auto product = ProductRepository::findById(item.productId);
    banner->setPixmap(productBanner(item.title,
                                    "$" + QString::number(item.unitPrice * scale, 'f', 2) + (item.byWeight ? QObject::tr(" /kg") : QObject::tr(" c/u")),
                                    product ? product->image : QByteArray(), dlg.font(), dlg.devicePixelRatioF()));
    banner->setAccessibleName(item.title);
    box->addWidget(banner, 0, Qt::AlignHCenter);
    auto *grid = new QGridLayout(); // etiquetas en una columna, campos en otra
    grid->addWidget(new QLabel(item.byWeight ? QObject::tr("Kg a vender:") : QObject::tr("Piezas a vender:"), &dlg), 0, 0);
    grid->addWidget(qty, 0, 1);
    grid->setColumnStretch(1, 1);
    box->addLayout(grid);

    // A granel: "Importe $" para cuando piden "$5 de…"; el campo de kg muestra cuánto servir.
    QDoubleSpinBox *money = nullptr;
    bool fromMoney = false, syncing = false;
    if (item.byWeight && item.unitPrice > 0) {
        money = new QDoubleSpinBox(&dlg);
        money->setCursor(Qt::PointingHandCursor);
        money->setPrefix("$ ");
        money->setDecimals(2);
        money->setRange(0.01, 100000 * item.unitPrice); // hasta 100 kg, como el campo de kg
        money->setAccessibleName(QObject::tr("Importe a cobrar"));
        grid->addWidget(new QLabel(QObject::tr("o Importe $:"), &dlg), 1, 0);
        grid->addWidget(money, 1, 1);
    }
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    buttons->button(QDialogButtonBox::Ok)->setText(QObject::tr("Aceptar (Enter)"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QObject::tr("Cancelar (Esc)"));
    box->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    connect(qty, &QDoubleSpinBox::valueChanged, &dlg, [&](double v) {
        if (!money || syncing) return;
        fromMoney = false;
        const QSignalBlocker block(money);
        money->setValue(v * 1000 * item.unitPrice);
    });
    if (money) connect(money, &QDoubleSpinBox::valueChanged, &dlg, [&](double m) {
        fromMoney = true;
        const double grams = m / item.unitPrice;
        syncing = true;
        qty->setValue(grams / 1000);
        syncing = false;
    });
    qty->setValue(initial / scale);
    if (money) {
        const QSignalBlocker block(money);
        money->setValue(initial * item.unitPrice);
    }
    qty->selectAll(); // como antes: se escribe encima del valor
    qty->setFocus();
    if (dlg.exec() != QDialog::Accepted) return false;
    // Desde el importe: gramos con decimales, para cobrar exactamente lo que pidió ($5.00, no $4.95).
    item.quantity = fromMoney ? money->value() / item.unitPrice
                  : item.byWeight ? qRound(qty->value() * 1000) : qRound(qty->value());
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
    if (askLineQuantity(item, item.quantity)
        && (item.quantity >= m_cart[row].quantity || Authorization::request(this, Perm::Cancelar, QObject::tr("Bajar la cantidad")))) {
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
        // ← →: con el buscador vacío (si no, mueven el cursor del texto) suben o bajan la línea elegida.
        // Con candado en cancelar (o sin el permiso), ← no hace nada: un diálogo a cada pieza estorbaría; queda el botón −.
        const bool canLower = canLowerFreely();
        if ((key->key() == Qt::Key_Right || (key->key() == Qt::Key_Left && canLower)) && m_barcodeEdit->text().isEmpty() && !m_cart.isEmpty()) {
            if (!key->isAutoRepeat()) { // la repetición del teclado se ignora: el ritmo lo pone m_holdTimer
                m_holdSign = key->key() == Qt::Key_Right ? 1 : -1;
                stepLine(m_holdSign);
                m_holdTimer->start(3000);
            }
            return true;
        }
        if (key->key() == Qt::Key_Delete && m_barcodeEdit->text().isEmpty()) {
            onRemoveSelected();
            return true;
        }
        if (key->key() == Qt::Key_Escape) { // con algo escrito, lo borra; ya vacío, cancela el ticket
            if (!m_barcodeEdit->text().isEmpty()) m_barcodeEdit->clear();
            else if (m_cancelBtn->isVisible()) m_cancelBtn->click();
            return true;
        }
    }
    if (watched == m_barcodeEdit && ((event->type() == QEvent::KeyRelease && !static_cast<QKeyEvent *>(event)->isAutoRepeat()
                                      && (static_cast<QKeyEvent *>(event)->key() == Qt::Key_Left || static_cast<QKeyEvent *>(event)->key() == Qt::Key_Right))
                                     || event->type() == QEvent::FocusOut)) // al abrir un diálogo no llega el soltar
        m_holdTimer->stop();
    return QWidget::eventFilter(watched, event);
}

// Bajar cantidad sin pedir autorización: tiene cancelar y sin candado.
bool SalesWidget::canLowerFreely() {
    const User &me = SessionManager::instance().currentUser();
    return me.has(Perm::Cancelar) && !me.needsAuthorization(Perm::Cancelar);
}

void SalesWidget::stepLine(int sign) {
    const int row = currentLine();
    if (row < 0 || m_cart[row].tableItemId >= 0) return m_holdTimer->stop(); // lo de una mesa viene de su cuenta
    SaleItem &item = m_cart[row];
    const double next = item.quantity + sign * (item.byWeight ? 100 : 1); // gramos o piezas
    if (next <= 0 || next > (item.byWeight ? 100000 : 9999)) return m_holdTimer->stop(); // mismos límites que F4; quitar es con Supr
    if (sign < 0 && !canLowerFreely()) return m_holdTimer->stop(); // ver eventFilter
    item.quantity = next;
    refreshCartTable();
    m_cartTable->selectRow(row);
}

void SalesWidget::refreshCartTable() {
    applyDiscounts();
    m_cartTable->setRowCount(m_cart.size());
    for (int i = 0; i < m_cart.size(); ++i) {
        const auto &item = m_cart[i];
        const QString qty = item.byWeight ? QString::number(item.quantity / 1000, 'f', 3) + QObject::tr(" kg") : QString::number(item.quantity, 'g', 6);
        // − cantidad +: piezas agregadas aquí. A granel se cambia con doble clic, F4 o ← →; lo de una mesa viene de su cuenta: solo se muestra.
        auto *stepper = new QWidget();
        auto *row = new QHBoxLayout(stepper);
        row->setContentsMargins(8, 0, 4, 0);
        row->setSpacing(2);
        QWidget *qtyLabel;
        if (item.tableItemId >= 0) {
            auto *label = new QLabel(qty);
            label->setAlignment(Qt::AlignCenter);
            qtyLabel = label;
        } else { // se ve como un campo de texto: al hacer clic se cambia (lo mismo que doble clic o F4)
            auto *field = new QPushButton(qty);
            field->setObjectName("qtyField");
            field->setFocusPolicy(Qt::NoFocus);
            field->setCursor(Qt::IBeamCursor);
            const bool canLower = canLowerFreely(); // si no, ← no baja (ver eventFilter)
            field->setToolTip(item.byWeight ? (canLower ? QObject::tr("Clic para cambiar el peso · ← → 100 g") : QObject::tr("Clic para cambiar el peso · → 100 g"))
                                            : (canLower ? QObject::tr("Clic para cambiar la cantidad · ← → una pieza") : QObject::tr("Clic para cambiar la cantidad · → una pieza")));
            field->setAccessibleName(item.byWeight ? QObject::tr("Peso de la línea") : QObject::tr("Cantidad de la línea"));
            connect(field, &QPushButton::clicked, this, [this, i] {
                m_cartTable->selectRow(i);
                onChangeQuantity();
            });
            qtyLabel = field;
        }
        qtyLabel->setMinimumWidth(item.byWeight ? 72 : 34);
        if (item.byWeight || item.tableItemId >= 0) {
            row->addWidget(qtyLabel);
        } else {
            for (int delta : {-1, 1}) {
                auto *b = new QToolButton();
                b->setObjectName("stepper");
                b->setText(delta < 0 ? "−" : "+");
                b->setAccessibleName(delta < 0 ? QObject::tr("Una pieza menos") : QObject::tr("Una pieza más"));
                b->setFocusPolicy(Qt::NoFocus);
                b->setCursor(Qt::PointingHandCursor);
                connect(b, &QToolButton::clicked, this, [this, i, delta] { stepQuantity(i, delta); });
                row->addWidget(b);
                if (delta < 0) row->addWidget(qtyLabel);
            }
        }
        m_cartTable->setCellWidget(i, 0, stepper);
        auto *name = new QTableWidgetItem(item.discount > 0 ? QString("%1   (−$%2)").arg(item.title).arg(item.discount, 0, 'f', 2) : item.title);
        name->setToolTip(QObject::tr("%1\n%2 c/u%3").arg(item.title,
                                                    item.byWeight ? "$" + QString::number(item.unitPrice * 1000, 'f', 2) + "/kg"
                                                                  : "$" + QString::number(item.unitPrice, 'f', 2),
                                                    item.discount > 0 ? QObject::tr("\nDescuento: $%1").arg(item.discount, 0, 'f', 2) : QString()));
        m_cartTable->setItem(i, 1, name);
        auto *amount = new QTableWidgetItem(QString("$%1").arg(item.subtotal(), 0, 'f', 2));
        amount->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_cartTable->setItem(i, 2, amount);
    }
    updateTotalLabel();
}

void SalesWidget::stepQuantity(int row, int delta) {
    if (row < 0 || row >= m_cart.size()) return;
    if (m_cart[row].quantity + delta <= 0) {
        m_cartTable->selectRow(row);
        return onRemoveSelected(); // − en la última pieza: quita la línea
    }
    if (delta < 0 && !Authorization::request(this, Perm::Cancelar, QObject::tr("Bajar la cantidad"))) return;
    m_cart[row].quantity += delta;
    refreshCartTable();
    m_cartTable->selectRow(row);
    m_barcodeEdit->setFocus();
}

void SalesWidget::loadCategories() {
    while (QLayoutItem *item = m_categoryRow->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    const QStringList categories = ProductRepository::categories();
    if (!categories.contains(m_category)) m_category.clear(); // la renombraron o ya no tiene productos
    int chipHeight = 0;
    for (const QString &name : QStringList{QString()} + categories) {
        auto *chip = new QPushButton(name.isEmpty() ? QObject::tr("Todos") : name);
        chip->setObjectName("chip");
        chip->setCheckable(true);
        chip->setChecked(name == m_category);
        chip->setFocusPolicy(Qt::NoFocus);
        chip->setCursor(Qt::PointingHandCursor);
        m_categories->addButton(chip);
        connect(chip, &QPushButton::clicked, this, [this, name] {
            m_category = name;
            loadProducts();
            m_barcodeEdit->setFocus();
        });
        m_categoryRow->addWidget(chip);
        chipHeight = qMax(chipHeight, chip->sizeHint().height()); // el layout aún no cuenta los chips nuevos: no son visibles todavía
    }
    m_categoryRow->addStretch();
    // Alto de los chips más el de la barra, por si aparece: así no tapa la mitad de los chips.
    m_categoryScroll->setFixedHeight(chipHeight + m_categoryScroll->horizontalScrollBar()->sizeHint().height());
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

bool SalesWidget::loadTable(const DiningTable &table, const QVector<TableItem> &items) {
    if (table.sessionId < 0 || items.isEmpty() || showOpenTicket(table.sessionId, -1)) return false;
    newTicket(); // si el actual está vacío, se usa ese
    setTableLines(table, items);
    return true;
}

void SalesWidget::refreshTables() {
    const bool restaurant = StoreConfigRepository::load().restaurant;
    m_tableRow->setVisible(restaurant);
    if (!restaurant) return;
    m_tableCombo->clear();
    m_tableCombo->addItem(QObject::tr("Elige la mesa…"), -1);
    for (const DiningTable &t : RestaurantRepository::tables())
        if (t.sessionId >= 0 && t.joinedToId < 0) m_tableCombo->addItem(t.name + " · " + t.waiterName, t.id);
    int index = 0;
    for (int i = 1; i < m_tableCombo->count(); ++i)
        if (const auto t = RestaurantRepository::table(m_tableCombo->itemData(i).toInt()); t && t->sessionId == m_tableSession) index = i;
    m_tableCombo->setCurrentIndex(index);
}

void SalesWidget::setTableLines(const DiningTable &table, const QVector<TableItem> &items) {
    m_cart.erase(std::remove_if(m_cart.begin(), m_cart.end(), [](const SaleItem &s) { return s.tableItemId >= 0; }), m_cart.end());
    for (const TableItem &it : items) {
        SaleItem s;
        s.tableItemId = it.id;
        s.productId = it.productId;
        s.title = it.title;
        s.quantity = it.quantity;
        s.unitPrice = it.unitPrice;
        s.diner = it.diner;
        if (const auto p = ProductRepository::findById(it.productId)) s.category = p->category;
        m_cart.append(s);
    }
    m_tableSession = table.sessionId;
    m_tableName = table.name;
    // Se identificó con su número en el menú web: queda en el ticket sin que el cajero lo elija (uno elegido aquí manda).
    // Toda la cuenta de una vez: su descuento va a todo. Cuentas separadas: solo a lo que pidió desde su teléfono,
    // y si en este cobro no hay nada suyo, no sale en el ticket.
    if (m_customer.id < 0 && table.customerId >= 0) {
        const bool together = !RestaurantRepository::anyPaid(table.sessionId)
                              && items.size() == RestaurantRepository::items(table.sessionId).size();
        const QString only = together ? QString() : table.customerDiner;
        const bool hasMine = only.isEmpty() || std::any_of(items.begin(), items.end(), [&](const TableItem &it) { return it.diner == only; });
        if (const auto c = CustomerRepository::find(table.customerId); c && hasMine) setCustomer(*c, only);
    }
    refreshCartTable();
    if (StoreConfigRepository::load().restaurant) refreshTables();
}

void SalesWidget::updateTotalLabel() {
    double total = 0;
    for (const auto &it : m_cart) total += it.subtotal();
    double discount = 0;
    for (const auto &it : m_cart) discount += it.discount;
    m_subtotalLabel->setText((discount > 0 ? QObject::tr("Subtotal $%1   ·   Descuento −$%2").arg(total + discount, 0, 'f', 2).arg(discount, 0, 'f', 2)
                                           : QObject::tr("Subtotal $%1").arg(total, 0, 'f', 2))
                             + (m_voucher ? QObject::tr("   ·   Vale %1: −$%2").arg(m_voucher->code).arg(m_voucherAmount, 0, 'f', 2) : QString()));
    m_totalLabel->setText(QString("$%1").arg(total, 0, 'f', 2));
    m_chargeBtn->setText(QObject::tr("Cobrar (F12)  $%1").arg(total, 0, 'f', 2));
    m_ticketTitle->setText(m_tableSession >= 0 && !m_tableName.isEmpty() ? m_tableName
                           : m_orderId >= 0                             ? QObject::tr("Pedido %1").arg(m_orderId)
                                                                        : QObject::tr("Ticket"));
    m_orderBtn->setVisible(m_customer.id >= 0 && m_tableSession < 0 && m_orderId < 0); // un pedido se crea con un cliente
    refreshTabs();
}

bool SalesWidget::hasPendingSale() const {
    return !m_cart.isEmpty() || m_tickets.size() > 1; // los que esperan nunca están vacíos (ver switchTicket)
}

SalesWidget::Ticket SalesWidget::currentTicket() const {
    return {m_tickets[m_current].number, m_cart, m_customer, m_customerDiner, m_tableSession, m_tableName, m_orderId, m_voucher};
}

void SalesWidget::newTicket() {
    if (!m_cart.isEmpty()) {
        Ticket t;
        while (std::any_of(m_tickets.cbegin(), m_tickets.cend(), [&](const Ticket &o) { return o.number == t.number; })) ++t.number;
        m_tickets.append(t);
        switchTicket(m_tickets.size() - 1);
    }
    m_barcodeEdit->setFocus();
}

void SalesWidget::switchTicket(int index) {
    if (index < 0 || index >= m_tickets.size() || index == m_current) return;
    m_holdTimer->stop();
    if (m_cart.isEmpty()) {
        m_tickets.remove(m_current);
        if (index > m_current) --index;
    } else {
        m_tickets[m_current] = currentTicket();
    }
    m_current = index;
    const Ticket t = m_tickets[index];
    m_cart = t.cart;
    m_tableSession = t.tableSession;
    m_tableName = t.tableName;
    m_orderId = t.orderId;
    m_voucher = t.voucher;
    m_cartTable->setCurrentCell(-1, -1); // la línea elegida era del otro ticket
    setCustomer(t.customer, t.customerDiner); // recalcula descuentos y repinta
    refreshTables();
    m_barcodeEdit->setFocus();
}

bool SalesWidget::showOpenTicket(int tableSession, int orderId) {
    for (int i = 0; i < m_tickets.size(); ++i) {
        const Ticket t = i == m_current ? currentTicket() : m_tickets[i];
        if (t.cart.isEmpty() || !((tableSession >= 0 && t.tableSession == tableSession) || (orderId >= 0 && t.orderId == orderId))) continue;
        switchTicket(i);
        return true;
    }
    return false;
}

void SalesWidget::refreshTabs() {
    const QSignalBlocker block(m_tabs); // aquí solo se pinta: no es el usuario cambiando de ticket
    while (m_tabs->count() > m_tickets.size()) m_tabs->removeTab(m_tabs->count() - 1);
    while (m_tabs->count() < m_tickets.size()) m_tabs->addTab(QString());
    for (int i = 0; i < m_tickets.size(); ++i) {
        const Ticket t = i == m_current ? currentTicket() : m_tickets[i];
        double total = 0;
        for (const SaleItem &it : t.cart) total += it.subtotal();
        const QString name = t.tableSession >= 0 && !t.tableName.isEmpty() ? t.tableName
                             : t.orderId >= 0                               ? QObject::tr("Pedido %1").arg(t.orderId)
                             : t.customer.id >= 0                           ? t.customer.name
                                                                            : QObject::tr("Ticket %1").arg(t.number);
        m_tabs->setTabText(i, m_tabs->fontMetrics().elidedText(name, Qt::ElideRight, 110).replace('&', "&&"));
        m_tabs->setTabToolTip(i, QString("%1 · $%2").arg(name.toHtmlEscaped()).arg(total, 0, 'f', 2));
    }
    m_tabs->setCurrentIndex(m_current);
    m_tabs->setVisible(m_tickets.size() > 1);
}

void SalesWidget::onRemoveSelected() {
    const int row = currentLine();
    if (row < 0) return;
    if (!Authorization::request(this, Perm::Cancelar, QObject::tr("Quitar un producto"))) return m_barcodeEdit->setFocus();
    m_cart.remove(row);
    if (m_cart.isEmpty()) m_tableSession = -1; // ya no se cobra esa mesa
    refreshCartTable();
    if (m_tableRow->isVisible() && m_tableSession < 0) refreshTables();
    if (!m_cart.isEmpty()) m_cartTable->selectRow(qMin(row, int(m_cart.size()) - 1));
    m_barcodeEdit->setFocus();
}

void SalesWidget::onApplyLineDiscount() {
    const int row = currentLine();
    if (row < 0) return;
    if (!Authorization::request(this, Perm::Descuentos, QObject::tr("Dar un descuento"))) return m_barcodeEdit->setFocus();

    bool ok;
    double discount = QInputDialog::getDouble(this, QObject::tr("Descuento"), QObject::tr("Monto de descuento para esta línea:"),
                                                m_cart[row].discount, 0, 999999, 2, &ok);
    if (ok) {
        m_cart[row].manualDiscount = discount; // manda sobre cliente y promociones
        refreshCartTable();
        m_cartTable->selectRow(row);
    }
    m_barcodeEdit->setFocus();
}

void SalesWidget::onFinishSale() {
    const auto refocus = qScopeGuard([this] { m_barcodeEdit->setFocus(); }); // cobrado o cancelado: a escanear
    if (m_cart.isEmpty()) {
        QMessageBox::information(this, QObject::tr("Carrito vacío"), QObject::tr("Agrega al menos un producto antes de cobrar."));
        return;
    }
    // Después de un corte la caja queda cerrada: para cobrar hay que abrirla contando el dinero.
    if (!SaleRepository::isDrawerOpen() && !CashCutWidget::openDrawer(this)) return;
    if (!Authorization::request(this, Perm::Ventas, QObject::tr("Cobrar una venta"))) return;
    // El pedido se marca cobrado en la central: con la venta guardada solo en esta caja quedaría pendiente.
    if (m_orderId >= 0 && (DatabaseManager::instance().db(), DatabaseManager::instance().isOffline())) {
        QMessageBox::information(this, QObject::tr("Pedido"), QObject::tr("Sin conexión con la base central: cobra el pedido cuando vuelva la conexión."));
        return;
    }
    if (StoreConfigRepository::load().restaurant && m_tableSession < 0) {
        QMessageBox::information(this, QObject::tr("Mesa"), QObject::tr("Elige la mesa de este ticket antes de cobrar."));
        return m_tableCombo->setFocus();
    }

    double due = 0;
    for (const auto &it : m_cart) due += it.subtotal();
    // Ventana de cobro: un botón por medio, en dos columnas. "Mixto" abre aquí mismo cuánto va con cada medio.
    QDialog ask(this);
    ask.setWindowTitle(QObject::tr("Cobrar"));
    auto *askLayout = new QVBoxLayout(&ask);
    auto *totalLabel = new QLabel(QObject::tr("Total a cobrar: $%1").arg(due, 0, 'f', 2));
    QFont totalFont = totalLabel->font();
    totalFont.setPointSizeF(totalFont.pointSizeF() * 1.6);
    totalFont.setBold(true);
    totalLabel->setFont(totalFont);
    totalLabel->setAlignment(Qt::AlignCenter);
    askLayout->addWidget(totalLabel);
    askLayout->addWidget(new QLabel(QObject::tr("¿Cómo paga el cliente?")));
    QString method; // vacío = canceló
    auto *grid = new QGridLayout();
    auto methodButton = [&](const QString &key, const QString &text, Qt::Key shortcut, int row, int col) {
        auto *b = new QPushButton(text);
        b->setMinimumHeight(48);
        b->setShortcut(shortcut);
        b->setAutoDefault(false);
        grid->addWidget(b, row, col);
        connect(b, &QPushButton::clicked, &ask, [&ask, &method, key] { method = key; ask.accept(); });
        return b;
    };
    QPushButton *cashBtn = methodButton("efectivo", QObject::tr("Efectivo (E / Enter)"), Qt::Key_E, 0, 0);
    cashBtn->setIcon(Theme::icon("cash-register"));
    cashBtn->setDefault(true);
    methodButton("tarjeta", QObject::tr("Tarjeta (T)"), Qt::Key_T, 0, 1);
    methodButton("transferencia", QObject::tr("Transferencia / QR (Q)"), Qt::Key_Q, 1, 0);
    methodButton("vales", QObject::tr("Vales (V)"), Qt::Key_V, 1, 1);
    auto *mixedBtn = new QPushButton(QObject::tr("Mixto (M)"));
    mixedBtn->setMinimumHeight(48);
    mixedBtn->setShortcut(Qt::Key_M);
    mixedBtn->setAutoDefault(false);
    mixedBtn->setCheckable(true);
    grid->addWidget(mixedBtn, 2, 0, 1, 2);
    askLayout->addLayout(grid);

    // Pago mixto: se marca cada medio que usa el cliente y cuánto; lo que falte es efectivo.
    auto *mixedBox = new QGroupBox(QObject::tr("Pago mixto: ¿cuánto paga con cada medio?"));
    auto *mixedForm = new QFormLayout(mixedBox);
    struct Part { QCheckBox *check; QDoubleSpinBox *spin; };
    QVector<Part> parts;
    for (const QString &name : {QObject::tr("Tarjeta"), QObject::tr("Transferencia"), QObject::tr("Vales")}) {
        auto *check = new QCheckBox(name);
        auto *spin = new QDoubleSpinBox();
        spin->setCursor(Qt::PointingHandCursor);
        spin->setRange(0, due);
        spin->setDecimals(2);
        spin->setPrefix("$ ");
        spin->setEnabled(false);
        spin->setAccessibleName(QObject::tr("Monto con %1").arg(name));
        mixedForm->addRow(check, spin);
        parts.append({check, spin});
    }
    auto *restLabel = new QLabel();
    mixedForm->addRow(restLabel);
    auto *mixedOk = new QPushButton(QObject::tr("Continuar (Enter)"));
    mixedOk->setAutoDefault(false);
    mixedForm->addRow(mixedOk);
    mixedBox->setVisible(false);
    askLayout->addWidget(mixedBox);
    auto partsSum = [&parts] {
        double sum = 0;
        for (const Part &p : parts) sum += p.spin->value();
        return sum;
    };
    auto updateRest = [&] {
        const double rest = due - partsSum();
        restLabel->setText(rest > -0.005 ? QObject::tr("En efectivo (el resto): $%1").arg(qMax(0.0, rest), 0, 'f', 2)
                                         : QObject::tr("Se pasa del total por $%1").arg(-rest, 0, 'f', 2));
        mixedOk->setEnabled(rest > -0.005 && partsSum() >= 0.005);
    };
    for (const Part &part : parts) {
        connect(part.check, &QCheckBox::toggled, &ask, [&, part](bool on) {
            part.spin->setEnabled(on);
            part.spin->setValue(on ? qMax(0.0, due - partsSum()) : 0); // al marcarlo propone lo que falta
            if (on) part.spin->setFocus(), part.spin->selectAll();
        });
        connect(part.spin, &QDoubleSpinBox::valueChanged, &ask, updateRest);
    }
    updateRest();
    connect(mixedBtn, &QPushButton::toggled, &ask, [&](bool on) {
        if (on && due < 0.02) {
            mixedBtn->setChecked(false);
            QMessageBox::information(&ask, QObject::tr("Pago mixto"), QObject::tr("El total es muy chico para dividirlo; cóbralo con un solo medio."));
            return;
        }
        mixedBox->setVisible(on);
        cashBtn->setDefault(!on); // Enter: efectivo, o continuar con el mixto
        mixedOk->setDefault(on);
        if (on) parts[0].check->setFocus();
        ask.adjustSize();
    });
    connect(mixedOk, &QPushButton::clicked, &ask, [&] { method = "mixto"; ask.accept(); });
    auto *cancelBtn = new QPushButton(QObject::tr("Cancelar (Esc)"));
    cancelBtn->setAutoDefault(false);
    connect(cancelBtn, &QPushButton::clicked, &ask, &QDialog::reject);
    auto *cancelRow = new QHBoxLayout();
    cancelRow->addStretch();
    cancelRow->addWidget(cancelBtn);
    askLayout->addLayout(cancelRow);
    askLayout->setSizeConstraint(QLayout::SetFixedSize); // se encoge al cerrar el mixto
    if (ask.exec() != QDialog::Accepted || method.isEmpty()) return;

    double cardPart = 0, valePart = 0, transferPart = 0;
    if (method == "mixto") {
        cardPart = parts[0].spin->value();
        transferPart = parts[1].spin->value();
        valePart = parts[2].spin->value();
    }

    // CLABE y/o QR estático de CoDi: el cliente teclea el monto en su app; aquí solo se confirma que llegó.
    const double toTransfer = method == "transferencia" ? due : transferPart;
    if (toTransfer > 0 && !confirmTransfer(this, toTransfer, StoreConfigRepository::load())) return;
    if (method == "vales") {
        // Vales externos (despensa, gobierno, otras tiendas): no dan cambio; si no alcanzan, el resto va en efectivo.
        QInputDialog dlg(this);
        dlg.setWindowTitle(QObject::tr("Pago con vales"));
        dlg.setInputMode(QInputDialog::DoubleInput);
        dlg.setDoubleRange(0.01, 999999);
        dlg.setDoubleDecimals(2);
        dlg.setOkButtonText(QObject::tr("Aceptar (Enter)"));
        dlg.setCancelButtonText(QObject::tr("Cancelar (Esc)"));
        auto text = [due](double vales) {
            return QObject::tr("Total: $%1\n\n%2\n\n¿Cuánto suman los vales que entrega el cliente?")
                .arg(due, 0, 'f', 2)
                .arg(vales < due ? QObject::tr("Resta en efectivo: $%1").arg(due - vales, 0, 'f', 2)
                                 : QObject::tr("Sobran $%1: los vales no dan cambio").arg(vales - due, 0, 'f', 2));
        };
        dlg.setDoubleValue(due);
        dlg.setLabelText(text(due));
        connect(&dlg, &QInputDialog::doubleValueChanged, &dlg, [&](double v) { dlg.setLabelText(text(v)); });
        if (dlg.exec() != QDialog::Accepted) return;
        const double given = dlg.doubleValue();
        if (given - due >= 0.005
            && QMessageBox::question(this, QObject::tr("Pago con vales"),
                                     QObject::tr("Los vales suman $%1, $%2 más que el total, y no dan cambio. ¿Cobrar así?")
                                         .arg(given, 0, 'f', 2).arg(given - due, 0, 'f', 2)) != QMessageBox::Yes)
            return;
        valePart = qMin(given, due);
    }

    // Efectivo (o su parte en un mixto): con cuánto paga el cliente y cuánto cambio se le da.
    const double cashDue = method == "tarjeta" || method == "transferencia" ? 0 : qRound((due - cardPart - valePart - transferPart) * 100) / 100.0;
    double received = cashDue;
    if (cashDue > 0) {
        QInputDialog dlg(this);
        dlg.setWindowTitle(QObject::tr("Pago en efectivo"));
        dlg.setInputMode(QInputDialog::DoubleInput);
        dlg.setDoubleRange(cashDue, 999999); // menos de lo que se debe no alcanza
        dlg.setDoubleDecimals(2);
        dlg.setDoubleValue(cashDue);
        dlg.setOkButtonText(QObject::tr("Cobrar (Enter)"));
        dlg.setCancelButtonText(QObject::tr("Cancelar (Esc)"));
        auto text = [cashDue](double paid) {
            return QObject::tr("A pagar en efectivo: $%1\n\nCambio: $%2\n\n¿Con cuánto paga el cliente?")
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
    sale.paymentMethod = method;
    sale.cardAmount = cardPart; // tarjeta o transferencia completas: el repositorio pone el total
    sale.valeAmount = valePart;
    sale.transferAmount = transferPart;
    sale.cashReceived = received;
    if (m_voucher) sale.voucherCode = m_voucher->code;
    const auto voucher = m_voucher; // vaciar el carrito lo quita

    if (m_customer.id >= 0) {
        sale.customerName = m_customer.name;
        sale.customerRfc = m_customer.rfc;
        sale.customerNumber = m_customer.number;
    }
    // Vacía el carrito antes de los diálogos: lo que llegue del teléfono mientras tanto es del siguiente cliente.
    sale.items = std::exchange(m_cart, {});
    refreshCartTable();

    if (!SaleRepository::create(sale)) {
        m_cart = sale.items + m_cart;
        const auto again = voucher ? PromotionRepository::findVoucher(voucher->code) : std::nullopt;
        if (again && !again->usedAt.isValid()) m_voucher = again; // la falla fue otra: el vale sigue puesto
        refreshCartTable();
        QMessageBox::critical(this, QObject::tr("Error"),
                              voucher && !m_voucher ? QObject::tr("No se pudo registrar la venta: el vale %1 ya se usó en otra caja o no hay conexión. "
                                                                  "Se quitó del ticket; vuelve a cobrar.").arg(voucher->code)
                                                    : QObject::tr("No se pudo registrar la venta."));
        return;
    }

    TelegramService::notify("ventas", QObject::tr("*Venta*\nNúmero: %1\nVendedor: %2\nTotal: $%3\nPago: %4\nProductos: %5")
                                          .arg(sale.pending ? QObject::tr("pendiente (sin conexión)") : QString("#%1").arg(sale.id), sale.sellerName,
                                               QString::number(sale.total(), 'f', 2), SaleSearchDialog::paymentLabel(sale.paymentMethod), productList(sale.items)));

    // Avisa al admin de lo que esta venta dejó en su mínimo crítico (una vez por producto, al cruzarlo).
    QHash<int, double> sold;
    for (const SaleItem &it : sale.items) {
        if (it.productId <= 0) continue;
        sold[it.productId] += it.quantity;
        for (const ProductComponent &c : ProductRepository::components(it.productId)) sold[c.productId] += it.quantity * c.quantity; // compuesto: también bajan
    }
    for (auto it = sold.cbegin(); it != sold.cend(); ++it)
        if (const auto p = ProductRepository::findById(it.key()); p && p->trackStock && p->stock <= p->minStock && p->stock + it.value() > p->minStock)
            TelegramService::notifyLowStock(*p);

    if (m_orderId >= 0 && !OrderRepository::complete(std::exchange(m_orderId, -1), sale.id))
        QMessageBox::warning(this, QObject::tr("Pedido"), QObject::tr("La venta se registró, pero el pedido no se pudo marcar como completado. Revisa en Pedidos."));
    m_orderId = -1;
    setCustomer({}); // el siguiente cobro empieza sin cliente
    if (m_tableSession >= 0) {
        QVector<int> paid;
        QVector<TableItem> extra; // agregado aquí, en caja: se suma a la cuenta de la mesa y se paga en esta venta
        for (const SaleItem &it : sale.items)
            if (it.tableItemId >= 0) paid.append(it.tableItemId);
            else extra.append({-1, it.productId, it.title, it.quantity, it.unitPrice, QString()});
        QSet<int> before;
        for (const TableItem &it : RestaurantRepository::items(m_tableSession)) before.insert(it.id);
        if (!extra.isEmpty() && RestaurantRepository::addItems(m_tableSession, extra))
            for (const TableItem &it : RestaurantRepository::items(m_tableSession))
                if (!before.contains(it.id)) paid.append(it.id);
        if (!RestaurantRepository::pay(std::exchange(m_tableSession, -1), paid, sale.id))
            QMessageBox::warning(this, QObject::tr("Mesa"), QObject::tr("La venta se registró, pero no se pudo descontar de la cuenta de la mesa. Revisa en Mesas."));
        refreshTables();
    }
    // Antes del ticket: el cajero necesita dar el cambio aunque la impresión falle o pregunte.
    if (cashDue > 0 && QSettings().value("ticket/drawer").toBool() && !TicketPrinter::openDrawer())
        QMessageBox::warning(this, QObject::tr("Cajón de dinero"), QObject::tr("La venta se registró, pero no se pudo abrir el cajón. Revisa la impresora en Configuración."));
    TicketPrinter::printSaleTicket(sale, cfg, this);
    const double change = received - cashDue;
    QMessageBox::information(this, QObject::tr("Venta completada"),
                             change >= 0.005 ? QObject::tr("La venta se registró correctamente.\n\nCambio a entregar: $%1").arg(change, 0, 'f', 2)
                                             : QObject::tr("La venta se registró correctamente."));
}

void SalesWidget::onReprint() {
    SaleSearchDialog dlg(this, true);
    if (dlg.exec() == QDialog::Accepted
        && Authorization::request(this, Perm::Reimprimir, QObject::tr("Reimprimir el ticket #%1").arg(dlg.saleId()))) {
        Sale sale = dlg.sale();
        sale.reprint = true;
        TicketPrinter::printSaleTicket(sale, StoreConfigRepository::load(), this);
        TelegramService::notify("reimpresiones", QObject::tr("*Ticket reimpreso*\nVenta: #%1\nTotal: $%2\nLo reimprimió: %3")
                                                     .arg(QString::number(sale.id), QString::number(sale.total(), 'f', 2),
                                                          SessionManager::instance().currentUser().fullName));
    }
    m_barcodeEdit->setFocus();
}

double SalesWidget::customerDiscount(const SaleItem &item) const {
    if (!m_customerDiner.isEmpty() && item.diner != m_customerDiner) return 0; // cuenta separada: no es lo suyo
    return qRound(item.quantity * item.unitPrice * m_customer.discount) / 100.0; // % del importe, a centavos
}

void SalesWidget::setCustomer(const Customer &customer, const QString &onlyDiner) {
    m_customer = customer;
    m_customerDiner = customer.id < 0 ? QString() : onlyDiner;
    const QString text = customer.id < 0 ? QObject::tr("Cliente (F7): público en general")
                                         : QObject::tr("Cliente (F7): %1 (%2 % desc.%3)").arg(customer.name).arg(customer.discount, 0, 'g', 4)
                                               .arg(m_customerDiner.isEmpty() ? QString() : QObject::tr(" solo en lo de ") + m_customerDiner);
    m_customerBtn->ensurePolished(); // mide con las negritas del estilo
    m_customerBtn->setText(m_customerBtn->fontMetrics().elidedText(text, Qt::ElideRight, 310).replace('&', "&&"));
    m_customerBtn->setToolTip(text.toHtmlEscaped() + "<br>" + QObject::tr("Elegir cliente: su descuento se aplica a cada producto del ticket"));
    refreshCartTable();
}

void SalesWidget::onChooseCustomer() {
    const QVector<Customer> customers = CustomerRepository::all();
    QStringList names{QObject::tr("Público en general (sin descuento)")};
    for (const Customer &c : customers)
        names << QString("%1%2 · %3 · %4 %").arg(c.number.isEmpty() ? QString() : c.number + " · ", c.name, c.phone).arg(c.discount, 0, 'g', 4);
    bool ok = false;
    const QString chosen = QInputDialog::getItem(this, QObject::tr("Cliente"), QObject::tr("Elige al cliente (al cambiarlo se recalculan los descuentos del ticket):"),
                                                 names, 0, false, &ok);
    if (!ok) return;
    const int index = names.indexOf(chosen) - 1;
    setCustomer(index >= 0 ? customers[index] : Customer{});
    m_barcodeEdit->setFocus();
}

void SalesWidget::onCreateOrder() {
    if (!m_orderBtn->isVisible()) return; // F8 sin cliente, o con una mesa o un pedido en el ticket
    if (m_voucher) {
        QMessageBox::information(this, QObject::tr("Crear pedido"), QObject::tr("Quita el vale del ticket antes de crear el pedido: el vale se usa al cobrar."));
        return;
    }
    QDialog dlg(this);
    dlg.setWindowTitle(QObject::tr("Crear pedido"));
    auto *layout = new QVBoxLayout(&dlg);
    auto *who = new QLabel(QObject::tr("Pedido de %1").arg(m_customer.name));
    who->setObjectName("panelTitle");
    layout->addWidget(who);

    // Lo que ya está en el ticket.
    double ticketTotal = 0;
    QStringList lines;
    for (const SaleItem &it : m_cart) {
        ticketTotal += it.subtotal();
        lines << QObject::tr("%1 × %2 — $%3")
                     .arg(it.byWeight ? QObject::tr("%1 kg").arg(it.quantity / 1000, 0, 'f', 3) : QString::number(it.quantity, 'g', 6), it.title)
                     .arg(it.subtotal(), 0, 'f', 2);
    }
    auto *ticket = new QLabel(lines.isEmpty() ? QObject::tr("El ticket está vacío: agrega abajo lo que pide el cliente.")
                                              : QObject::tr("Del ticket:\n%1").arg(lines.join('\n')));
    ticket->setObjectName("hint");
    ticket->setWordWrap(true);
    // El ticket y los personalizados se desplazan: con muchos, los campos conservan su alto y los botones no se salen.
    auto *scroll = new QScrollArea();
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *content = new QWidget();
    auto *contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(0, 0, 8, 0); // aire para la barra
    contentLayout->addWidget(ticket);
    scroll->setWidget(content);
    layout->addWidget(scroll, 1);

    // Productos personalizados: lo que el cliente quiere y no está registrado. Precio 0 = por acordar.
    auto *box = new QGroupBox(QObject::tr("Productos personalizados (lo que no está registrado)"));
    auto *rows = new QVBoxLayout(box);
    rows->setSpacing(18);
    struct Row { QWidget *widget; QLineEdit *name; QPlainTextEdit *details; QSpinBox *qty; QDoubleSpinBox *price; };
    QList<Row> custom;
    auto *summary = new QLabel();
    summary->setWordWrap(true);
    const auto update = [&] {
        double total = ticketTotal;
        bool quote = false;
        for (const Row &r : custom) {
            total += r.qty->value() * r.price->value();
            quote = quote || r.price->value() < 0.005;
        }
        summary->setText(quote ? QObject::tr("Se guardará e imprimirá como <b>COTIZACIÓN</b>: hay precios por acordar. Total estimado: $%1").arg(total, 0, 'f', 2)
                               : QObject::tr("Se guardará e imprimirá como <b>PEDIDO</b>. Total: $%1").arg(total, 0, 'f', 2));
    };
    const auto addRow = [&] {
        auto *w = new QWidget();
        auto *grid = new QGridLayout(w);
        grid->setContentsMargins(0, 4, 0, 4);
        grid->setSpacing(10);
        Row r{w, new QLineEdit(), new QPlainTextEdit(), new QSpinBox(), new QDoubleSpinBox()};
        r.name->setPlaceholderText(QObject::tr("Qué es (p. ej. pastel de 3 pisos)"));
        r.name->setAccessibleName(QObject::tr("Producto personalizado"));
        r.details->setPlaceholderText(QObject::tr("Requerimientos del cliente: medidas, colores, sabor, fecha de entrega…"));
        r.details->setFixedHeight(96); // unas 4 líneas
        r.details->setTabChangesFocus(true);
        r.details->setAccessibleName(QObject::tr("Requerimientos del cliente"));
        r.qty->setRange(1, 9999);
        r.qty->setSuffix(QObject::tr(" pzas"));
        r.qty->setCursor(Qt::PointingHandCursor);
        r.qty->setAccessibleName(QObject::tr("Cantidad"));
        r.price->setRange(0, 999999);
        r.price->setDecimals(2);
        r.price->setPrefix("$ ");
        r.price->setSpecialValueText(QObject::tr("Precio por acordar")); // 0
        r.price->setCursor(Qt::PointingHandCursor);
        r.price->setToolTip(QObject::tr("Precio por pieza. Déjalo en 0 si aún no se acuerda: se imprime como cotización"));
        r.price->setAccessibleName(QObject::tr("Precio por pieza"));
        auto *remove = new QPushButton();
        Theme::makeDanger(remove);
        remove->setToolTip(QObject::tr("Quitar este producto personalizado"));
        grid->addWidget(r.name, 0, 0);
        grid->addWidget(r.qty, 0, 1);
        grid->addWidget(r.price, 0, 2);
        grid->addWidget(remove, 0, 3);
        grid->addWidget(r.details, 1, 0, 1, 4);
        grid->setColumnStretch(0, 1);
        rows->addWidget(w);
        custom.append(r);
        connect(r.qty, &QSpinBox::valueChanged, &dlg, update);
        connect(r.price, &QDoubleSpinBox::valueChanged, &dlg, update);
        connect(remove, &QPushButton::clicked, &dlg, [&, w] {
            custom.removeIf([w](const Row &x) { return x.widget == w; });
            w->deleteLater();
            update();
        });
        r.name->setFocus();
        update();
        QTimer::singleShot(50, w, [scroll, w] { scroll->ensureWidgetVisible(w); }); // con pausa: ya con su lugar en la lista
    };
    auto *addBtn = new QPushButton(Theme::icon("plus"), QObject::tr("Agregar producto personalizado"));
    connect(addBtn, &QPushButton::clicked, &dlg, addRow);
    contentLayout->addWidget(box);
    contentLayout->addStretch();
    layout->addWidget(addBtn, 0, Qt::AlignLeft);
    layout->addWidget(summary);
    if (m_cart.isEmpty()) addRow();
    update();

    auto *buttons = new QDialogButtonBox();
    auto *saveBtn = buttons->addButton(QObject::tr("Guardar e imprimir"), QDialogButtonBox::AcceptRole);
    saveBtn->setObjectName("primary");
    buttons->addButton(QObject::tr("Cancelar (Esc)"), QDialogButtonBox::RejectRole);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, [&] {
        for (const Row &r : custom)
            if (r.name->text().trimmed().isEmpty()) {
                QMessageBox::information(&dlg, QObject::tr("Crear pedido"), QObject::tr("Escribe qué es cada producto personalizado, o quítalo."));
                return r.name->setFocus();
            }
        if (m_cart.isEmpty() && custom.isEmpty())
            return void(QMessageBox::information(&dlg, QObject::tr("Crear pedido"), QObject::tr("Agrega al menos un producto al pedido.")));
        dlg.accept();
    });
    const QSize app = window()->size();
    dlg.resize(qBound(640, app.width() * 3 / 4, 1000), qBound(480, app.height() * 3 / 4, 760));
    if (dlg.exec() != QDialog::Accepted) return m_barcodeEdit->setFocus();

    const User &me = SessionManager::instance().currentUser();
    Order order;
    order.createdAt = QDateTime::currentDateTime();
    order.userId = me.id;
    order.sellerName = me.fullName;
    order.customerId = m_customer.id;
    order.customerName = m_customer.name;
    order.customerPhone = m_customer.phone;
    for (const SaleItem &it : m_cart)
        order.items.append({-1, it.productId, it.title, QString(), it.quantity, it.unitPrice, it.discount, it.byWeight});
    for (const Row &r : custom)
        order.items.append({-1, -1, r.name->text().trimmed(), r.details->toPlainText().simplified(), double(r.qty->value()), r.price->value(), 0, false});
    if (!OrderRepository::create(order)) {
        QMessageBox::critical(this, QObject::tr("Crear pedido"), QObject::tr("No se pudo guardar el pedido. Los pedidos necesitan la conexión con la base central; inténtalo de nuevo."));
        return m_barcodeEdit->setFocus();
    }
    TelegramService::notify("pedidos", QObject::tr("*%1 #%2*\nCliente: %3\nTotal: $%4\nAtendió: %5")
                                           .arg(order.isQuote() ? QObject::tr("Cotización") : QObject::tr("Pedido"), QString::number(order.id), order.customerName,
                                                QString::number(order.total(), 'f', 2), order.sellerName));
    m_cart.clear();
    setCustomer({}); // también repinta
    TicketPrinter::printOrder(order, StoreConfigRepository::load(), this);
    QMessageBox::information(this, QObject::tr("Crear pedido"),
                             (order.isQuote() ? QObject::tr("Cotización guardada con el folio %1.") : QObject::tr("Pedido guardado con el folio %1.")).arg(order.id)
                                 + QObject::tr("\n\nLo encuentras en Pedidos, donde se cobra cuando el cliente pague."));
    m_barcodeEdit->setFocus();
}

bool SalesWidget::loadOrder(const Order &order) {
    if (showOpenTicket(-1, order.id)) return false;
    newTicket(); // si el actual está vacío, se usa ese
    for (const OrderItem &it : order.items) {
        SaleItem s;
        s.productId = it.productId;
        s.title = it.details.isEmpty() ? it.title : QString("%1 (%2)").arg(it.title, it.details); // así sale en el ticket
        s.quantity = it.quantity;
        s.unitPrice = it.unitPrice;
        s.byWeight = it.byWeight;
        if (const auto p = it.productId > 0 ? ProductRepository::findById(it.productId) : std::nullopt) s.category = p->category;
        m_cart.append(s);
    }
    m_orderId = order.id;
    const auto customer = order.customerId >= 0 ? CustomerRepository::find(order.customerId) : std::nullopt;
    setCustomer(customer.value_or(Customer{})); // recalcula descuentos y repinta
    m_barcodeEdit->setFocus();
    return true;
}
