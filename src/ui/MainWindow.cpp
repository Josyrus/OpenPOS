#include "include/Theme.h"
#include "include/Motion.h"
#include "include/MainWindow.h"
#include "include/MigrationDialog.h"
#include "include/SalesWidget.h"
#include "include/CustomerDisplay.h"
#include "include/Authorization.h"
#include "include/PromotionsWidget.h"
#include "include/CustomerWidget.h"
#include "include/SupplierWidget.h"
#include <QShortcut>
#include <QCloseEvent>
#include <QApplication>
#include "include/ReturnsWidget.h"
#include "include/CashCutWidget.h"
#include "include/ProductManagementWidget.h"
#include "include/UserManagementWidget.h"
#include "include/StoreConfigWidget.h"
#include "include/AdminLogsWidget.h"
#include "include/TablesWidget.h"
#include "include/StatsWidget.h"
#include "include/OrdersWidget.h"
#include "../services/include/TicketPrinter.h"
#include "../services/include/SessionManager.h"
#include "../services/include/ScannerServer.h"
#include "../database/include/UserRepository.h"
#include "../services/include/PhoneApi.h"
#include "../services/include/TelegramService.h"
#include "../services/include/MenuServer.h"
#include "../database/include/DatabaseManager.h"
#include <QSettings>
#include <QTimer>
#include <QFileInfo>
#include "../database/include/StoreConfigRepository.h"
#include <QListWidget>
#include <QStackedWidget>
#include <QScrollArea>
#include <QHBoxLayout>
#include <QWidget>
#include <QLabel>
#include <QVBoxLayout>
#include <QStatusBar>
#include <QStyle>
#include <QFrame>
#include <QPushButton>
#include <QMessageBox>
#include "include/LoginWindow.h"

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent) {
    StoreConfig cfg = StoreConfigRepository::load();
    m_restaurant = cfg.restaurant;
    const User &user = SessionManager::instance().currentUser();
    setWindowTitle(QObject::tr("main_pos").arg(cfg.storeName, user.fullName));
    resize(1280, 780);

    auto *central = new QWidget();
    auto *root = new QVBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Barra superior: logo y nombre, secciones (si no van a un lado, ver arrangeNav) y usuario.
    auto *topBar = new QFrame();
    topBar->setObjectName("topBar");
    auto *topLayout = m_topLayout = new QHBoxLayout(topBar);
    topLayout->setContentsMargins(16, 0, 12, 0);
    topLayout->setSpacing(6);
    m_navToggle = new QPushButton(Theme::barIcon("menu-2-w"), QString());
    m_navToggle->setObjectName("navToggle");
    m_navToggle->setIconSize(QSize(24, 24));
    m_navToggle->setCursor(Qt::PointingHandCursor);
    m_navToggle->setShortcut(QKeySequence("Ctrl+B"));
    m_navToggle->setToolTip(QObject::tr("main_toggle_sidebar") + " (Ctrl+B)");
    m_navToggle->setAccessibleName(QObject::tr("main_toggle_sidebar"));
    connect(m_navToggle, &QPushButton::clicked, this, [this] {
        const bool open = m_nav->isHidden();
        QSettings().setValue("ui/navOpen", open);
        Motion::setOpen(m_nav, open, Qt::LeftEdge);
    });
    topLayout->addWidget(m_navToggle);
    m_logoIcon = Theme::barIcon(cfg.restaurant ? "tools-kitchen" : "building-store");
    m_logo = new QLabel();
    m_logo->setPixmap(m_logoIcon.pixmap(28, 28));
    topLayout->addWidget(m_logo);
    auto *appTitle = new QLabel();
    appTitle->setObjectName("appTitle");
    appTitle->setText(appTitle->fontMetrics().elidedText(cfg.storeName, Qt::ElideRight, 200));
    appTitle->setToolTip(cfg.storeName);
    topLayout->addWidget(appTitle);
    topLayout->addSpacing(16);

    m_nav = new QListWidget();
    m_nav->setFrameShape(QFrame::NoFrame);
    m_nav->setAccessibleName(QObject::tr("settings_sections"));
    topLayout->addStretch(); // con las secciones a un lado, el usuario sigue a la derecha

    auto *userBtn = new QPushButton(Theme::barIcon("switch-horizontal"), user.fullName);
    userBtn->setLayoutDirection(Qt::RightToLeft); // ícono a la derecha del nombre
    userBtn->setObjectName("userButton");
    userBtn->setCursor(Qt::PointingHandCursor);
    userBtn->setToolTip(QObject::tr("main_switch_user").arg(user.fullName, user.roleTitle()));
    connect(userBtn, &QPushButton::clicked, this, &MainWindow::switchUser);
    topLayout->addWidget(userBtn);
    auto *closeBtn = new QPushButton(QStringLiteral("✕"));
    closeBtn->setObjectName("closeButton");
    closeBtn->setCursor(Qt::PointingHandCursor);
    closeBtn->setToolTip(QObject::tr("main_close_program"));
    closeBtn->setAccessibleName(closeBtn->toolTip());
    connect(closeBtn, &QPushButton::clicked, this, &QWidget::close);
    topLayout->addWidget(closeBtn);
    root->addWidget(topBar);

    m_stack = new QStackedWidget();
    m_body = new QHBoxLayout();
    m_body->setSpacing(0);
    m_body->addWidget(m_stack, 1);
    root->addLayout(m_body, 1);
    setCentralWidget(central);

    buildNavigationForRole();
    arrangeNav();

    connect(m_nav, &QListWidget::currentRowChanged, this, [this](int row) {
        Motion::fade(m_stack);
        m_stack->setCurrentIndex(row);
    });
    m_nav->setCurrentRow(0);

    auto *sessionTimer = new QTimer(this);
    connect(sessionTimer, &QTimer::timeout, this, &MainWindow::checkSession);
    sessionTimer->start(30 * 1000);

    QTimer::singleShot(0, this, [this, name = cfg.storeName] { CustomerDisplay::open(this, name); }); // ya en su monitor

    QString status = QObject::tr("main_session").arg(user.fullName, user.roleTitle());
    auto *sales = m_stack->findChild<SalesWidget *>();
    auto *scanner = new ScannerServer(this);
    scanner->setGuard(&PhoneApi::guard);
    scanner->setHandler([this, sales](const QString &method, const QString &path, const QUrlQuery &query, const QByteArray &body) {
        // El guard ya revisó que sea la misma persona que está en la computadora.
        // Toda respuesta lleva el tema del admin ("#43a047 0", 1 = oscuro): la app lo toma en su siguiente consulta.
        const QByteArray theme = "X-Pos-Theme: " + Theme::posHeader() + "\r\n";
        if (path == "/ticket" && sales) return ScannerServer::Reply{200, sales->ticketJson(), "application/json", theme};
        ScannerServer::Reply reply = PhoneApi::handle(method, path, query, body);
        reply.headers += theme;
        // Quien está en la computadora ve lo que se hizo a su nombre desde el teléfono.
        if (method == "POST" && reply.status == 200)
            statusBar()->showMessage(QObject::tr("main_phone") + QString::fromUtf8(reply.body).trimmed(), 10000);
        return reply;
    });
    QString tlsError;
    const bool tls = scanner->setupTls(QFileInfo(DatabaseManager::localPath()).path(), &tlsError);
    // Escucha aunque no haya Ventas (mesero en la PC): los teléfonos de los demás meseros dependen de este servidor.
    if (tls && scanner->listen(QHostAddress::Any, ScannerServer::DefaultPort)) {
        if (sales) connect(scanner, &ScannerServer::barcodeReceived, this, [this, sales](const QString &code) {
            m_nav->setCurrentRow(0); // muestra Ventas para ver el producto agregado
            if (!sales->addByBarcode(code))
                statusBar()->showMessage(QObject::tr("main_code_not_found").arg(code), 5000);
        });
        // Sin la clave: solo el admin la ve, en Configuración de tienda.
        status += QObject::tr("main_phone_scanner_active").arg(ScannerServer::localIp()).arg(ScannerServer::DefaultPort);
    } else {
        status += tls ? QObject::tr("main_phone_scanner_unavailable_port_use")
                      : QObject::tr("main_phone_scanner_unavailable") + tlsError;
    }
    statusBar()->addWidget(new QLabel(status)); // widget, no mensaje: reaparece tras los avisos temporales

    auto *menu = new MenuServer(this);
    auto *menuStatus = new QLabel();
    statusBar()->addWidget(menuStatus);
    const auto updateMenu = [menu, menuStatus] {
        const StoreConfig cfg = StoreConfigRepository::load();
        if (cfg.restaurant ? !cfg.tableMenu : cfg.menuCategories.isEmpty()) {
            menu->close();
            menuStatus->clear();
            return;
        }
        menuStatus->setText(menu->isListening() || menu->listen(QHostAddress::Any, MenuServer::DefaultPort)
                                ? QObject::tr("main_customer_menu_http").arg(ScannerServer::localIp()).arg(MenuServer::DefaultPort)
                                : QObject::tr("main_customer_menu_unavailable_port_use").arg(MenuServer::DefaultPort));
    };
    updateMenu();
    // Cambiarlo en Configuración enciende o apaga el menú al momento, sin volver a iniciar sesión.
    if (auto *config = m_stack->findChild<StoreConfigWidget *>()) {
        connect(config, &StoreConfigWidget::saved, this, updateMenu);
        connect(config, &StoreConfigWidget::navMoved, this, &MainWindow::arrangeNav);
        // En cola: guardar puede venir de un hideEvent, y ahí no se puede rehacer la ventana.
        connect(config, &StoreConfigWidget::saved, this, &MainWindow::applyMode, Qt::QueuedConnection);
        connect(m_nav, &QListWidget::currentRowChanged, this, &MainWindow::applyMode, Qt::QueuedConnection); // si esperaba a un ticket abierto
    }

    connect(&TelegramService::instance(), &TelegramService::failed, this, [this](const QString &error) {
        statusBar()->showMessage(QObject::tr("main_telegram_notice_not_sent") + error, 20000);
    });

    if (DatabaseManager::instance().isCentral()) {
        auto *dbStatus = new QLabel();
        dbStatus->setObjectName("error");
        statusBar()->addPermanentWidget(dbStatus);
        auto *dbTimer = new QTimer(this);
        connect(dbTimer, &QTimer::timeout, this, [dbStatus] {
            auto &mgr = DatabaseManager::instance();
            mgr.db(); // nota la caída aunque la caja esté sin usarse
            if (!mgr.isOffline() && mgr.pendingSales() > 0) mgr.sync(); // reintenta las que no subieron
            const int pending = mgr.pendingSales();
            dbStatus->setToolTip(mgr.syncError());
            dbStatus->setText(mgr.isOffline() ? QObject::tr("main_no_connection_central_database_selling").arg(pending)
                              : pending > 0   ? QObject::tr("main_sales_pending_upload").arg(pending) + (mgr.syncError().isEmpty() ? QString() : ": " + mgr.syncError().simplified().left(120))
                                              : QString());
        });
        dbTimer->start(3000);
    }
}

void MainWindow::addSection(const QString &icon, const QString &label, QWidget *widget) {
    auto *item = new QListWidgetItem(label);
    item->setData(Qt::UserRole, icon); // arrangeNav lo pone del color que toca
    m_nav->addItem(item);
    if (widget->layout() && !qobject_cast<SalesWidget *>(widget))
        widget->layout()->setContentsMargins(24, 20, 24, 20);
    // Desplazable: si no, la ventana exige el mínimo de la sección más grande (Productos ~960 px de alto)
    // y en pantallas bajas se sale de la pantalla, llevándose el botón Cobrar.
    auto *scroll = new QScrollArea();
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->viewport()->setAutoFillBackground(false); // mismo fondo que el resto de la ventana
    widget->setAutoFillBackground(false);
    scroll->setWidget(widget);
    m_stack->addWidget(scroll);
}

void MainWindow::importProducts(const QString &csv) {
    if (csv.endsWith(".zip", Qt::CaseInsensitive) && importSoftSales(this, csv)) return;
    for (int i = 0; i < m_nav->count(); ++i)
        if (m_nav->item(i)->data(Qt::UserRole).toString() == "package") m_nav->setCurrentRow(i);
    if (auto *products = m_stack->findChild<ProductManagementWidget *>()) products->importFile(csv);
}

void MainWindow::addTables() {
    auto *tables = new TablesWidget();
    connect(tables, &TablesWidget::chargeRequested, this, [this](const DiningTable &table, const QVector<TableItem> &items) {
        auto *sales = m_stack->findChild<SalesWidget *>();
        if (!sales) return void(QMessageBox::information(this, table.name, QObject::tr("main_charge_register_host_session")));
        if (!sales->loadTable(table, items))
            return void(QMessageBox::warning(this, table.name, QObject::tr("main_bill_already_open_ticket_sales")));
        m_nav->setCurrentRow(0);
    });
    addSection("nav-tables", QObject::tr("common_tables"), tables);
}

// Pedidos: se crean en Ventas y se cobran pasándolos otra vez al ticket (sección 0).
void MainWindow::addOrders() {
    auto *orders = new OrdersWidget();
    connect(orders, &OrdersWidget::chargeRequested, this, [this](const Order &order) {
        auto *sales = m_stack->findChild<SalesWidget *>();
        if (!sales || !sales->loadOrder(order))
            return void(QMessageBox::warning(this, QObject::tr("common_orders"), QObject::tr("main_order_already_open_ticket_sales")));
        m_nav->setCurrentRow(0);
    });
    addSection("nav-orders", QObject::tr("common_orders"), orders);
}

void MainWindow::buildNavigationForRole() {
    const User &user = SessionManager::instance().currentUser();
    const StoreConfig cfg = StoreConfigRepository::load();
    const bool restaurant = cfg.restaurant;
    const auto on = [&cfg](const char *section) { return !cfg.hiddenSections.contains(section); }; // el admin la apagó
    PhoneApi::setKitchenPrinter(restaurant ? &TicketPrinter::printKitchenOrder : nullptr);
    if (restaurant || !QSettings().value("ticket/printer").toString().isEmpty())
        QTimer::singleShot(0, this, [this] { TicketPrinter::preparePrinter(this); }); // tras mostrar la ventana

    // Ventas va primero: Mesas cobra pasando la cuenta a la sección 0. Sin permiso de vender (mesero), no hay ventas.
    if (user.canSell()) addSection("shopping-cart", QObject::tr("returns_sales"), new SalesWidget());
    if (!restaurant && on("devoluciones") && user.has(Perm::Devoluciones)) addSection("receipt-refund", QObject::tr("common_returns"), new ReturnsWidget()); // un platillo servido no se devuelve
    if (on("corte") && (user.canSell() || user.has(Perm::Corte) || user.has(Perm::Retiros))) addSection("cash-register", QObject::tr("common_cash_count"), new CashCutWidget());
    // Las de todos los días, a una tecla: el atajo va escrito junto al nombre.
    for (int i = 0; i < m_nav->count(); ++i) {
        const QKeySequence key(Qt::Key_F1 + i);
        m_nav->item(i)->setToolTip(m_nav->item(i)->text() + " (" + key.toString() + ")");
        connect(new QShortcut(key, this), &QShortcut::activated, this, [this, i] { m_nav->setCurrentRow(i); });
    }

    // El recepcionista asigna y cobra; el mesero atiende.
    if (restaurant && (user.canSell() || user.has(Perm::Mesas) || user.has(Perm::MesasAdmin))) addTables();
    if (on("pedidos") && user.canSell()) addOrders();

    if (on("estadisticas") && user.has(Perm::Estadisticas)) addSection("nav-stats", QObject::tr("common_statistics"),
                   Authorization::gate(Perm::Estadisticas, QObject::tr("main_view_statistics"), [restaurant]() -> QWidget * {
                       if (restaurant) return new StatsWidget();
                       return new ReturnStatsWidget();
                   }));

    // Cada sección sale con cualquiera de sus permisos; adentro solo están los botones que le tocan.
    const auto any = [&user](qint64 perms) { return user.isAdmin() || (user.perms & perms); };
    if (any(Perm::Productos | Perm::ProductosBaja | Perm::ProductosCsv))
        addSection("package", QObject::tr("common_products"), new ProductManagementWidget());
    if (on("proveedores") && user.has(Perm::Productos)) addSection("truck", QObject::tr("suppliers_title"), new SupplierWidget());
    if (on("clientes") && any(Perm::Clientes | Perm::ClientesBorrar)) addSection("address-book", QObject::tr("common_customers"), new CustomerWidget());
    if (on("promociones") && user.has(Perm::Promociones)) addSection("discount", QObject::tr("common_promotions"), new PromotionsWidget());
    if (any(Perm::Usuarios | Perm::UsuariosBorrar | Perm::Roles)) addSection("users", QObject::tr("main_users"), new UserManagementWidget());
    // Para todos, por la Ayuda. Adentro, solo las subsecciones que puede ver; las de solo lectura, sin poder cambiarlas.
    auto *settings = new StoreConfigWidget();
    connect(settings, &StoreConfigWidget::productsFileChosen, this, &MainWindow::importProducts);
    addSection("settings", QObject::tr("common_settings"), settings);
    if (on("registros") && user.has(Perm::Registros)) addSection("nav-logs", QObject::tr("common_logs"),
                   Authorization::gate(Perm::Registros, QObject::tr("perm_logs"), [] { return new AdminLogsWidget(); }));
}

// Las secciones, en la barra superior (ícono sobre el nombre) o en una barra lateral que se oculta con ☰.
// Es la misma lista, que cambia de lugar: se puede mover sin volver a iniciar sesión.
void MainWindow::arrangeNav() {
    const bool side = QSettings().value("ui/navSide", false).toBool();
    m_nav->setObjectName(side ? "subNav" : "nav"); // a un lado se ve como la lista de secciones de Configuración
    if (side) m_body->insertWidget(0, m_nav);
    else m_topLayout->insertWidget(m_topLayout->indexOf(m_logo) + 3, m_nav, 1); // tras el logo, el nombre y su espacio
    m_topLayout->setContentsMargins(16, side ? 8 : 0, 12, side ? 8 : 0); // sin las secciones, la barra quedaría al ras de los botones
    m_nav->style()->unpolish(m_nav); // la hoja de estilo no nota sola el cambio de nombre
    m_nav->style()->polish(m_nav);

    m_nav->setViewMode(side ? QListView::ListMode : QListView::IconMode);
    m_nav->setFlow(side ? QListView::TopToBottom : QListView::LeftToRight);
    m_nav->setWrapping(false);
    m_nav->setMovement(QListView::Static);
    m_nav->setIconSize(side ? QSize(20, 20) : QSize(22, 22));
    QFont font = qApp->font();
    if (!side) font.setPointSizeF(9.5); // caben 10 secciones del admin en 1366 px
    m_nav->setFont(font);
    m_nav->setVerticalScrollBarPolicy(side ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff);
    m_nav->setHorizontalScrollBarPolicy(side ? Qt::ScrollBarAlwaysOff : Qt::ScrollBarAsNeeded); // muchas secciones en pantallas angostas

    // Todas al ancho de la más larga: parejas, sin recortar ningún nombre. La elegida va en negritas: se mide así.
    font.setBold(true);
    int widest = 56;
    for (int i = 0; i < m_nav->count(); ++i) widest = qMax(widest, QFontMetrics(font).horizontalAdvance(m_nav->item(i)->text()));
    for (int i = 0; i < m_nav->count(); ++i) {
        QListWidgetItem *item = m_nav->item(i);
        const QString icon = item->data(Qt::UserRole).toString();
        item->setIcon(side ? Theme::icon(icon) : Theme::barIcon(icon));
        item->setTextAlignment(side ? Qt::AlignLeft | Qt::AlignVCenter : Qt::AlignHCenter | Qt::AlignBottom);
        item->setSizeHint(side ? QSize(0, 46) : QSize(widest + 8, 64));
    }
    m_nav->setMinimumSize(0, 0);
    m_nav->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    if (side) m_nav->setFixedWidth(widest + 84); // ícono, márgenes de la hoja de estilo y barra de desplazamiento
    else m_nav->setFixedHeight(68);
    m_navToggle->setVisible(side);
    m_nav->setVisible(!side || QSettings().value("ui/navOpen", true).toBool());
}

void MainWindow::changeEvent(QEvent *event) {
    QMainWindow::changeEvent(event);
    // El logo es una imagen ya pintada: al cambiar de tema o diseño se vuelve a pintar.
    if (event->type() == QEvent::StyleChange && m_logo) m_logo->setPixmap(m_logoIcon.pixmap(28, 28));
}

void MainWindow::switchUser() {
    auto *sales = m_stack->findChild<SalesWidget *>();
    if (sales && sales->hasPendingSale() &&
        QMessageBox::question(this, QObject::tr("main_sale_progress"),
                              QObject::tr("main_products_open_tickets_switch_users"))
            != QMessageBox::Yes)
        return;
    // Descartar el ticket es cancelarlo: no se libra del permiso cambiando de usuario.
    if (sales && sales->hasPendingSale() && !Authorization::request(this, Perm::Cancelar, QObject::tr("sell_discard_ticket"))) return;

    LoginWindow login(this);
    if (login.exec() != QDialog::Accepted) return; // cancelado: sigue la sesión actual
    reopen();
}

void MainWindow::checkSession() {
    // Con una ventana abierta (un cobro a medias) se espera a la siguiente revisión.
    if (!isVisible() || QApplication::activeModalWidget() || QApplication::activePopupWidget()) return;
    const User &me = SessionManager::instance().currentUser();
    if (!UserRepository::revoked(me.id)) return;
    QMessageBox::warning(this, QObject::tr("common_user"), QObject::tr("main_session_revoked").arg(me.fullName));
    LoginWindow login(this);
    if (login.exec() != QDialog::Accepted) return qApp->exit(0); // no quit(): preguntaría si cerrar, y se podría contestar que no
    reopen();
}

void MainWindow::applyMode() {
    if (!isVisible() || StoreConfigRepository::load().restaurant == m_restaurant) return; // oculta: se está cerrando o ya se reemplazó
    // Con un diálogo o una lista abierta no se puede borrar su ventana: se intenta al cerrarse.
    if (QApplication::activeModalWidget() || QApplication::activePopupWidget()) return QTimer::singleShot(500, this, &MainWindow::applyMode);
    if (auto *sales = m_stack->findChild<SalesWidget *>(); sales && sales->hasPendingSale())
        return statusBar()->showMessage(QObject::tr("main_mode_waits_tickets"), 10000);
    const QListWidgetItem *current = m_nav->currentItem();
    const QString section = current ? current->data(Qt::UserRole).toString() : QString();
    QListWidget *nav = reopen()->m_nav;
    for (int i = 0; i < nav->count(); ++i) // sigue en la misma sección, si el otro modo la tiene
        if (nav->item(i)->data(Qt::UserRole).toString() == section) nav->setCurrentRow(i);
}

MainWindow *MainWindow::reopen() {
    // Libera los puertos antes de que la nueva ventana los abra.
    if (auto *scanner = findChild<ScannerServer *>()) scanner->close();
    if (auto *menu = findChild<MenuServer *>()) menu->close();

    auto *next = new MainWindow();
    next->setAttribute(Qt::WA_DeleteOnClose);
    CustomerDisplay::showTicket({}); // el ticket descartado; quien entra puede no tener Ventas
    next->showFullScreen();
    hide();
    deleteLater(); // no close(): preguntaría si cerrar el programa
    return next;
}

void MainWindow::closeEvent(QCloseEvent *event) {
    auto *sales = m_stack->findChild<SalesWidget *>();
    const bool open = sales && sales->hasPendingSale();
    if (qApp->isSavingSession() && !open) return event->accept(); // se apaga la computadora y no hay nada que perder
    QString text = QObject::tr("main_close_openpos");
    if (open) text = QObject::tr("main_products_open_tickets_close_discarded") + "\n\n" + text;
    if (const int pending = DatabaseManager::instance().pendingSales(); pending > 0)
        text = QObject::tr("main_sales_not_uploaded_central_database").arg(pending) + "\n\n" + text;
    event->ignore();
    if (QMessageBox::question(this, QObject::tr("main_close_program"), text, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
    // Descartar el ticket es cancelarlo: no se libra del permiso cerrando el programa.
    if (open && !Authorization::request(this, Perm::Cancelar, QObject::tr("sell_discard_ticket"))) return;
    event->accept();
}
