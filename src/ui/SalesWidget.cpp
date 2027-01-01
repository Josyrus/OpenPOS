#include "../services/include/BarcodeGenerator.h"
#include "include/Theme.h"
#include "include/Motion.h"
#include "include/SalesWidget.h"
#include "include/TransferDialog.h"
#include "include/PointDialog.h"
#include "include/CustomerDisplay.h"
#include "../services/include/PointPayment.h"
#include "../services/include/Scale.h"
#include "include/SaleSearchDialog.h"
#include "include/CashCutWidget.h"
#include "../database/include/RestaurantRepository.h"
#include "../database/include/ProductRepository.h"
#include "../services/include/TelegramService.h"
#include <QSettings>
#include <QHash>
#include "../database/include/SaleRepository.h"
#include "../database/include/CustomerRepository.h"
#include "../database/include/LotRepository.h"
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
#include <QMenu>
#include <QStyle>
#include <QPainterPath>

namespace {
constexpr int Counter = -2; // "Mostrador" en el selector de mesa (los id de las mesas son positivos)
constexpr int CardW = 168, ImageH = 112; // tarjeta de producto: foto arriba, nombre y precio abajo
constexpr int StockRole = Qt::UserRole + 2, SoldOutRole = Qt::UserRole + 3; // aviso de existencias de la tarjeta

// Texto centrado para una lista vacía. No recibe clics.
QLabel *emptyHint(QAbstractScrollArea *list) {
    auto *label = new QLabel();
    label->setObjectName("hint");
    label->setAlignment(Qt::AlignCenter);
    label->setWordWrap(true);
    label->setAttribute(Qt::WA_TransparentForMouseEvents);
    auto *layout = new QVBoxLayout(list->viewport());
    layout->setContentsMargins(24, 24, 24, 24);
    layout->addWidget(label);
    return label;
}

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

// Las líneas del ticket, con el logo de la tienda detrás como marca de agua (si está marcado en Configuración).
class CartTable : public QTableWidget {
public:
    using QTableWidget::QTableWidget;
    void setLogo(const QImage &gray) { // en grises, como en el ticket impreso; nulo = sin marca de agua
        m_logo = gray;
        if (!m_logo.isNull()) m_logo.invertPixels(); // lo oscuro del logo pasa a ser lo opaco; el fondo blanco desaparece
        m_shown = QPixmap();
        viewport()->update();
    }
protected:
    void paintEvent(QPaintEvent *event) override {
        if (!m_logo.isNull()) {
            const QSize box = viewport()->size() * 0.7;
            const QColor ink = Theme::color("text"); // se ve igual en claro y en oscuro
            if (m_shown.isNull() || m_box != box || m_ink != ink) {
                m_box = box;
                m_ink = ink;
                const qreal dpr = devicePixelRatioF();
                const QImage alpha = m_logo.scaled(box * dpr, Qt::KeepAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_Grayscale8);
                QImage tinted(alpha.size(), QImage::Format_ARGB32);
                tinted.fill(ink);
                tinted.setAlphaChannel(alpha);
                m_shown = QPixmap::fromImage(tinted);
                m_shown.setDevicePixelRatio(dpr);
            }
            QPainter p(viewport());
            p.setOpacity(0.08); // tenue: los productos y precios se leen encima
            const QSizeF size = m_shown.deviceIndependentSize();
            p.drawPixmap(QPointF((viewport()->width() - size.width()) / 2, (viewport()->height() - size.height()) / 2), m_shown);
        }
        QTableWidget::paintEvent(event);
    }
    void scrollContentsBy(int dx, int dy) override {
        QTableWidget::scrollContentsBy(dx, dy);
        if (!m_logo.isNull()) viewport()->update(); // el logo no se mueve con las líneas
    }
private:
    QImage m_logo;
    QPixmap m_shown; // ya al tamaño y color de m_box y m_ink
    QSize m_box;
    QColor m_ink;
};

// Dibuja cada producto como tarjeta (foto a todo lo ancho, nombre en negritas y precio en verde), como en la referencia.
class ProductCardDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override { return {CardW, ImageH + 72}; }
    void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &index) const override {
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        const bool hot = opt.state & (QStyle::State_MouseOver | QStyle::State_Selected);
        const double edge = Theme::drawRelief(p, opt.rect, hot) ? 4.5 : 0.5; // deja lugar a la sombra
        const QRectF card = QRectF(opt.rect).adjusted(edge, edge, -edge, -edge);
        QPainterPath shape;
        const int radius = Theme::cardRadius();
        shape.addRoundedRect(card, radius, radius);
        p->fillPath(shape, Theme::color("card")); // translúcida en Glassmorfismo
        p->setClipPath(shape);
        const QPixmap img = qvariant_cast<QIcon>(index.data(Qt::DecorationRole)).pixmap(CardW, ImageH);
        p->drawPixmap(QRect(opt.rect.x(), opt.rect.y(), opt.rect.width(), ImageH), img);
        p->setClipping(false);
        if (const QString stock = index.data(StockRole).toString(); !stock.isEmpty()) { // etiqueta sobre la foto
            const bool out = index.data(SoldOutRole).toBool();
            QFont small = opt.font;
            small.setBold(true);
            small.setPointSizeF(small.pointSizeF() * 0.9);
            p->setFont(small);
            const QFontMetrics fm(small);
            const int width = qMin(fm.horizontalAdvance(stock) + 16, CardW - 16);
            const QRect pill(opt.rect.right() - 8 - width, opt.rect.y() + 8, width, fm.height() + 6);
            p->setPen(Qt::NoPen);
            p->setBrush(Theme::color(out ? "delete" : "warning"));
            p->drawRoundedRect(pill, pill.height() / 2.0, pill.height() / 2.0);
            p->setPen(out ? QColor(Qt::white) : Theme::color("warning-text"));
            p->drawText(pill, Qt::AlignCenter, fm.elidedText(stock, Qt::ElideRight, width - 12));
            p->setBrush(Qt::NoBrush);
        }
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
        list << (it.byWeight ? it.title + " " + Product::quantityText(it.quantity, it.byWeight)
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
    m_barcodeEdit->setPlaceholderText(QObject::tr("sell_search_product_scan_code_hint"));
    m_barcodeEdit->addAction(Theme::icon("search"), QLineEdit::LeadingPosition);
    m_barcodeEdit->setClearButtonEnabled(true);
    m_barcodeEdit->installEventFilter(this); // flechas, Supr y Esc sin soltar el teclado

    inputRow->addWidget(m_barcodeEdit, 1);
    m_sortCombo = new QComboBox();
    m_sortCombo->addItems({QObject::tr("sell_alphabetical"), QObject::tr("common_price")});
    m_sortCombo->setAccessibleName(QObject::tr("sell_sort_products"));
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
        m_sortBtn->setToolTip(descending ? QObject::tr("sell_descending_click_reverse") : QObject::tr("sell_ascending_click_reverse"));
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
    auto *categoryRow = new QHBoxLayout();
    categoryRow->setSpacing(8);
    m_filterBtn = new QToolButton();
    m_filterBtn->setObjectName("filterButton");
    m_filterBtn->setIconSize(QSize(18, 18));
    m_filterBtn->setCursor(Qt::PointingHandCursor);
    m_filterBtn->setFocusPolicy(Qt::NoFocus); // el foco se queda en el campo del escáner
    m_filterBtn->setToolTip(QObject::tr("common_filter"));
    m_filterBtn->setAccessibleName(m_filterBtn->toolTip());
    m_filterBtn->setPopupMode(QToolButton::InstantPopup);
    auto *filterMenu = new QMenu(m_filterBtn);
    m_filterBtn->setMenu(filterMenu);
    connect(filterMenu, &QMenu::aboutToShow, this, [this, filterMenu] { // al abrirlo: las categorías pueden cambiar
        filterMenu->clear();
        QAction *low = filterMenu->addAction(QObject::tr("sell_low_stock_only"));
        low->setCheckable(true);
        low->setChecked(m_lowStockOnly);
        connect(low, &QAction::triggered, this, [this](bool on) {
            m_lowStockOnly = on;
            loadProducts();
            m_barcodeEdit->setFocus();
        });
        filterMenu->addSeparator();
        for (QAbstractButton *chip : m_categories->buttons()) { // con muchas, es más rápido que recorrer la franja
            QAction *action = filterMenu->addAction(chip->text());
            action->setCheckable(true);
            action->setChecked(chip->isChecked());
            connect(action, &QAction::triggered, chip, [this, chip] {
                chip->click();
                m_categoryScroll->ensureWidgetVisible(chip);
            });
        }
    });
    categoryRow->addWidget(m_filterBtn);
    categoryRow->addWidget(m_categoryScroll, 1);
    left->addLayout(categoryRow);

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
    m_gridEmpty = emptyHint(m_productGrid);
    left->addWidget(m_productGrid, 1);
    auto *keysHint = Theme::help(QObject::tr("sell_shortcuts_brief"), QObject::tr("sell_ticket_line_f4_quantity_del"));
    left->addWidget(keysHint);
    mainLayout->addLayout(left, 1);

    // ---- Derecha: ticket ----
    auto *panel = new QFrame();
    panel->setObjectName("ticketPanel");
    panel->setFixedWidth(400);
    auto *right = new QVBoxLayout(panel);
    right->setContentsMargins(0, 0, 0, 0);
    right->setSpacing(0);

    m_ticketTitle = new QLabel(QObject::tr("common_ticket"));
    m_ticketTitle->setObjectName("panelTitle");
    m_ticketTitle->setWordWrap(true); // el nombre de la mesa puede ser largo y comparte el renglón
    auto *reprintBtn = new QPushButton(Theme::icon("printer"), QObject::tr("sell_reprint_f9"));
    reprintBtn->setObjectName("small");
    reprintBtn->setCursor(Qt::PointingHandCursor);
    reprintBtn->setFocusPolicy(Qt::NoFocus); // el foco se queda en el campo del escáner
    reprintBtn->setToolTip(QObject::tr("sell_print_receipt_completed_sale_again"));
    // hide() y no setVisible(true): sin padre todavía, mostrarlo lo abre un instante como ventana suelta. Igual en las demás secciones.
    if (!SessionManager::instance().currentUser().has(Perm::Reimprimir)) reprintBtn->hide();
    auto *newBtn = new QPushButton(Theme::icon("plus"), QObject::tr("sell_new_f5"));
    newBtn->setObjectName("small");
    newBtn->setCursor(Qt::PointingHandCursor);
    newBtn->setFocusPolicy(Qt::NoFocus);
    newBtn->setToolTip(QObject::tr("sell_put_ticket_hold_start_another"));
    connect(newBtn, &QPushButton::clicked, this, &SalesWidget::newTicket);
    auto *titleRow = new QHBoxLayout();
    titleRow->setContentsMargins(16, 14, 16, 10);
    titleRow->setSpacing(6);
    titleRow->addWidget(m_ticketTitle, 1);
    titleRow->addWidget(newBtn);
    titleRow->addWidget(reprintBtn);
    right->addLayout(titleRow);

    m_tabs = new QTabBar();
    m_tabs->setAccessibleName(QObject::tr("sell_open_tickets"));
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
    m_tableCombo->setAccessibleName(QObject::tr("sell_ticket_table"));
    auto *tableRow = new QHBoxLayout(m_tableRow);
    tableRow->setContentsMargins(16, 0, 16, 8);
    tableRow->addWidget(new QLabel(QObject::tr("sell_table_label")));
    tableRow->addWidget(m_tableCombo, 1);
    right->addWidget(m_tableRow);
    m_tableRow->hide();
    connect(m_tableCombo, &QComboBox::activated, this, [this] {
        const int id = m_tableCombo->currentData().toInt();
        m_counter = id == Counter;
        const auto table = id < 0 ? std::nullopt : RestaurantRepository::billTable(id);
        if (!table || table->sessionId < 0) return setTableLines({}, {}); // "Elige mesa", mostrador o ya se cerró
        if (table->sessionId != m_tableSession && showOpenTicket(table->sessionId, -1)) return;
        setTableLines(*table, RestaurantRepository::items(table->sessionId));
    });

    // Líneas como en la referencia: − cantidad + · producto · importe (precio y descuento en la ayuda de la línea).
    m_cartTable = new CartTable(0, 3);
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
    m_cartEmpty = emptyHint(m_cartTable);
    m_cartEmpty->setText(QObject::tr("sell_ticket_empty_hint"));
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
    auto *quantityBtn = new QPushButton(QObject::tr("sell_quantity_f4"));
    auto *removeBtn = new QPushButton(QObject::tr("sell_remove_del"));
    auto *discountBtn = new QPushButton(QObject::tr("sell_disc_f6"));
    for (QPushButton *b : {quantityBtn, removeBtn, discountBtn}) b->setObjectName("small");
    Theme::makeDanger(removeBtn);
    Theme::tint(quantityBtn, "success", "plus");
    Theme::tint(discountBtn, "warning", "discount");
    const User &me = SessionManager::instance().currentUser();
    if (!me.has(Perm::Descuentos)) discountBtn->hide(); // sin el permiso, ni el botón (el atajo avisa que no puede)
    if (!me.has(Perm::Cancelar)) removeBtn->hide();
    btnRow->addWidget(quantityBtn, 0, 0);
    btnRow->addWidget(removeBtn, 0, 1);
    btnRow->addWidget(discountBtn, 0, 2);
    right->addLayout(btnRow);

    m_customerBtn = new QPushButton();
    m_customerBtn->setObjectName("small");
    Theme::tint(m_customerBtn, "customer", "address-book");
    auto *customerRow = new QVBoxLayout(); // uno sobre otro: juntos no caben en 400 px con el nombre del cliente
    customerRow->setContentsMargins(16, 0, 16, 6);
    customerRow->setSpacing(6);
    customerRow->addWidget(m_customerBtn);
    m_orderBtn = new QPushButton(QObject::tr("sell_create_order_f8"));
    m_orderBtn->setObjectName("small");
    Theme::tint(m_orderBtn, "order", "file-text");
    m_orderBtn->setToolTip(QObject::tr("sell_save_ticket_customer_order_quote"));
    customerRow->addWidget(m_orderBtn);
    m_barBtn = new QPushButton(Theme::icon("tools-kitchen"), QString());
    m_barBtn->setObjectName("small");
    m_barBtn->setToolTip(QObject::tr("sell_bar_order_hint"));
    customerRow->addWidget(m_barBtn);
    m_takeawayCheck = new QCheckBox(QObject::tr("ticket_takeaway"));
    m_takeawayCheck->setCursor(Qt::PointingHandCursor);
    customerRow->addWidget(m_takeawayCheck);
    m_deliveryBtn = new QPushButton(Theme::icon("truck"), QString());
    m_deliveryBtn->setObjectName("small");
    customerRow->addWidget(m_deliveryBtn);
    right->addLayout(customerRow);

    // Subtotal, descuento (si hay) y total; abajo Cancelar y Cobrar, como en la referencia.
    m_subtotalLabel = new QLabel();
    m_subtotalLabel->setObjectName("hint");
    m_subtotalLabel->setWordWrap(true); // con descuento y vale no cabe en un renglón
    m_subtotalLabel->setContentsMargins(16, 6, 16, 0);
    right->addWidget(m_subtotalLabel);
    auto *totalRow = new QHBoxLayout();
    totalRow->setContentsMargins(16, 0, 16, 10);
    auto *totalCaption = new QLabel(QObject::tr("common_total"));
    totalCaption->setObjectName("totalCaption");
    totalRow->addWidget(totalCaption);
    totalRow->addStretch();
    m_totalLabel = new QLabel("$0.00");
    m_totalLabel->setObjectName("total");
    totalRow->addWidget(m_totalLabel);
    right->addLayout(totalRow);

    auto *payRow = new QHBoxLayout();
    payRow->setContentsMargins(16, 0, 16, 16);
    auto *cancelBtn = m_cancelBtn = new QPushButton(QObject::tr("common_cancel_esc"));
    cancelBtn->setObjectName("cancel");
    Theme::makeDanger(cancelBtn);
    cancelBtn->setToolTip(QObject::tr("sell_clear_ticket"));
    if (!me.has(Perm::Cancelar)) cancelBtn->hide();
    m_chargeBtn = new QPushButton(Theme::icon("cash-w"), QObject::tr("sell_charge_button"));
    m_chargeBtn->setObjectName("charge");
    m_chargeBtn->setIconSize(QSize(22, 22));
    payRow->addWidget(cancelBtn);
    payRow->addWidget(m_chargeBtn, 1);
    right->addLayout(payRow);
    connect(cancelBtn, &QPushButton::clicked, this, [this] {
        if (m_cart.isEmpty()) return;
        const QString note = m_tableSession >= 0 ? QObject::tr("sell_table_bill_not_deleted_stays")
                             : m_orderId >= 0    ? QObject::tr("sell_order_not_deleted_stays_pending")
                                                 : QString();
        if (!Theme::confirmDelete(this, QObject::tr("sell_cancel_ticket"), QObject::tr("sell_clear_ticket_question") + note, QObject::tr("sell_empty_ticket")))
            return m_barcodeEdit->setFocus();
        if (!Authorization::request(this, Perm::Cancelar, QObject::tr("sell_cancel_ticket"))) return m_barcodeEdit->setFocus();
        double total = 0;
        for (const SaleItem &it : std::as_const(m_cart)) total += it.subtotal();
        TelegramService::notify("cancelaciones", QObject::tr("sell_ticket_canceled_without_payment_canceled")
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
    m_searchTimer = new QTimer(this);
    m_searchTimer->setSingleShot(true);
    m_searchTimer->setInterval(150);
    connect(m_searchTimer, &QTimer::timeout, this, &SalesWidget::loadProducts);
    connect(m_barcodeEdit, &QLineEdit::textChanged, m_searchTimer, qOverload<>(&QTimer::start));
    connect(m_barcodeEdit, &QLineEdit::textChanged, this, [this](const QString &text) {
        // Que se vea que "3*" se entendió antes de escanear.
        const auto [pieces, rest] = splitQuantity(text);
        const bool pending = text.contains(QRegularExpression("^\\s*\\d{1,4}\\s*[*xX]"));
        m_pendingLabel->setText(pending ? QObject::tr("sell_next_product_piece").arg(pieces).arg(pieces == 1 ? "" : "s") : QString());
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
    connect(m_barBtn, &QPushButton::clicked, this, &SalesWidget::onBarOrder);
    connect(m_deliveryBtn, &QPushButton::clicked, this, &SalesWidget::onDelivery);
    connect(m_takeawayCheck, &QCheckBox::clicked, this, [this] { m_barcodeEdit->setFocus(); }); // el lector sigue escribiendo ahí
    setCustomer({}); // al final: también pinta el total
    connect(m_chargeBtn, &QPushButton::clicked, this, &SalesWidget::onFinishSale);

    // Atajos aparte del botón: QPushButton::setText borra el atajo del botón, y el de Cobrar y el de
    // Cliente cambian de texto. Solo responden mientras Ventas está a la vista (su padre es este widget).
    const std::pair<QKeySequence, QPushButton *> keys[] = {
        {Qt::Key_F4, quantityBtn}, {Qt::Key_F5, newBtn}, {Qt::Key_Delete, removeBtn}, {Qt::Key_F6, discountBtn},
        {Qt::Key_F7, m_customerBtn}, {Qt::Key_F8, m_orderBtn}, {Qt::Key_F9, reprintBtn}, {Qt::Key_F10, m_barBtn}, {Qt::Key_F12, m_chargeBtn}};
    for (const auto &[key, button] : keys)
        connect(new QShortcut(key, this), &QShortcut::activated, button, &QPushButton::click);
}

void SalesWidget::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    loadCategories();
    loadProducts(); // refleja altas/cambios hechos en "Productos"
    refreshTables();
    const StoreConfig cfg = StoreConfigRepository::load();
    m_prepCategories = cfg.restaurant ? QStringList() : cfg.prepCategories;
    m_counter = m_counter && cfg.restaurant; // pudo cambiar a tienda sin reiniciar
    updateTotalLabel(); // el botón de la comanda depende de ellas
    static_cast<CartTable *>(m_cartTable)->setLogo(QSettings().value("sales/watermark").toBool() ? TicketPrinter::logo(cfg.logoPath) : QImage());
    m_barcodeEdit->setFocus();
}

void SalesWidget::loadProducts() {
    m_searchTimer->stop();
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
        if (m_lowStockOnly && !(p.trackStock && p.stock <= p.minStock)) continue;
        QPixmap pix;
        if (p.imageSize > 0) {
            // Cada búsqueda recarga la cuadrícula: lee, decodifica y escala cada imagen una sola vez.
            const std::pair key(p.id, p.imageSize);
            auto it = m_thumbs.find(key);
            if (it == m_thumbs.end()) {
                QPixmap raw;
                raw.loadFromData(ProductRepository::image(p.id));
                if (!raw.isNull()) { // llena la foto de la tarjeta, recortada al centro
                    raw = raw.scaled(CardW, ImageH, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
                    raw = raw.copy((raw.width() - CardW) / 2, (raw.height() - ImageH) / 2, CardW, ImageH);
                }
                it = m_thumbs.insert(key, raw);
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
        QString price = p.soldByWeight ? QString::number(p.price * 1000, 'f', 2) + perUnitSuffix(p.soldByWeight) : QString::number(p.price, 'f', 2);
        auto *item = new QListWidgetItem(QIcon(pix), p.title);
        item->setData(Qt::UserRole, p.id);
        item->setData(Qt::UserRole + 1, "$" + price);
        item->setToolTip(p.description.isEmpty() ? p.title : p.description);
        QString stock; // solo si lleva control de existencias y ya está en su mínimo
        if (p.trackStock && p.stock <= p.minStock)
            stock = p.stock <= 0 ? QObject::tr("sell_sold_out") : QObject::tr("sell_stock_left").arg(Product::quantityText(p.stock, p.soldByWeight));
        item->setData(StockRole, stock);
        item->setData(SoldOutRole, p.stock <= 0);
        item->setData(Qt::AccessibleTextRole, QStringList{p.title, "$" + price, stock}.join(" ").trimmed());
        m_productGrid->addItem(item);
    }
    const bool filterOn = m_lowStockOnly || !m_category.isEmpty();
    m_filterBtn->setIcon(Theme::icon(filterOn ? "filter-w" : "filter")); // blanco sobre el acento
    m_filterBtn->setProperty("active", filterOn);
    m_filterBtn->style()->unpolish(m_filterBtn); // el estilo no se entera solo de que cambió la propiedad
    m_filterBtn->style()->polish(m_filterBtn);
    const bool filtered = filterOn || !m_barcodeEdit->text().isEmpty();
    m_gridEmpty->setText(filtered ? QObject::tr("sell_no_products_match") : QObject::tr("sell_no_products_yet"));
    m_gridEmpty->setVisible(m_productGrid->count() == 0);
}

void SalesWidget::onBarcodeEntered() {
    const auto [pieces, code] = splitQuantity(m_barcodeEdit->text());
    const auto product = code.isEmpty() ? std::nullopt : ProductRepository::findByBarcode(code);
    if (!product && m_searchTimer->isActive()) loadProducts(); // Enter antes de que se buscara lo escrito
    // búsqueda por nombre con un solo resultado: Enter lo agrega
    int singleId = m_productGrid->count() == 1 ? m_productGrid->item(0)->data(Qt::UserRole).toInt() : -1;
    m_barcodeEdit->clear();
    if (code.isEmpty()) return;
    if (product) {
        addProductToCart(*product, false, pieces);
        return;
    }
    if (code.startsWith("VALE", Qt::CaseInsensitive)) return applyVoucher(code.toUpper());
    if (singleId >= 0) {
        if (auto p = ProductRepository::findById(singleId)) addProductToCart(*p, false, pieces);
        return;
    }
    QMessageBox::warning(this, QObject::tr("sell_not_found"), QObject::tr("sell_no_product_code").arg(code));
}

void SalesWidget::applyVoucher(const QString &code) {
    if (m_voucher && m_voucher->code == code) {
        if (QMessageBox::question(this, QObject::tr("sell_voucher"), QObject::tr("sell_voucher_already_applied_remove_ticket").arg(code)) == QMessageBox::Yes) {
            m_voucher.reset();
            refreshCartTable();
        }
        return;
    }
    if (m_cart.isEmpty())
        return void(QMessageBox::information(this, QObject::tr("sell_voucher"), QObject::tr("sell_add_products_before_scanning_voucher")));
    auto &mgr = DatabaseManager::instance();
    mgr.db(); // detecta si se cayó la central
    if (mgr.isOffline())
        return void(QMessageBox::warning(this, QObject::tr("sell_voucher"), QObject::tr("sell_without_connection_central_database_no")));
    const auto v = PromotionRepository::findVoucher(code);
    if (!v) return void(QMessageBox::warning(this, QObject::tr("sell_voucher"), QObject::tr("sell_voucher_not_exist").arg(code)));
    if (v->usedAt.isValid())
        return void(QMessageBox::warning(this, QObject::tr("sell_voucher"), QObject::tr("sell_voucher_already_used").arg(code, v->usedAt.toString("dd/MM/yyyy HH:mm"))));
    m_voucher = v;
    refreshCartTable();
    if (m_voucherAmount < 0.005)
        QMessageBox::information(this, QObject::tr("sell_voucher"), QObject::tr("sell_voucher_applies_items_without_offer"));
}

double SalesWidget::cartQuantity(int productId) const {
    double total = 0;
    for (const SaleItem &line : m_cart)
        if (line.productId == productId) total += line.quantity;
    return total;
}

void SalesWidget::applyDiscounts() {
    if (m_cart.isEmpty()) { // ticket nuevo: sin vale ni datos para la barra
        m_voucher.reset();
        m_orderName.clear();
        m_takeawayCheck->setChecked(false);
        m_delivery = {};
    }
    for (SaleItem &it : m_cart)
        if (!it.wholesale.isEmpty()) it.unitPrice = it.priceFor(cartQuantity(it.productId));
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
        QMessageBox::warning(this, QObject::tr("sell_product_disabled"), QObject::tr("sell_disabled_cannot_sold").arg(product.title));
        m_barcodeEdit->setFocus();
        return;
    }
    SaleItem item;
    item.productId = product.id;
    item.title = product.title;
    item.category = product.category;
    item.byWeight = product.soldByWeight;
    item.unitPrice = item.listPrice = product.price;
    item.wholesale = product.wholesale;
    item.quantity = pieces; // escanear = 1 pieza, o las del prefijo "3*"
    // Con la etiqueta del lote se sabe si esta pieza está vencida. Con el código de siempre no: se avisa si queda alguna, una vez por
    // ticket, y decide quien la tiene en la mano.
    const QDate today = QDate::currentDate();
    const auto lot = product.scannedLot > 0 ? LotRepository::find(product.scannedLot) : std::nullopt;
    QString expired;
    if (lot) {
        item.lotId = lot->id;
        item.lotExpires = lot->expires;
        const bool inTicket = std::any_of(m_cart.cbegin(), m_cart.cend(), [&](const SaleItem &line) { return line.lotId == lot->id; });
        if (lot->expires < today && !inTicket) expired = QObject::tr("sell_expired_lot").arg(product.title, lot->expires.toString("dd/MM/yyyy"));
    } else if (product.expiryDays > 0 && cartQuantity(product.id) == 0) {
        QStringList left;
        for (const ProductLot &l : LotRepository::expiring(today))
            if (l.productId == product.id && l.expires < today)
                left << QString("• %1%2: %3").arg(l.expires.toString("dd/MM/yyyy"), l.code.isEmpty() ? QString() : " [" + l.code + "]",
                                                  Product::quantityText(l.quantity, l.byWeight));
        if (!left.isEmpty()) expired = QObject::tr("sell_expired_check").arg(product.title, left.join('\n'));
    }
    if (!expired.isEmpty()
        && QMessageBox::warning(this, lot ? QObject::tr("sell_expired_product") : QObject::tr("sell_expired"), expired, QMessageBox::Yes | QMessageBox::No,
                                QMessageBox::No) != QMessageBox::Yes) {
        m_barcodeEdit->setFocus();
        return;
    }
    // A granel siempre se pide el peso; por pieza solo con Shift+clic.
    if ((item.byWeight || askQuantity) && !askLineQuantity(item, item.byWeight ? 100 : 1, cartQuantity(product.id), true)) {
        m_barcodeEdit->setFocus();
        return; // cancelar = no agregar
    }
    if (product.trackStock) {
        const double before = cartQuantity(product.id); // lo que ya estaba en el ticket
        const double left = product.stock - before - item.quantity;
        // Solo al cruzar el mínimo, no en cada pieza: ya bajo el mínimo no vuelve a interrumpir. Solo avisa: la venta sigue.
        if (left <= product.minStock && product.stock - before > product.minStock)
            QMessageBox::warning(this, QObject::tr("sell_stock_critical_minimum"),
                QObject::tr("sell_reaching_critical_minimum_after_sale")
                    .arg(product.title).arg(left, 0, 'g', 6).arg(product.minStock, 0, 'g', 6));
    }
    // Mismo producto por pieza: se suma a su línea. No se juntan los pesados (cada pesada es una línea), los de la cuenta
    // de una mesa, ni una línea con descuento puesto a mano (F6), que se perdería al recalcularlo.
    int row = -1;
    for (int i = 0; i < m_cart.size() && !item.byWeight; ++i) {
        const SaleItem &line = m_cart[i];
        if (line.productId == item.productId && line.lotId == item.lotId && line.tableItemId < 0 && line.wholesale == item.wholesale
            && line.priceFor(0) == item.priceFor(0)
            && line.manualDiscount < 0 && line.note.isEmpty()) // con nota: el siguiente puede ir sin ella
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
    jumpToTicket(product.id, row);
    m_barcodeEdit->setFocus();
}

// La foto del producto salta de su tarjeta a su renglón. Si la tarjeta no está a la vista (se escaneó), no hay de dónde saltar.
void SalesWidget::jumpToTicket(int productId, int row) {
    if (!Motion::enabled()) return;
    QWidget *grid = m_productGrid->viewport(), *cart = m_cartTable->viewport();
    for (int i = 0; i < m_productGrid->count(); ++i) {
        const QListWidgetItem *card = m_productGrid->item(i);
        if (card->data(Qt::UserRole).toInt() != productId) continue;
        const QRect from(m_productGrid->visualItemRect(card).topLeft(), QSize(CardW, ImageH));
        if (!grid->rect().contains(from.center())) return;
        const QRect name = m_cartTable->visualRect(m_cartTable->model()->index(row, 1));
        QRect to(0, 0, 45, 45 * ImageH / CardW);
        to.moveCenter({name.left() + 40, qBound(0, name.center().y(), cart->height())});
        return Motion::fly(card->icon().pixmap(CardW, ImageH), grid, from, cart, to);
    }
}

bool SalesWidget::askLineQuantity(SaleItem &item, double initial, double others, bool weigh) {
    // En pantalla todo es kg o litros; por dentro la cantidad y el precio siguen en gramos o mililitros.
    // QDialog armado aquí (no QInputDialog): así la fila del importe no depende de cómo arma Qt su ventana.
    const bool volume = item.byWeight == ByVolume;
    const QString bulkName = volume ? QObject::tr("sell_volume") : QObject::tr("sell_weight");
    QDialog dlg(this);
    dlg.setWindowTitle(item.byWeight ? bulkName : QObject::tr("common_quantity"));
    auto *box = new QVBoxLayout(&dlg);
    auto *banner = new QLabel(&dlg);
    auto *qty = new QDoubleSpinBox(&dlg);
    qty->setCursor(Qt::PointingHandCursor);
    qty->setRange(item.byWeight ? 0.001 : 1, item.byWeight ? 100 : 9999); // 1 g a 100 kg
    qty->setDecimals(item.byWeight ? 3 : 0);
    qty->setAccessibleName(item.byWeight ? bulkName : QObject::tr("sell_pieces_sell"));
    double scale = item.byWeight ? 1000 : 1; // gramos por cada unidad del campo; 1 si se captura en g o ml
    const auto priceAt = [&](double quantity) { return item.priceFor(others + quantity); };
    // Cuánto servir por ese importe: si alcanza mayoreo, a ese precio.
    const auto gramsFor = [&](double amount) {
        double price = priceAt(0);
        for (double next; (next = priceAt(amount / price)) < price;) price = next;
        return amount / price;
    };
    const auto product = ProductRepository::findById(item.productId);
    banner->setPixmap(productBanner(item.title,
                                    "$" + QString::number(priceAt(0) * scale, 'f', 2) + (item.byWeight ? perUnitSuffix(item.byWeight) : QObject::tr("sell_each")),
                                    product ? product->image : QByteArray(), dlg.font(), dlg.devicePixelRatioF()));
    banner->setAccessibleName(item.title);
    box->addWidget(banner, 0, Qt::AlignHCenter);
    auto *grid = new QGridLayout(); // etiquetas en una columna, campos en otra
    grid->addWidget(new QLabel(item.byWeight ? bulkName + ":" : QObject::tr("sell_pieces_sell_label"), &dlg), 0, 0);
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
        money->setRange(0.01, 100000 * priceAt(0)); // hasta 100 kg, como el campo de kg
        money->setAccessibleName(QObject::tr("sell_amount_charge"));
        grid->addWidget(new QLabel(QObject::tr("sell_amount_label"), &dlg), 1, 0);
        grid->addWidget(money, 1, 1);
    }
    if (item.byWeight) { // siempre abre en kg o L: así un número nunca se toma en otra unidad por la venta anterior
        auto *unit = new QComboBox(&dlg);
        unit->setCursor(Qt::PointingHandCursor);
        unit->setAccessibleName(QObject::tr("report_unit"));
        unit->addItem(unitSuffix(item.byWeight).trimmed() + " (F4)", 1000);
        unit->addItem((volume ? QObject::tr("common_ml") : QObject::tr("common_g")) + " (F4)", 1);
        grid->addWidget(unit, 0, 2);
        connect(unit, &QComboBox::currentIndexChanged, &dlg, [&, unit] {
            const double grams = qty->value() * scale;
            scale = unit->currentData().toDouble();
            syncing = true; // es la misma cantidad: el importe no se toca
            qty->setDecimals(scale > 1 ? 3 : 0);
            qty->setRange(1 / scale, 100000 / scale);
            qty->setValue(grams / scale);
            syncing = false;
        });
        const auto typeQuantity = [qty] { // elegida la unidad, a escribir la cantidad
            qty->setFocus();
            qty->selectAll();
        };
        connect(unit, &QComboBox::activated, &dlg, typeQuantity);
        auto *toggle = new QShortcut(Qt::Key_F4, &dlg);
        toggle->setAutoRepeat(false); // F4 también abre esta ventana: dejarlo apretado no debe cambiar la unidad
        connect(toggle, &QShortcut::activated, &dlg, [unit, typeQuantity] {
            unit->setCurrentIndex(1 - unit->currentIndex());
            typeQuantity();
        });
    }
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    buttons->button(QDialogButtonBox::Ok)->setText(QObject::tr("sell_ok_enter"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QObject::tr("common_cancel_esc"));
    box->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    connect(qty, &QDoubleSpinBox::valueChanged, &dlg, [&](double v) {
        if (!money || syncing) return;
        fromMoney = false;
        const QSignalBlocker block(money);
        money->setValue(v * scale * priceAt(v * scale));
    });
    if (money) connect(money, &QDoubleSpinBox::valueChanged, &dlg, [&](double m) {
        fromMoney = true;
        const double grams = gramsFor(m);
        syncing = true;
        qty->setValue(grams / scale);
        syncing = false;
    });
    qty->setValue(initial / scale);
    if (money) {
        const QSignalBlocker block(money);
        money->setValue(initial * priceAt(initial));
    }
    // Con báscula, el campo sigue al peso hasta que se escribe algo; el botón vuelve a seguirlo. Mientras lo sigue, solo se
    // acepta un peso estable: Enter antes de tiempo cobraría otra cosa. Al corregir una línea hay que pedirlo con el botón.
    bool following = false;
    if (item.byWeight == ByWeight && Scale::configured()) {
        auto *live = new QPushButton(QObject::tr("sell_scale_reading").arg("…"), &dlg);
        live->setAutoDefault(false);
        live->setToolTip(QObject::tr("sell_scale_use"));
        grid->addWidget(live, 2, 0, 1, 3);
        QPushButton *ok = buttons->button(QDialogButtonBox::Ok);
        const auto follow = [&following, ok](bool on) {
            following = on;
            ok->setEnabled(!on); // hasta la siguiente lectura
        };
        const auto typed = [&following, follow] { if (following) follow(false); };
        for (QDoubleSpinBox *field : {qty, money}) {
            if (!field) continue;
            connect(field, &QDoubleSpinBox::valueChanged, &dlg, [&syncing, typed] { if (!syncing) typed(); }); // flechas y rueda
            connect(field->findChild<QLineEdit *>(), &QLineEdit::textEdited, &dlg, typed);
        }
        connect(live, &QPushButton::clicked, &dlg, [follow, qty] {
            follow(true);
            qty->setFocus();
        });
        connect(new Scale(&dlg), &Scale::reading, &dlg, [&, live, ok](double grams, const QString &status) {
            live->setText(QObject::tr("sell_scale_reading").arg(status));
            if (!following) return;
            const bool usable = grams > 0 && grams <= 100000; // el límite del campo
            ok->setEnabled(usable);
            if (!usable) return;
            syncing = true;
            qty->setValue(grams / scale);
            syncing = false;
            fromMoney = false;
            if (money) {
                const QSignalBlocker block(money);
                money->setValue(grams * priceAt(grams));
            }
            if (qty->hasFocus()) qty->selectAll(); // lo que se escriba va en lugar del peso, no pegado
        });
        if (weigh) follow(true);
    }
    qty->selectAll(); // como antes: se escribe encima del valor
    qty->setFocus();
    if (dlg.exec() != QDialog::Accepted) return false;
    // Desde el importe: gramos con decimales, para cobrar exactamente lo que pidió ($5.00, no $4.95).
    item.quantity = fromMoney ? gramsFor(money->value()) : qRound(qty->value() * scale);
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
    if (askLineQuantity(item, item.quantity, cartQuantity(item.productId) - item.quantity)
        && (item.quantity >= m_cart[row].quantity || Authorization::request(this, Perm::Cancelar, QObject::tr("sell_lower_action")))) {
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
    SaleRepository::loadComponents(m_cart);
    m_cartTable->setRowCount(m_cart.size());
    for (int i = 0; i < m_cart.size(); ++i) {
        const auto &item = m_cart[i];
        const QString qty = item.byWeight ? QString::number(item.quantity / 1000, 'f', 3) + unitSuffix(item.byWeight) : QString::number(item.quantity, 'g', 6);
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
            field->setToolTip(item.byWeight == ByVolume ? (canLower ? QObject::tr("sell_click_change_volume_arrows") : QObject::tr("sell_click_change_volume_100_ml"))
                              : item.byWeight ? (canLower ? QObject::tr("sell_click_change_weight_arrows") : QObject::tr("sell_click_change_weight_100_g"))
                                            : (canLower ? QObject::tr("sell_click_change_quantity_arrows") : QObject::tr("sell_click_change_quantity_one_piece")));
            field->setAccessibleName(item.byWeight == ByVolume ? QObject::tr("sell_line_volume") : item.byWeight ? QObject::tr("sell_line_weight") : QObject::tr("sell_line_quantity"));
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
                b->setAccessibleName(delta < 0 ? QObject::tr("sell_one_piece_less") : QObject::tr("sell_one_piece_more"));
                b->setFocusPolicy(Qt::NoFocus);
                b->setCursor(Qt::PointingHandCursor);
                connect(b, &QToolButton::clicked, this, [this, i, delta] { stepQuantity(i, delta); });
                row->addWidget(b);
                if (delta < 0) row->addWidget(qtyLabel);
            }
        }
        m_cartTable->setCellWidget(i, 0, stepper);
        auto *name = new QTableWidgetItem(item.title + (item.discount > 0 ? QString("   (−$%1)").arg(item.discount, 0, 'f', 2) : QString())
                                          + (item.note.isEmpty() ? QString() : "   → " + item.note)
                                          + (item.lotExpires.isValid() ? "   " + QObject::tr("sell_lot_expires").arg(item.lotExpires.toString("dd/MM/yyyy")) : QString())
                                          + (item.components.isEmpty() ? QString() : "\n" + QObject::tr("common_each_includes").arg(item.components)));
        m_cartTable->setRowHeight(i, item.components.isEmpty() ? 48 : 68); // lo que incluye va en otro renglón
        name->setToolTip(QObject::tr("sell_each_value").arg(item.title,
                                                    item.byWeight ? "$" + QString::number(item.unitPrice * 1000, 'f', 2) + "/" + unitName(item.byWeight)
                                                                  : "$" + QString::number(item.unitPrice, 'f', 2),
                                                    item.discount > 0 ? QObject::tr("sell_discount_value").arg(item.discount, 0, 'f', 2) : QString())
                         + (item.components.isEmpty() ? QString() : "\n" + QObject::tr("common_each_includes").arg(item.components))); // completo: en la línea puede cortarse
        m_cartTable->setItem(i, 1, name);
        auto *amount = new QTableWidgetItem(QString("$%1").arg(item.subtotal(), 0, 'f', 2));
        amount->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_cartTable->setItem(i, 2, amount);
    }
    updateTotalLabel();
    CustomerDisplay::showTicket(m_cart);
}

void SalesWidget::stepQuantity(int row, int delta) {
    if (row < 0 || row >= m_cart.size()) return;
    if (m_cart[row].quantity + delta <= 0) {
        m_cartTable->selectRow(row);
        return onRemoveSelected(); // − en la última pieza: quita la línea
    }
    if (delta < 0 && !Authorization::request(this, Perm::Cancelar, QObject::tr("sell_lower_action"))) return;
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
        auto *chip = new QPushButton(name.isEmpty() ? QObject::tr("common_all") : name);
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
        lines.append(QJsonObject{{"title", it.title}, {"qty", it.quantity}, {"byWeight", it.byWeight != ByPiece}, {"byVolume", it.byWeight == ByVolume}, {"total", it.subtotal()}});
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
    m_tableCombo->addItem(QObject::tr("sell_choose_table"), -1);
    m_tableCombo->addItem(QObject::tr("sell_counter"), Counter);
    for (const DiningTable &t : RestaurantRepository::tables())
        if (t.sessionId >= 0 && t.joinedToId < 0) m_tableCombo->addItem(t.name + " · " + t.waiterName, t.id);
    int index = m_counter ? 1 : 0;
    for (int i = 2; i < m_tableCombo->count(); ++i)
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
    if (m_tableSession >= 0) m_counter = false; // también si la manda el teléfono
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
    double discount = 0, pieces = 0;
    for (const auto &it : m_cart) {
        discount += it.discount;
        pieces += it.byWeight ? 1 : it.quantity; // cada pesada cuenta como un artículo
    }
    m_cartEmpty->setVisible(m_cart.isEmpty());
    m_chargeBtn->setEnabled(!m_cart.isEmpty());
    m_cancelBtn->setEnabled(!m_cart.isEmpty());
    m_subtotalLabel->setText(QObject::tr("sell_items_count").arg(pieces, 0, 'g', 6)
                             + (discount > 0 ? QObject::tr("sell_subtotal_discount").arg(total + discount, 0, 'f', 2).arg(discount, 0, 'f', 2)
                                           : QObject::tr("sell_subtotal").arg(total, 0, 'f', 2))
                             + (m_voucher ? QObject::tr("sell_voucher_value").arg(m_voucher->code).arg(m_voucherAmount, 0, 'f', 2) : QString()));
    m_totalLabel->setText(QString("$%1").arg(total, 0, 'f', 2));
    m_chargeBtn->setText(QObject::tr("sell_charge_f12").arg(total, 0, 'f', 2));
    m_ticketTitle->setText(m_tableSession >= 0 && !m_tableName.isEmpty() ? m_tableName
                           : m_orderId >= 0                             ? QObject::tr("sell_order").arg(m_orderId)
                                                                        : QObject::tr("common_ticket"));
    const bool anyToPrepare = std::any_of(m_cart.cbegin(), m_cart.cend(), [this](const SaleItem &it) { return toPrepare(it); });
    m_barBtn->setVisible(anyToPrepare);
    m_takeawayCheck->setVisible(anyToPrepare && !(m_counter && m_delivery.isSet())); // a domicilio ya es para llevar
    m_deliveryBtn->setVisible(m_counter && !m_cart.isEmpty());
    const QString delivery = QObject::tr("ticket_delivery") + (m_delivery.isSet() ? ": " + m_delivery.address : "…");
    m_deliveryBtn->setText(m_deliveryBtn->fontMetrics().elidedText(delivery, Qt::ElideRight, 290).replace('&', "&&"));
    m_barBtn->setText(QObject::tr("sell_bar_order_f10") + (m_orderName.isEmpty() ? QString() : ": " + QString(m_orderName).replace('&', "&&")));
    m_orderBtn->setVisible(m_customer.id >= 0 && m_tableSession < 0 && m_orderId < 0); // un pedido se crea con un cliente
    refreshTabs();
}

bool SalesWidget::hasPendingSale() const {
    return !m_cart.isEmpty() || m_tickets.size() > 1; // los que esperan nunca están vacíos (ver switchTicket)
}

SalesWidget::Ticket SalesWidget::currentTicket() const {
    return {m_tickets[m_current].number, m_cart, m_customer, m_customerDiner, m_tableSession, m_tableName, m_orderId, m_voucher, m_orderName, m_takeawayCheck->isChecked(), m_counter, m_delivery};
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
    m_orderName = t.orderName;
    m_takeawayCheck->setChecked(t.takeaway);
    m_counter = t.counter;
    m_delivery = t.delivery;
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
                             : t.orderId >= 0                               ? QObject::tr("sell_order").arg(t.orderId)
                             : t.customer.id >= 0                           ? t.customer.name
                                                                            : QObject::tr("sell_ticket").arg(t.number);
        m_tabs->setTabText(i, m_tabs->fontMetrics().elidedText(name, Qt::ElideRight, 110).replace('&', "&&"));
        m_tabs->setTabToolTip(i, QString("%1 · $%2").arg(name.toHtmlEscaped()).arg(total, 0, 'f', 2));
    }
    m_tabs->setCurrentIndex(m_current);
    m_tabs->setVisible(m_tickets.size() > 1);
}

void SalesWidget::onRemoveSelected() {
    const int row = currentLine();
    if (row < 0) return;
    if (!Authorization::request(this, Perm::Cancelar, QObject::tr("sell_remove_product"))) return m_barcodeEdit->setFocus();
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
    if (!Authorization::request(this, Perm::Descuentos, QObject::tr("sell_give_discount"))) return m_barcodeEdit->setFocus();

    bool ok;
    double discount = QInputDialog::getDouble(this, QObject::tr("sell_discount"), QObject::tr("sell_discount_amount_line"),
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
        QMessageBox::information(this, QObject::tr("sell_empty_cart"), QObject::tr("sell_add_least_one_product_before"));
        return;
    }
    // Después de un corte la caja queda cerrada: para cobrar hay que abrirla contando el dinero.
    if (!SaleRepository::isDrawerOpen() && !CashCutWidget::openDrawer(this)) return;
    if (!Authorization::request(this, Perm::Ventas, QObject::tr("sell_charge_sale"))) return;
    // El pedido se marca cobrado en la central: con la venta guardada solo en esta caja quedaría pendiente.
    if (m_orderId >= 0 && (DatabaseManager::instance().db(), DatabaseManager::instance().isOffline())) {
        QMessageBox::information(this, QObject::tr("common_order"), QObject::tr("sell_no_connection_central_database_charge"));
        return;
    }
    if (StoreConfigRepository::load().restaurant && m_tableSession < 0 && !m_counter) {
        QMessageBox::information(this, QObject::tr("sell_table"), QObject::tr("sell_choose_ticket_table_before_charging"));
        return m_tableCombo->setFocus();
    }

    double due = 0;
    for (const auto &it : m_cart) due += it.subtotal();
    // Ventana de cobro: un botón por medio, en dos columnas. "Mixto" abre aquí mismo cuánto va con cada medio.
    QDialog ask(this);
    ask.setWindowTitle(QObject::tr("sell_charge_button"));
    auto *askLayout = new QVBoxLayout(&ask);
    auto *totalLabel = new QLabel(QObject::tr("sell_amount_due").arg(due, 0, 'f', 2));
    QFont totalFont = totalLabel->font();
    totalFont.setPointSizeF(totalFont.pointSizeF() * 1.6);
    totalFont.setBold(true);
    totalLabel->setFont(totalFont);
    totalLabel->setAlignment(Qt::AlignCenter);
    askLayout->addWidget(totalLabel);
    askLayout->addWidget(new QLabel(QObject::tr("sell_how_customer_paying")));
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
    QPushButton *cashBtn = methodButton("efectivo", QObject::tr("sell_cash_e_enter"), Qt::Key_E, 0, 0);
    cashBtn->setIcon(Theme::icon("cash-register"));
    cashBtn->setDefault(true);
    methodButton("tarjeta", QObject::tr("sell_card"), Qt::Key_T, 0, 1);
    methodButton("transferencia", QObject::tr("sell_transfer_qr_q"), Qt::Key_Q, 1, 0);
    methodButton("vales", QObject::tr("sell_vouchers_v"), Qt::Key_V, 1, 1);
    auto *mixedBtn = new QPushButton(QObject::tr("sell_mixed_m"));
    mixedBtn->setMinimumHeight(48);
    mixedBtn->setShortcut(Qt::Key_M);
    mixedBtn->setAutoDefault(false);
    mixedBtn->setCheckable(true);
    if (SessionManager::instance().currentUser().has(Perm::Fiado)) {
        auto *creditBtn = methodButton("fiado", QObject::tr("sell_credit_f"), Qt::Key_F, 2, 1);
        creditBtn->setEnabled(m_customer.id >= 0 && due >= 0.005);
        if (m_customer.id < 0) creditBtn->setToolTip(QObject::tr("sell_credit_choose_customer"));
        grid->addWidget(mixedBtn, 2, 0);
    } else {
        grid->addWidget(mixedBtn, 2, 0, 1, 2);
    }
    askLayout->addLayout(grid);

    // Pago mixto: se marca cada medio que usa el cliente y cuánto; lo que falte es efectivo.
    auto *mixedBox = new QGroupBox(QObject::tr("sell_split_payment_how_much_each"));
    auto *mixedForm = new QFormLayout(mixedBox);
    struct Part { QCheckBox *check; QDoubleSpinBox *spin; };
    QVector<Part> parts;
    for (const QString &name : {QObject::tr("common_card"), QObject::tr("settings_transfer"), QObject::tr("common_vouchers")}) {
        auto *check = new QCheckBox(name);
        auto *spin = new QDoubleSpinBox();
        spin->setCursor(Qt::PointingHandCursor);
        spin->setRange(0, due);
        spin->setDecimals(2);
        spin->setPrefix("$ ");
        spin->setEnabled(false);
        spin->setAccessibleName(QObject::tr("sell_amount").arg(name));
        mixedForm->addRow(check, spin);
        parts.append({check, spin});
    }
    auto *restLabel = new QLabel();
    mixedForm->addRow(restLabel);
    auto *mixedOk = new QPushButton(QObject::tr("sell_continue_enter"));
    mixedOk->setAutoDefault(false);
    mixedForm->addRow(mixedOk);
    mixedBox->setVisible(false);
    askLayout->addWidget(mixedBox);
    auto *terminalCheck = new QCheckBox(QObject::tr("point_charge_here")); // sin marcar: a mano, en cualquier terminal
    terminalCheck->setCursor(Qt::PointingHandCursor);
    terminalCheck->setChecked(!PointDialog::terminal().isEmpty());
    if (!terminalCheck->isChecked()) terminalCheck->hide();
    askLayout->addWidget(terminalCheck);
    auto partsSum = [&parts] {
        double sum = 0;
        for (const Part &p : parts) sum += p.spin->value();
        return sum;
    };
    auto updateRest = [&] {
        const double rest = due - partsSum();
        restLabel->setText(rest > -0.005 ? QObject::tr("sell_cash_rest").arg(qMax(0.0, rest), 0, 'f', 2)
                                         : QObject::tr("sell_exceeds_total").arg(-rest, 0, 'f', 2));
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
            QMessageBox::information(&ask, QObject::tr("sell_mixed_payment"), QObject::tr("sell_total_too_small_split_charge"));
            return;
        }
        mixedBox->setVisible(on);
        cashBtn->setDefault(!on); // Enter: efectivo, o continuar con el mixto
        mixedOk->setDefault(on);
        if (on) parts[0].check->setFocus();
        ask.adjustSize();
    });
    connect(mixedOk, &QPushButton::clicked, &ask, [&] { method = "mixto"; ask.accept(); });
    auto *cancelBtn = new QPushButton(QObject::tr("common_cancel_esc"));
    cancelBtn->setAutoDefault(false);
    connect(cancelBtn, &QPushButton::clicked, &ask, &QDialog::reject);
    auto *cancelRow = new QHBoxLayout();
    cancelRow->addStretch();
    cancelRow->addWidget(cancelBtn);
    askLayout->addLayout(cancelRow);
    askLayout->setSizeConstraint(QLayout::SetFixedSize); // se encoge al cerrar el mixto
    if (ask.exec() != QDialog::Accepted || method.isEmpty()) return;

    double cardPart = 0, valePart = 0, transferPart = 0, creditPart = 0;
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
        dlg.setWindowTitle(QObject::tr("sell_voucher_payment"));
        dlg.setInputMode(QInputDialog::DoubleInput);
        dlg.setDoubleRange(0.01, 99999999); // como el fondo de caja
        dlg.setDoubleDecimals(2);
        dlg.setOkButtonText(QObject::tr("sell_ok_enter"));
        dlg.setCancelButtonText(QObject::tr("common_cancel_esc"));
        auto text = [due](double vales) {
            return QObject::tr("sell_total_how_much_customer_vouchers")
                .arg(due, 0, 'f', 2)
                .arg(vales < due ? QObject::tr("sell_remaining_cash").arg(due - vales, 0, 'f', 2)
                                 : QObject::tr("sell_left_over_vouchers_give_no").arg(vales - due, 0, 'f', 2));
        };
        dlg.setDoubleValue(due);
        dlg.setLabelText(text(due));
        connect(&dlg, &QInputDialog::doubleValueChanged, &dlg, [&](double v) { dlg.setLabelText(text(v)); });
        if (dlg.exec() != QDialog::Accepted) return;
        const double given = dlg.doubleValue();
        if (given - due >= 0.005
            && QMessageBox::question(this, QObject::tr("sell_voucher_payment"),
                                     QObject::tr("sell_vouchers_add_up_more_total")
                                         .arg(given, 0, 'f', 2).arg(given - due, 0, 'f', 2)) != QMessageBox::Yes)
            return;
        valePart = qMin(given, due);
    }

    if (method == "fiado") {
        const auto customer = CustomerRepository::find(m_customer.id); // su saldo de ahora: otra caja pudo fiarle o cobrarle
        if (!customer) return void(QMessageBox::warning(this, QObject::tr("common_credit"), QObject::tr("sell_credit_customer_gone")));
        QInputDialog dlg(this);
        dlg.setWindowTitle(QObject::tr("common_credit"));
        dlg.setInputMode(QInputDialog::DoubleInput);
        dlg.setDoubleRange(0, due - 0.01); // con todo pagado no hay nada que fiar
        dlg.setDoubleDecimals(2);
        dlg.setOkButtonText(QObject::tr("sell_ok_enter"));
        dlg.setCancelButtonText(QObject::tr("common_cancel_esc"));
        const auto text = [&](double paid) {
            return QObject::tr("sell_credit_down_payment").arg(customer->name).arg(due, 0, 'f', 2).arg(customer->balance, 0, 'f', 2)
                .arg(customer->balance + due - paid, 0, 'f', 2);
        };
        dlg.setLabelText(text(0));
        connect(&dlg, &QInputDialog::doubleValueChanged, &dlg, [&](double v) { dlg.setLabelText(text(v)); });
        if (dlg.exec() != QDialog::Accepted) return;
        if (!Authorization::request(this, Perm::Fiado, QObject::tr("sell_credit_auth").arg(due - dlg.doubleValue(), 0, 'f', 2).arg(customer->name))) return;
        creditPart = due - dlg.doubleValue();
    }

    // Efectivo (o su parte en un mixto, o el anticipo de lo fiado): con cuánto paga el cliente y cuánto cambio se le da.
    const double cashDue = method == "tarjeta" || method == "transferencia" ? 0 : qRound64((due - cardPart - valePart - transferPart - creditPart) * 100) / 100.0;
    double received = cashDue;
    if (cashDue > 0) {
        QInputDialog dlg(this);
        dlg.setWindowTitle(QObject::tr("sell_cash_payment"));
        dlg.setInputMode(QInputDialog::DoubleInput);
        dlg.setDoubleRange(cashDue, 99999999); // menos de lo que se debe no alcanza
        dlg.setDoubleDecimals(2);
        dlg.setDoubleValue(cashDue);
        dlg.setOkButtonText(QObject::tr("sell_charge_enter"));
        dlg.setCancelButtonText(QObject::tr("common_cancel_esc"));
        auto text = [cashDue](double paid) {
            return QObject::tr("sell_pay_cash_change_how_much")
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
    sale.creditAmount = qRound64(creditPart * 100) / 100.0;
    sale.cashReceived = received;
    if (m_voucher) sale.voucherCode = m_voucher->code;
    const auto voucher = m_voucher; // vaciar el carrito lo quita

    if (m_customer.id >= 0) {
        sale.customerId = m_customer.id;
        sale.customerName = m_customer.name;
        sale.customerRfc = m_customer.rfc;
        sale.customerNumber = m_customer.number;
    }
    const QString orderName = m_orderName; // vaciar el carrito lo quita
    sale.orderName = orderName.isEmpty() ? sale.customerName : orderName;
    const Delivery delivery = m_delivery; // igual
    if (m_counter) sale.delivery = delivery; // si al final se eligió una mesa, no se entrega
    sale.takeaway = m_takeawayCheck->isChecked() || sale.delivery.isSet();
    const bool counter = m_counter; // con los diálogos abiertos el teléfono puede traer una mesa
    sale.orderId = m_orderId;
    sale.tableSession = m_tableSession;
    // Vacía el carrito antes de los diálogos: lo que llegue del teléfono mientras tanto es del siguiente cliente.
    sale.items = std::exchange(m_cart, {});
    refreshCartTable();
    const auto restoreTicket = [&] {
        m_cart = sale.items + m_cart;
        m_orderName = orderName;
        m_takeawayCheck->setChecked(sale.takeaway);
        m_delivery = delivery;
        const auto again = voucher ? PromotionRepository::findVoucher(voucher->code) : std::nullopt;
        if (again && !again->usedAt.isValid()) m_voucher = again; // la falla fue otra: el vale sigue puesto
        refreshCartTable();
    };
    // Al final, con lo demás ya confirmado: desde aquí lo único que falta es registrar la venta.
    const double toCard = method == "tarjeta" ? sale.total() : cardPart;
    if (terminalCheck->isChecked() && toCard >= 0.005 && !PointDialog::charge(this, toCard, sale)) return restoreTicket();

    bool closeFailed = false;
    bool saved = SaleRepository::create(sale, &closeFailed);
    // El cliente ya pagó: si el pedido o la mesa ya no se puede cerrar, el cajero decide si la venta se guarda sola.
    const bool unlinked = closeFailed
        && QMessageBox::question(this, QObject::tr("sell_charge_sale"), QObject::tr("sell_charge_without_closing"),
                                 QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes;
    if (unlinked) {
        sale.orderId = sale.tableSession = -1;
        saved = SaleRepository::create(sale);
    }
    if (!saved) {
        restoreTicket();
        if (closeFailed && !unlinked) return; // ya se le explicó
        QMessageBox::critical(this, QObject::tr("common_error"),
                              voucher && !m_voucher ? QObject::tr("sell_sale_could_not_recorded_voucher").arg(voucher->code)
                                                    : QObject::tr("sell_could_not_record_sale"));
        return; // si se pagó en la terminal, ese cobro sigue guardado y se ofrece al volver a cobrar
    }
    if (!sale.cardReference.isEmpty()) PointPayment::clear();
    if (sale.creditAmount > 0)
        if (const auto c = CustomerRepository::find(sale.customerId)) sale.customerBalance = c->balance;
    CustomerDisplay::showThanks(received - cashDue);

    TelegramService::notify("ventas", QObject::tr("sell_sale_number_seller_total_payment")
                                          .arg(sale.pending ? QObject::tr("sell_pending_offline") : QString("#%1").arg(sale.id), sale.sellerName,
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

    m_orderId = -1;
    setCustomer({}); // el siguiente cobro empieza sin cliente
    loadProducts(); // las existencias de las tarjetas ya bajaron
    if (std::exchange(m_tableSession, -1) >= 0) refreshTables();
    // Cobrado sin conexión: el pedido y la mesa están en la central y siguen abiertos.
    if (sale.pending && sale.orderId >= 0)
        QMessageBox::warning(this, QObject::tr("common_order"), QObject::tr("sell_sale_recorded_but_order_could"));
    if (sale.pending && sale.tableSession >= 0)
        QMessageBox::warning(this, QObject::tr("sell_table"), QObject::tr("sell_sale_recorded_but_could_not"));
    if (sale.tableSession >= 0) RestaurantRepository::loadTable(sale);
    // Antes de la comanda: el cajero necesita dar el cambio aunque la impresión falle o pregunte.
    const bool drawer = cashDue > 0 && QSettings().value("ticket/drawer").toBool();
    const bool printed = drawer && TicketPrinter::openDrawerAndPrint(sale, cfg);
    if (drawer && !printed)
        QMessageBox::warning(this, QObject::tr("common_cash_drawer"), QObject::tr("sell_sale_recorded_but_drawer_could"));
    // Antes del ticket, que puede abrir su ventana: así ya se va preparando.
    if (!cfg.restaurant || counter) printBarOrder(sale, cfg); // lo de una mesa ya salió al pedirlo
    if (!printed) TicketPrinter::printSaleTicket(sale, cfg, this);
    const double change = received - cashDue;
    QMessageBox::information(this, QObject::tr("sell_sale_completed"),
                             // El cambio, en grande: es lo que el cajero necesita leer.
                             change >= 0.005 ? QObject::tr("sell_sale_recorded_successfully_change_give").toHtmlEscaped().replace("\n", "<br>")
                                                   .replace("$%1", "<br><span style=\"font-size:26pt; font-weight:bold\">$%1</span>").arg(change, 0, 'f', 2)
                                             : QObject::tr("sell_sale_recorded_successfully"));
}

void SalesWidget::onBarOrder() {
    if (m_barBtn->isHidden()) return; // F10 sin nada que preparar
    QDialog dlg(this);
    dlg.setWindowTitle(QObject::tr("sell_order_slip"));
    dlg.setMinimumWidth(420);
    auto *form = new QFormLayout(&dlg);
    auto *name = new QLineEdit(m_orderName.isEmpty() ? m_customer.name : m_orderName);
    name->setMaxLength(60);
    form->addRow(QObject::tr("sell_bar_order_name"), name);
    QHash<int, QLineEdit *> notes; // por posición: con la ventana abierta el teléfono solo agrega líneas al final
    for (int i = 0; i < m_cart.size(); ++i) {
        const SaleItem &it = m_cart[i];
        if (!toPrepare(it)) continue;
        auto *note = new QLineEdit(it.note);
        note->setMaxLength(100);
        note->setPlaceholderText(QObject::tr("sell_bar_order_note"));
        note->setAccessibleName(it.title + ": " + QObject::tr("sell_bar_order_note"));
        form->addRow(QString("%1  %2").arg(Product::quantityText(it.quantity, it.byWeight), it.title), note);
        notes.insert(i, note);
    }
    auto *when = new QLabel(QObject::tr("sell_bar_order_when"));
    when->setObjectName("hint");
    when->setWordWrap(true);
    form->addRow(when);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(buttons);
    if (dlg.exec() == QDialog::Accepted) {
        if (!m_delivery.isSet() || !name->text().trimmed().isEmpty()) m_orderName = name->text().trimmed(); // el repartidor lo necesita
        for (auto it = notes.cbegin(); it != notes.cend(); ++it)
            if (it.key() < m_cart.size()) m_cart[it.key()].note = it.value()->text().trimmed();
        refreshCartTable();
    }
    m_barcodeEdit->setFocus();
}

void SalesWidget::onDelivery() {
    QDialog dlg(this);
    dlg.setWindowTitle(QObject::tr("ticket_delivery"));
    dlg.setMinimumWidth(460);
    auto *form = new QFormLayout(&dlg);
    auto *name = new QLineEdit(m_orderName.isEmpty() ? m_customer.name : m_orderName);
    name->setMaxLength(60);
    auto *phone = new QLineEdit(m_delivery.isSet() ? m_delivery.phone : m_customer.phone);
    phone->setMaxLength(30);
    auto *address = new QLineEdit(m_delivery.address);
    address->setMaxLength(200);
    address->setPlaceholderText(QObject::tr("sell_delivery_address_hint"));
    auto *coords = new QLineEdit(m_delivery.coords);
    coords->setPlaceholderText(QObject::tr("sell_delivery_coords_hint"));
    form->addRow(QObject::tr("common_name"), name);
    form->addRow(QObject::tr("common_phone"), phone);
    form->addRow(QObject::tr("sell_delivery_address"), address);
    form->addRow(QObject::tr("sell_delivery_coords"), coords);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, [&] {
        Customer c; // las mismas reglas de nombre y teléfono que en Clientes
        c.name = name->text();
        c.phone = phone->text();
        const Delivery d{address->text().simplified(), phone->text().trimmed(), Delivery::parseCoords(coords->text())};
        QString error = CustomerRepository::validate(c);
        if (error.isEmpty() && !d.isSet()) error = QObject::tr("sell_delivery_address_required");
        if (error.isEmpty() && d.coords.isEmpty() && !coords->text().trimmed().isEmpty()) error = QObject::tr("sell_delivery_coords_invalid");
        if (!error.isEmpty()) return void(QMessageBox::warning(&dlg, QObject::tr("common_check_data"), error));
        m_orderName = c.name;
        m_delivery = d;
        dlg.accept();
    });
    if (m_delivery.isSet()) {
        auto *remove = buttons->addButton(QObject::tr("sell_delivery_remove"), QDialogButtonBox::ResetRole);
        connect(remove, &QPushButton::clicked, &dlg, [&] {
            m_delivery = {};
            dlg.accept();
        });
    }
    if (dlg.exec() == QDialog::Accepted) refreshCartTable();
    m_barcodeEdit->setFocus();
}

void SalesWidget::printBarOrder(const Sale &sale, const StoreConfig &config) {
    while (!(config.restaurant ? TicketPrinter::printCounterOrder(sale) : TicketPrinter::printBarOrder(sale, config.prepCategories, this)))
        if (QMessageBox::warning(this, QObject::tr("sell_order_slip"), QObject::tr("sell_bar_order_not_printed"),
                                 QMessageBox::Retry | QMessageBox::Ignore, QMessageBox::Retry) != QMessageBox::Retry) break;
}

void SalesWidget::onReprint() {
    SaleSearchDialog dlg(this, true);
    const bool accepted = dlg.exec() == QDialog::Accepted;
    if (accepted && dlg.barOrder()) { // sin autorización: no es comprobante de nada, y la barra la necesita ya
        Sale sale = dlg.sale();
        sale.reprint = true;
        SaleRepository::loadCancellation(sale);
        RestaurantRepository::loadTable(sale);
        if (sale.cancelledAt.isValid()) QMessageBox::information(this, QObject::tr("sell_order_slip"), QObject::tr("sell_bar_order_cancelled").arg(sale.id));
        else if (!sale.tableName.isEmpty()) QMessageBox::information(this, QObject::tr("sell_order_slip"), QObject::tr("sell_order_slip_table").arg(sale.id));
        else printBarOrder(sale, StoreConfigRepository::load());
    } else if (accepted
        && Authorization::request(this, Perm::Reimprimir, QObject::tr("sell_reprint_receipt").arg(dlg.saleId()))) {
        Sale sale = dlg.sale();
        sale.reprint = true;
        SaleRepository::loadCancellation(sale); // si ya se canceló, la copia lo dice
        RestaurantRepository::loadTable(sale);
        SaleRepository::loadComponents(sale.items);
        TicketPrinter::printSaleTicket(sale, StoreConfigRepository::load(), this);
        TelegramService::notify("reimpresiones", QObject::tr("sell_receipt_reprinted_sale_total_reprinted")
                                                     .arg(QString::number(sale.id), QString::number(sale.total(), 'f', 2),
                                                          SessionManager::instance().currentUser().fullName));
    }
    m_barcodeEdit->setFocus();
}

double SalesWidget::customerDiscount(const SaleItem &item) const {
    if (!m_customerDiner.isEmpty() && item.diner != m_customerDiner) return 0; // cuenta separada: no es lo suyo
    return qRound64(item.quantity * item.unitPrice * m_customer.discount) / 100.0; // % del importe, a centavos
}

void SalesWidget::setCustomer(const Customer &customer, const QString &onlyDiner) {
    m_customer = customer;
    m_customerDiner = customer.id < 0 ? QString() : onlyDiner;
    const QString text = customer.id < 0 ? QObject::tr("sell_customer_f7_walk")
                                         : QObject::tr("sell_customer_f7_off").arg(customer.name).arg(customer.discount, 0, 'g', 4)
                                               .arg(m_customerDiner.isEmpty() ? QString() : QObject::tr("sell_what_ordered") + m_customerDiner);
    m_customerBtn->ensurePolished(); // mide con las negritas del estilo
    m_customerBtn->setText(m_customerBtn->fontMetrics().elidedText(text, Qt::ElideRight, 310).replace('&', "&&"));
    m_customerBtn->setToolTip(text.toHtmlEscaped() + "<br>" + QObject::tr("sell_choose_customer_discount_applies_each"));
    refreshCartTable();
}

void SalesWidget::onChooseCustomer() {
    const QVector<Customer> customers = CustomerRepository::all();
    QStringList names{QObject::tr("sell_walk_customer_no_discount")};
    for (const Customer &c : customers)
        names << QString("%1%2 · %3 · %4 %").arg(c.number.isEmpty() ? QString() : c.number + " · ", c.name, c.phone).arg(c.discount, 0, 'g', 4);
    bool ok = false;
    const QString chosen = QInputDialog::getItem(this, QObject::tr("common_customer"), QObject::tr("sell_choose_customer_changing_recalculates_ticket"),
                                                 names, 0, false, &ok);
    if (!ok) return;
    const int index = names.indexOf(chosen) - 1;
    setCustomer(index >= 0 ? customers[index] : Customer{});
    m_barcodeEdit->setFocus();
}

void SalesWidget::onCreateOrder() {
    if (!m_orderBtn->isVisible()) return; // F8 sin cliente, o con una mesa o un pedido en el ticket
    if (m_voucher) {
        QMessageBox::information(this, QObject::tr("sell_create_order"), QObject::tr("sell_remove_voucher_ticket_before_creating"));
        return;
    }
    QDialog dlg(this);
    dlg.setWindowTitle(QObject::tr("sell_create_order"));
    auto *layout = new QVBoxLayout(&dlg);
    auto *who = new QLabel(QObject::tr("sell_order_value").arg(m_customer.name));
    who->setObjectName("panelTitle");
    layout->addWidget(who);

    // Lo que ya está en el ticket.
    double ticketTotal = 0;
    QStringList lines;
    for (const SaleItem &it : m_cart) {
        ticketTotal += it.subtotal();
        lines << QObject::tr("sell_item_line")
                     .arg(it.byWeight ? QString::number(it.quantity / 1000, 'f', 3) + unitSuffix(it.byWeight) : QString::number(it.quantity, 'g', 6), it.title)
                     .arg(it.subtotal(), 0, 'f', 2);
    }
    auto *ticket = new QLabel(lines.isEmpty() ? QObject::tr("sell_ticket_empty_add_below_what")
                                              : QObject::tr("sell_ticket_value").arg(lines.join('\n')));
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
    auto *box = new QGroupBox(QObject::tr("sell_custom_products_what_not_registered"));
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
        summary->setText(quote ? QObject::tr("sell_saved_printed_quote").arg(total, 0, 'f', 2)
                               : QObject::tr("sell_saved_printed_order").arg(total, 0, 'f', 2));
    };
    const auto addRow = [&] {
        auto *w = new QWidget();
        auto *grid = new QGridLayout(w);
        grid->setContentsMargins(0, 4, 0, 4);
        grid->setSpacing(10);
        Row r{w, new QLineEdit(), new QPlainTextEdit(), new QSpinBox(), new QDoubleSpinBox()};
        r.name->setPlaceholderText(QObject::tr("sell_what_e_g_3_tier"));
        r.name->setAccessibleName(QObject::tr("sell_custom_product"));
        r.details->setPlaceholderText(QObject::tr("sell_customer_requirements_size_colors_flavor"));
        r.details->setFixedHeight(96); // unas 4 líneas
        r.details->setTabChangesFocus(true);
        r.details->setAccessibleName(QObject::tr("sell_customer_requirements"));
        r.qty->setRange(1, 9999);
        r.qty->setSuffix(QObject::tr("common_pcs"));
        r.qty->setCursor(Qt::PointingHandCursor);
        r.qty->setAccessibleName(QObject::tr("common_quantity"));
        r.price->setRange(0, 999999);
        r.price->setDecimals(2);
        r.price->setPrefix("$ ");
        r.price->setSpecialValueText(QObject::tr("common_price_agreed")); // 0
        r.price->setCursor(Qt::PointingHandCursor);
        r.price->setToolTip(QObject::tr("sell_price_per_piece_hint"));
        r.price->setAccessibleName(QObject::tr("sell_price_per_piece"));
        auto *remove = new QPushButton();
        Theme::makeDanger(remove);
        remove->setToolTip(QObject::tr("sell_remove_custom_product"));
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
    auto *addBtn = new QPushButton(Theme::icon("plus"), QObject::tr("sell_add_custom_product"));
    connect(addBtn, &QPushButton::clicked, &dlg, addRow);
    contentLayout->addWidget(box);
    contentLayout->addStretch();
    layout->addWidget(addBtn, 0, Qt::AlignLeft);
    layout->addWidget(summary);
    if (m_cart.isEmpty()) addRow();
    update();

    auto *buttons = new QDialogButtonBox();
    auto *saveBtn = buttons->addButton(QObject::tr("sell_save_print"), QDialogButtonBox::AcceptRole);
    saveBtn->setObjectName("primary");
    buttons->addButton(QObject::tr("common_cancel_esc"), QDialogButtonBox::RejectRole);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, [&] {
        for (const Row &r : custom)
            if (r.name->text().trimmed().isEmpty()) {
                QMessageBox::information(&dlg, QObject::tr("sell_create_order"), QObject::tr("sell_enter_what_each_custom_product"));
                return r.name->setFocus();
            }
        if (m_cart.isEmpty() && custom.isEmpty())
            return void(QMessageBox::information(&dlg, QObject::tr("sell_create_order"), QObject::tr("sell_add_least_one_product_order")));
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
        order.items.append({-1, it.productId, it.title, QString(), it.quantity, it.unitPrice, it.discount, it.byWeight, it.lotId});
    for (const Row &r : custom)
        order.items.append({-1, -1, r.name->text().trimmed(), r.details->toPlainText().simplified(), double(r.qty->value()), r.price->value(), 0, ByPiece});
    if (!OrderRepository::create(order)) {
        QMessageBox::critical(this, QObject::tr("sell_create_order"), QObject::tr("sell_could_not_save_order_orders"));
        return m_barcodeEdit->setFocus();
    }
    TelegramService::notify("pedidos", QObject::tr("sell_customer_total_served")
                                           .arg(order.isQuote() ? QObject::tr("common_quote") : QObject::tr("common_order"), QString::number(order.id), order.customerName,
                                                QString::number(order.total(), 'f', 2), order.sellerName));
    m_cart.clear();
    setCustomer({}); // también repinta
    TicketPrinter::printOrder(order, StoreConfigRepository::load(), this);
    QMessageBox::information(this, QObject::tr("sell_create_order"),
                             (order.isQuote() ? QObject::tr("sell_quote_saved_no") : QObject::tr("sell_order_saved_no")).arg(order.id)
                                 + QObject::tr("sell_can_find_orders_where_charged"));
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
        s.lotId = it.lotId;
        if (const auto lot = it.lotId > 0 ? LotRepository::find(it.lotId) : std::nullopt) s.lotExpires = lot->expires;
        if (const auto p = it.productId > 0 ? ProductRepository::findById(it.productId) : std::nullopt) s.category = p->category;
        m_cart.append(s);
    }
    m_orderId = order.id;
    const auto customer = order.customerId >= 0 ? CustomerRepository::find(order.customerId) : std::nullopt;
    setCustomer(customer.value_or(Customer{})); // recalcula descuentos y repinta
    m_barcodeEdit->setFocus();
    return true;
}
