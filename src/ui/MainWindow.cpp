#include "include/Theme.h"
#include "include/MainWindow.h"
#include "include/SalesWidget.h"
#include "include/Authorization.h"
#include "include/PromotionsWidget.h"
#include "include/CustomerWidget.h"
#include <QShortcut>
#include <QCloseEvent>
#include <QGuiApplication>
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
#include "../services/include/PhoneApi.h"
#include "../services/include/TelegramService.h"
#include "../services/include/MenuServer.h"
#include "../database/include/DatabaseManager.h"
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
#include <QFrame>
#include <QPushButton>
#include <QMessageBox>
#include <QPropertyAnimation>
#include <QPainter>
#include "include/LoginWindow.h"

// Los íconos de Tabler vienen en gris oscuro: sobre la barra de color van en blanco.
static QIcon whiteIcon(const QString &name) {
    QPixmap pm = Theme::icon(name).pixmap(48, 48);
    QPainter painter(&pm);
    painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
    painter.fillRect(pm.rect(), Qt::white);
    return QIcon(pm);
}

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent) {
    StoreConfig cfg = StoreConfigRepository::load();
    const User &user = SessionManager::instance().currentUser();
    setWindowTitle(QObject::tr("%1 - POS (%2)").arg(cfg.storeName, user.fullName));
    resize(1280, 780);

    auto *central = new QWidget();
    auto *root = new QVBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Barra superior, como la de la referencia: logo y nombre, secciones (ícono sobre el nombre) y usuario.
    auto *topBar = new QFrame();
    topBar->setObjectName("topBar");
    auto *topLayout = new QHBoxLayout(topBar);
    topLayout->setContentsMargins(16, 0, 12, 0);
    topLayout->setSpacing(6);
    auto *logo = new QLabel();
    logo->setPixmap(whiteIcon(cfg.restaurant ? "tools-kitchen" : "building-store").pixmap(28, 28));
    topLayout->addWidget(logo);
    auto *appTitle = new QLabel();
    appTitle->setObjectName("appTitle");
    appTitle->setText(appTitle->fontMetrics().elidedText(cfg.storeName, Qt::ElideRight, 200));
    appTitle->setToolTip(cfg.storeName);
    topLayout->addWidget(appTitle);
    topLayout->addSpacing(16);

    m_nav = new QListWidget();
    m_nav->setObjectName("nav");
    m_nav->setViewMode(QListView::IconMode);
    m_nav->setFlow(QListView::LeftToRight);
    m_nav->setWrapping(false);
    m_nav->setMovement(QListView::Static);
    m_nav->setIconSize(QSize(22, 22));
    QFont navFont = m_nav->font();
    navFont.setPointSizeF(9.5); // caben las 10 secciones del admin en 1366 px
    m_nav->setFont(navFont);
    m_nav->setFixedHeight(68);
    m_nav->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_nav->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded); // muchas secciones en pantallas angostas
    m_nav->setFrameShape(QFrame::NoFrame);
    m_nav->setAccessibleName(QObject::tr("Secciones"));
    topLayout->addWidget(m_nav, 1);

    auto *userBtn = new QPushButton(whiteIcon("switch-horizontal"), user.fullName);
    userBtn->setLayoutDirection(Qt::RightToLeft); // ícono a la derecha del nombre
    userBtn->setObjectName("userButton");
    userBtn->setCursor(Qt::PointingHandCursor);
    userBtn->setToolTip(QObject::tr("%1 · %2\nCambiar de usuario").arg(user.fullName, user.roleTitle()));
    connect(userBtn, &QPushButton::clicked, this, &MainWindow::switchUser);
    topLayout->addWidget(userBtn);
    auto *closeBtn = new QPushButton(QStringLiteral("✕"));
    closeBtn->setObjectName("closeButton");
    closeBtn->setCursor(Qt::PointingHandCursor);
    closeBtn->setToolTip(QObject::tr("Cerrar programa"));
    closeBtn->setAccessibleName(closeBtn->toolTip());
    connect(closeBtn, &QPushButton::clicked, this, &QWidget::close);
    topLayout->addWidget(closeBtn);
    root->addWidget(topBar);

    m_stack = new QStackedWidget();
    root->addWidget(m_stack, 1);
    setCentralWidget(central);

    buildNavigationForRole();

    connect(m_nav, &QListWidget::currentRowChanged, m_stack, &QStackedWidget::setCurrentIndex);
    m_nav->setCurrentRow(0);

    QString status = QObject::tr("Sesión: %1 (%2)").arg(user.fullName, user.roleTitle());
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
            statusBar()->showMessage(QObject::tr("Teléfono: ") + QString::fromUtf8(reply.body).trimmed(), 10000);
        return reply;
    });
    QString tlsError;
    const bool tls = scanner->setupTls(QFileInfo(DatabaseManager::localPath()).path(), &tlsError);
    // Escucha aunque no haya Ventas (mesero en la PC): los teléfonos de los demás meseros dependen de este servidor.
    if (tls && scanner->listen(QHostAddress::Any, ScannerServer::DefaultPort)) {
        if (sales) connect(scanner, &ScannerServer::barcodeReceived, this, [this, sales](const QString &code) {
            m_nav->setCurrentRow(0); // muestra Ventas para ver el producto agregado
            if (!sales->addByBarcode(code))
                statusBar()->showMessage(QObject::tr("Código %1 no encontrado").arg(code), 5000);
        });
        // Sin la clave: solo el admin la ve, en Configuración de tienda.
        status += QObject::tr("   ·   Escáner de teléfono activo en %1:%2").arg(ScannerServer::localIp()).arg(ScannerServer::DefaultPort);
    } else {
        status += tls ? QObject::tr("   ·   Escáner de teléfono no disponible (puerto ocupado)")
                      : QObject::tr("   ·   Escáner de teléfono no disponible: ") + tlsError;
    }
    if (StoreConfigRepository::load().restaurant) {
        auto *menu = new MenuServer(this);
        status += menu->listen(QHostAddress::Any, MenuServer::DefaultPort)
                      ? QObject::tr("   ·   Menú de clientes en http://%1:%2").arg(ScannerServer::localIp()).arg(MenuServer::DefaultPort)
                      : QObject::tr("   ·   Menú de clientes no disponible (puerto %1 ocupado)").arg(MenuServer::DefaultPort);
    }
    statusBar()->addWidget(new QLabel(status)); // widget, no mensaje: reaparece tras los avisos temporales

    connect(&TelegramService::instance(), &TelegramService::failed, this, [this](const QString &error) {
        statusBar()->showMessage(QObject::tr("No se envió el aviso de Telegram: ") + error, 20000);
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
            dbStatus->setText(mgr.isOffline() ? QObject::tr("Sin conexión con la base central · vendiendo sin conexión · %1 ventas pendientes").arg(pending)
                              : pending > 0   ? QObject::tr("%1 ventas pendientes por subir").arg(pending)
                                              : QString());
        });
        dbTimer->start(3000);
    }
}

void MainWindow::addSection(const QString &icon, const QString &label, QWidget *widget) {
    auto *item = new QListWidgetItem(whiteIcon(icon), label);
    item->setTextAlignment(Qt::AlignHCenter | Qt::AlignBottom);
    QFont bold = m_nav->font(); // la elegida va en negritas: se mide así para que no se recorte
    bold.setBold(true);
    item->setSizeHint(QSize(qMax(64, QFontMetrics(bold).horizontalAdvance(label) + 8), 64)); // cada pestaña a lo ancho de su nombre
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

void MainWindow::addTables() {
    auto *tables = new TablesWidget();
    connect(tables, &TablesWidget::chargeRequested, this, [this](const DiningTable &table, const QVector<TableItem> &items) {
        auto *sales = m_stack->findChild<SalesWidget *>();
        if (!sales) return void(QMessageBox::information(this, table.name, QObject::tr("Cobra en la caja, con la sesión del recepcionista.")));
        if (!sales->loadTable(table, items))
            return void(QMessageBox::warning(this, table.name, QObject::tr("Esa cuenta ya está en un ticket abierto en Ventas: cóbrala o vacíala ahí.")));
        m_nav->setCurrentRow(0);
    });
    addSection("building-store", QObject::tr("Mesas"), tables);
}

// Pedidos: se crean en Ventas y se cobran pasándolos otra vez al ticket (sección 0).
void MainWindow::addOrders() {
    auto *orders = new OrdersWidget();
    connect(orders, &OrdersWidget::chargeRequested, this, [this](const Order &order) {
        auto *sales = m_stack->findChild<SalesWidget *>();
        if (!sales || !sales->loadOrder(order))
            return void(QMessageBox::warning(this, QObject::tr("Pedidos"), QObject::tr("Ese pedido ya está en un ticket abierto en Ventas: cóbralo o vacíalo ahí.")));
        m_nav->setCurrentRow(0);
    });
    addSection("file-text", QObject::tr("Pedidos"), orders);
}

void MainWindow::buildNavigationForRole() {
    const User &user = SessionManager::instance().currentUser();
    const StoreConfig cfg = StoreConfigRepository::load();
    const bool restaurant = cfg.restaurant;
    const auto on = [&cfg](const char *section) { return !cfg.hiddenSections.contains(section); }; // el admin la apagó
    PhoneApi::setKitchenPrinter(restaurant ? &TicketPrinter::printKitchenOrder : nullptr);
    if (restaurant) QTimer::singleShot(0, this, &TicketPrinter::prepareKitchenPrinter); // tras mostrar la ventana

    // Ventas va primero: Mesas cobra pasando la cuenta a la sección 0. Sin permiso de vender (mesero), no hay ventas.
    if (user.canSell()) addSection("shopping-cart", QObject::tr("Ventas"), new SalesWidget());
    if (!restaurant && on("devoluciones") && user.has(Perm::Devoluciones)) addSection("receipt-refund", QObject::tr("Devoluciones"), new ReturnsWidget()); // un platillo servido no se devuelve
    if (on("corte") && (user.canSell() || user.has(Perm::Corte) || user.has(Perm::Retiros))) addSection("cash-register", QObject::tr("Corte de caja"), new CashCutWidget());
    // Las de todos los días, a una tecla: el atajo va escrito junto al nombre.
    for (int i = 0; i < m_nav->count(); ++i) {
        const QKeySequence key(Qt::Key_F1 + i);
        m_nav->item(i)->setToolTip(m_nav->item(i)->text() + " (" + key.toString() + ")");
        connect(new QShortcut(key, this), &QShortcut::activated, this, [this, i] { m_nav->setCurrentRow(i); });
    }

    // El recepcionista asigna y cobra; el mesero atiende.
    if (restaurant && (user.canSell() || user.has(Perm::Mesas) || user.has(Perm::MesasAdmin))) addTables();
    if (on("pedidos") && user.canSell()) addOrders();

    if (on("estadisticas") && user.has(Perm::Estadisticas)) addSection("file-text", QObject::tr("Estadísticas"),
                   Authorization::gate(Perm::Estadisticas, QObject::tr("Ver las estadísticas"), [restaurant]() -> QWidget * {
                       if (restaurant) return new StatsWidget();
                       return new ReturnStatsWidget();
                   }));

    // Cada sección sale con cualquiera de sus permisos; adentro solo están los botones que le tocan.
    const auto any = [&user](qint64 perms) { return user.isAdmin() || (user.perms & perms); };
    if (any(Perm::Productos | Perm::ProductosBaja | Perm::ProductosCsv))
        addSection("package", QObject::tr("Productos"), new ProductManagementWidget());
    if (on("clientes") && any(Perm::Clientes | Perm::ClientesBorrar)) addSection("address-book", QObject::tr("Clientes"), new CustomerWidget());
    if (on("promociones") && user.has(Perm::Promociones)) addSection("discount", QObject::tr("Promociones"), new PromotionsWidget());
    if (any(Perm::Usuarios | Perm::UsuariosBorrar | Perm::Roles)) addSection("users", QObject::tr("Usuarios"), new UserManagementWidget());
    // Solo las subsecciones que puede ver; las de solo lectura, sin poder cambiarlas.
    const qint64 configViews = Perm::CfgTiendaVer | Perm::CfgIdiomaVer | Perm::CfgTelegramVer | Perm::CfgEscanerVer | Perm::CfgActualizar
                               | (restaurant ? 0 : Perm::CfgDevolucionesVer)
                               | (restaurant ? Perm::CfgJuegosVer : 0);
    if (any(configViews)) addSection("settings", QObject::tr("Configuración"), new StoreConfigWidget());
    if (on("registros") && user.has(Perm::Registros)) addSection("file-text", QObject::tr("Registros"),
                   Authorization::gate(Perm::Registros, QObject::tr("Ver los registros"), [] { return new AdminLogsWidget(); }));

    // Todas las pestañas al ancho de la más larga: parejas, sin recortar ni achicar ningún nombre.
    int widest = 0;
    for (int i = 0; i < m_nav->count(); ++i) widest = qMax(widest, m_nav->item(i)->sizeHint().width());
    for (int i = 0; i < m_nav->count(); ++i) m_nav->item(i)->setSizeHint(QSize(widest, m_nav->item(i)->sizeHint().height()));
}

void MainWindow::switchUser() {
    auto *sales = m_stack->findChild<SalesWidget *>();
    if (sales && sales->hasPendingSale() &&
        QMessageBox::question(this, QObject::tr("Venta en curso"),
                              QObject::tr("Hay productos en los tickets abiertos. Si cambias de usuario se descartarán.\n¿Continuar?"))
            != QMessageBox::Yes)
        return;
    // Descartar el ticket es cancelarlo: no se libra del permiso cambiando de usuario.
    if (sales && sales->hasPendingSale() && !Authorization::request(this, Perm::Cancelar, QObject::tr("Descartar el ticket"))) return;

    LoginWindow login(this);
    if (login.exec() != QDialog::Accepted) return; // cancelado: sigue la sesión actual

    // Libera los puertos antes de que la nueva ventana los abra.
    if (auto *scanner = findChild<ScannerServer *>()) scanner->close();
    if (auto *menu = findChild<MenuServer *>()) menu->close();

    auto *next = new MainWindow();
    next->setAttribute(Qt::WA_DeleteOnClose);
    next->showFullScreen();
    hide();
    deleteLater(); // no close(): preguntaría si cerrar el programa
}

void MainWindow::closeEvent(QCloseEvent *event) {
    auto *sales = m_stack->findChild<SalesWidget *>();
    const bool open = sales && sales->hasPendingSale();
    if (qApp->isSavingSession() && !open) return event->accept(); // se apaga la computadora y no hay nada que perder
    QString text = QObject::tr("¿Cerrar OpenPOS?");
    if (open) text = QObject::tr("Hay productos en los tickets abiertos: si cierras se descartarán.") + "\n\n" + text;
    if (const int pending = DatabaseManager::instance().pendingSales(); pending > 0)
        text = QObject::tr("%1 ventas aún no se suben a la base central. Están guardadas en esta caja y se subirán al volver a abrir.").arg(pending) + "\n\n" + text;
    event->ignore();
    if (QMessageBox::question(this, QObject::tr("Cerrar programa"), text, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
    // Descartar el ticket es cancelarlo: no se libra del permiso cerrando el programa.
    if (open && !Authorization::request(this, Perm::Cancelar, QObject::tr("Descartar el ticket"))) return;
    event->accept();
}
