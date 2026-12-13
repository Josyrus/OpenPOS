#include "include/MainWindow.h"
#include "include/SalesWidget.h"
#include "include/CustomerWidget.h"
#include <QShortcut>
#include "include/ReturnsWidget.h"
#include "include/CashCutWidget.h"
#include "include/ProductManagementWidget.h"
#include "include/UserManagementWidget.h"
#include "include/StoreConfigWidget.h"
#include "include/AdminLogsWidget.h"
#include "../services/include/SessionManager.h"
#include "../services/include/ScannerServer.h"
#include "../services/include/PhoneApi.h"
#include "../database/include/DatabaseManager.h"
#include <QTimer>
#include <QFileInfo>
#include "../database/include/StoreConfigRepository.h"
#include <QListWidget>
#include <QStackedWidget>
#include <QHBoxLayout>
#include <QWidget>
#include <QLabel>
#include <QVBoxLayout>
#include <QStatusBar>
#include <QFrame>
#include <QPushButton>
#include <QMessageBox>
#include <QPropertyAnimation>
#include <QSettings>
#include "include/LoginWindow.h"

static constexpr int NavWidth = 250;

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent) {
    StoreConfig cfg = StoreConfigRepository::load();
    const User &user = SessionManager::instance().currentUser();
    setWindowTitle(QString("%1 - POS (%2)").arg(cfg.storeName, user.fullName));
    resize(1280, 780);

    auto *central = new QWidget();
    auto *root = new QVBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto *topBar = new QFrame();
    topBar->setObjectName("topBar");
    auto *topLayout = new QHBoxLayout(topBar);
    topLayout->setContentsMargins(16, 10, 16, 10);
    auto *navToggle = new QPushButton(QIcon(":/icons/menu-2-w.svg"), "");
    navToggle->setObjectName("navToggle");
    navToggle->setCheckable(true);
    navToggle->setIconSize(QSize(24, 24));
    navToggle->setCursor(Qt::PointingHandCursor);
    navToggle->setToolTip("Mostrar u ocultar la barra lateral (Ctrl+B)");
    navToggle->setShortcut(QKeySequence("Ctrl+B"));
    navToggle->setAccessibleName("Menú");
    topLayout->addWidget(navToggle);
    topLayout->addSpacing(8);
    auto *appTitle = new QLabel(cfg.storeName);
    appTitle->setObjectName("appTitle");
    topLayout->addWidget(appTitle);
    topLayout->addStretch();
    auto *userBtn = new QPushButton(QIcon(":/icons/switch-horizontal-w.svg"), QString("%1 · %2").arg(user.fullName, roleToString(user.role)));
    userBtn->setLayoutDirection(Qt::RightToLeft); // ícono a la derecha del nombre
    userBtn->setObjectName("userButton");
    userBtn->setCursor(Qt::PointingHandCursor);
    userBtn->setToolTip("Cambiar de usuario");
    connect(userBtn, &QPushButton::clicked, this, &MainWindow::switchUser);
    topLayout->addWidget(userBtn);
    root->addWidget(topBar);

    auto *body = new QHBoxLayout();
    body->setContentsMargins(0, 0, 0, 0);
    body->setSpacing(0);

    m_nav = new QListWidget();
    m_nav->setObjectName("nav");
    m_nav->setMaximumWidth(NavWidth);
    m_nav->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_nav->setIconSize(QSize(20, 20));
    m_stack = new QStackedWidget();

    body->addWidget(m_nav);
    body->addWidget(m_stack, 1);
    root->addLayout(body, 1);
    setCentralWidget(central);

    buildNavigationForRole();

    connect(m_nav, &QListWidget::currentRowChanged, m_stack, &QStackedWidget::setCurrentIndex);
    m_nav->setCurrentRow(0);

    // Barra lateral plegable: el botón ☰ de arriba a la izquierda la abre/cierra con animación; se recuerda el estado.
    const bool open = QSettings().value("ui/navOpen", true).toBool();
    m_nav->setMaximumWidth(open ? NavWidth : 0);
    navToggle->setChecked(open);
    auto *anim = new QPropertyAnimation(m_nav, "maximumWidth", this);
    anim->setDuration(180);
    connect(navToggle, &QPushButton::toggled, this, [anim](bool on) {
        anim->stop();
        anim->setStartValue(anim->targetObject()->property("maximumWidth"));
        anim->setEndValue(on ? NavWidth : 0);
        anim->start();
        QSettings().setValue("ui/navOpen", on);
    });

    QString status = QString("Sesión: %1 (%2)").arg(user.fullName, roleToString(user.role));
    auto *sales = qobject_cast<SalesWidget *>(m_stack->widget(0));
    auto *scanner = new ScannerServer(this);
    scanner->setGuard(&PhoneApi::guard);
    scanner->setHandler([this, sales](const QString &method, const QString &path, const QUrlQuery &query, const QByteArray &body) {
        // El guard ya revisó que sea la misma persona que está en la computadora.
        if (path == "/ticket" && sales) return ScannerServer::Reply{200, sales->ticketJson(), "application/json"};
        ScannerServer::Reply reply = PhoneApi::handle(method, path, query, body);
        // Quien está en la computadora ve lo que se hizo a su nombre desde el teléfono.
        if (method == "POST" && reply.status == 200)
            statusBar()->showMessage("Teléfono: " + QString::fromUtf8(reply.body).trimmed(), 10000);
        return reply;
    });
    QString tlsError;
    const bool tls = scanner->setupTls(QFileInfo(DatabaseManager::localPath()).path(), &tlsError);
    if (sales && tls && scanner->listen(QHostAddress::Any, ScannerServer::DefaultPort)) {
        connect(scanner, &ScannerServer::barcodeReceived, this, [this, sales](const QString &code) {
            m_nav->setCurrentRow(0); // muestra Ventas para ver el producto agregado
            if (!sales->addByBarcode(code))
                statusBar()->showMessage(QString("Código %1 no encontrado").arg(code), 5000);
        });
        // Sin la clave: solo el admin la ve, en Configuración de tienda.
        status += QString("   ·   Escáner de teléfono activo en %1:%2").arg(ScannerServer::localIp()).arg(ScannerServer::DefaultPort);
    } else {
        status += tls ? "   ·   Escáner de teléfono no disponible (puerto ocupado)"
                      : "   ·   Escáner de teléfono no disponible: " + tlsError;
    }
    statusBar()->addWidget(new QLabel(status)); // widget, no mensaje: reaparece tras los avisos temporales

    if (DatabaseManager::instance().isCentral()) {
        auto *dbStatus = new QLabel();
        dbStatus->setStyleSheet("color: #d32f2f; font-weight: bold;");
        statusBar()->addPermanentWidget(dbStatus);
        auto *dbTimer = new QTimer(this);
        connect(dbTimer, &QTimer::timeout, this, [dbStatus] {
            auto &mgr = DatabaseManager::instance();
            mgr.db(); // nota la caída aunque la caja esté sin usarse
            if (!mgr.isOffline() && mgr.pendingSales() > 0) mgr.sync(); // reintenta las que no subieron
            const int pending = mgr.pendingSales();
            dbStatus->setText(mgr.isOffline() ? QString("Sin conexión con la base central · vendiendo sin conexión · %1 ventas pendientes").arg(pending)
                              : pending > 0   ? QString("%1 ventas pendientes por subir").arg(pending)
                                              : QString());
        });
        dbTimer->start(3000);
    }
}

void MainWindow::addSection(const QString &icon, const QString &label, QWidget *widget) {
    m_nav->addItem(new QListWidgetItem(QIcon(":/icons/" + icon + ".svg"), label));
    if (widget->layout() && !qobject_cast<SalesWidget *>(widget))
        widget->layout()->setContentsMargins(24, 20, 24, 20);
    m_stack->addWidget(widget);
}

void MainWindow::buildNavigationForRole() {
    const User &user = SessionManager::instance().currentUser();

    // Todos los roles operativos (vendedor, gerente, admin) pueden vender.
    addSection("shopping-cart", "Ventas (POS)", new SalesWidget());
    addSection("receipt-refund", "Devoluciones", new ReturnsWidget());
    addSection("cash-register", "Corte de caja", new CashCutWidget());
    // Las tres de todos los días, a una tecla: el atajo va escrito junto al nombre.
    for (int i = 0; i < 3; ++i) {
        const QKeySequence key(Qt::Key_F1 + i);
        m_nav->item(i)->setText(m_nav->item(i)->text() + "   (" + key.toString() + ")");
        connect(new QShortcut(key, this), &QShortcut::activated, this, [this, i] { m_nav->setCurrentRow(i); });
    }

    if (user.canManageProducts()) {
        addSection("package", "Productos", new ProductManagementWidget());
        addSection("address-book", "Clientes", new CustomerWidget());
    }

    if (user.canCreateSellers()) {
        addSection("users", "Usuarios", new UserManagementWidget());
    }

    if (user.isAdmin()) {
        addSection("settings", "Configuración de tienda", new StoreConfigWidget());
        addSection("file-text", "Logs (cortes y devoluciones)", new AdminLogsWidget());
    }
}

void MainWindow::switchUser() {
    auto *sales = qobject_cast<SalesWidget *>(m_stack->widget(0));
    if (sales && sales->hasPendingSale() &&
        QMessageBox::question(this, "Venta en curso",
                              "Hay productos en el ticket. Si cambias de usuario se descartarán.\n¿Continuar?")
            != QMessageBox::Yes)
        return;

    LoginWindow login(this);
    if (login.exec() != QDialog::Accepted) return; // cancelado: sigue la sesión actual

    // Libera el puerto del escáner antes de que la nueva ventana lo abra.
    if (auto *scanner = findChild<ScannerServer *>()) scanner->close();

    auto *next = new MainWindow();
    next->setAttribute(Qt::WA_DeleteOnClose);
    if (isMaximized()) next->showMaximized();
    else { next->setGeometry(geometry()); next->show(); }
    close(); // esta ventana tiene WA_DeleteOnClose
}
