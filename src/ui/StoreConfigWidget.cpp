#include "../services/include/BarcodeGenerator.h"
#include "include/Authorization.h"
#include "include/StoreConfigWidget.h"
#include "../services/include/SessionManager.h"
#include "../services/include/TicketPrinter.h"
#include "../services/include/Updater.h"
#include "include/AboutWidget.h"
#include "../services/include/Launcher.h"
#include "include/CharactersWidget.h"
#include "include/PromptsWidget.h"
#include "../database/include/StoreConfigRepository.h"
#include "../models/Product.h"
#include "../services/include/TelegramService.h"
#include <QVBoxLayout>
#include <QFormLayout>
#include <QLineEdit>
#include <QTextEdit>
#include <QCheckBox>
#include <QComboBox>
#include <QSpinBox>
#include <QPushButton>
#include <QLabel>
#include <QDialog>
#include <QFileDialog>
#include <QMessageBox>
#include <QPixmap>
#include <QImage>
#include <QPlainTextEdit>
#include <QProcess>
#include <QDir>
#include <QFile>
#include <QCoreApplication>
#include <QApplication>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QScrollArea>
#include <QListWidget>
#include <QStackedWidget>
#include <QTimer>
#include <QHideEvent>
#include "../services/include/ScannerServer.h"
#include "../services/include/TlsIdentity.h"
#include "../database/include/DatabaseManager.h"
#include "../third_party/qrcodegen/qrcodegen.hpp"
#include <QFileInfo>
#include <QSettings>
#include <QUrlQuery>
#include <QPainter>
#include <QPrinterInfo>
#include <QPointer>
#include <QSignalBlocker>
#include <QImage>
#include "include/Theme.h"

// Formulario con aire entre etiquetas y campos (el espaciado por defecto queda apretado).
static QFormLayout *spaced(QFormLayout *form) {
    form->setHorizontalSpacing(14);
    form->setVerticalSpacing(10);
    return form;
}

// Campo secreto: oculto con puntos hasta tocar "Mostrar".
static QHBoxLayout *maskedRow(QLineEdit *edit) {
    edit->setEchoMode(QLineEdit::Password);
    auto *btn = new QPushButton(Theme::icon("eye"), QObject::tr("Mostrar"));
    btn->setCheckable(true);
    btn->setCursor(Qt::PointingHandCursor);
    QObject::connect(btn, &QPushButton::toggled, edit, [edit, btn](bool shown) {
        edit->setEchoMode(shown ? QLineEdit::Normal : QLineEdit::Password);
        btn->setText(shown ? QObject::tr("Ocultar") : QObject::tr("Mostrar"));
        btn->setIcon(Theme::icon(shown ? "eye-off" : "eye"));
    });
    auto *row = new QHBoxLayout();
    row->addWidget(edit, 1);
    row->addWidget(btn);
    return row;
}

StoreConfigWidget::StoreConfigWidget(QWidget *parent) : QWidget(parent) {
    // Autoguardado: espera a que el usuario deje de teclear para no escribir en la base a cada letra.
    m_autoSave = new QTimer(this);
    m_autoSave->setSingleShot(true);
    m_autoSave->setInterval(800);
    connect(m_autoSave, &QTimer::timeout, this, &StoreConfigWidget::onSave);
    // Barra lateral de secciones: a la derecha solo se ve una, en vez de todo amontonado en una columna.
    auto *outer = new QVBoxLayout(this);
    auto *title = new QLabel(QObject::tr("Configuración de la tienda"));
    QFont f = title->font(); f.setBold(true); f.setPointSize(13); title->setFont(f);
    outer->addWidget(title);
    auto *body = new QHBoxLayout();
    body->setSpacing(18);
    auto *sections = new QListWidget();
    sections->setObjectName("subNav");
    sections->setFixedWidth(210);
    sections->setAccessibleName(QObject::tr("Secciones de configuración"));
    sections->setIconSize(QSize(20, 20));
    auto *pages = new QStackedWidget();
    body->addWidget(sections);
    body->addWidget(pages, 1);
    outer->addLayout(body, 1);
    connect(sections, &QListWidget::currentRowChanged, pages, &QStackedWidget::setCurrentIndex);

    // Cada sección desplazable: si la ventana es baja, las filas conservan su alto y aparece la barra.
    // Cada sección con su permiso de ver y de editar: sin ver, no sale en la lista; sin editar, se ve sin poder cambiarla.
    // Se arman todas igual: onSave lee todos los campos, y los que no se tocan guardan lo que ya tenían.
    const User &me = SessionManager::instance().currentUser();
    auto addPage = [&](const QString &icon, const QString &name, qint64 view, qint64 edit) {
        auto *item = new QListWidgetItem(Theme::icon(icon), name);
        item->setHidden(!me.has(view));
        // Alto fijo: si la lista se mide antes de aplicar el estilo, las filas salen encimadas.
        item->setSizeHint(QSize(0, 46));
        sections->addItem(item);
        auto *scroll = new QScrollArea();
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->viewport()->setAutoFillBackground(false); // mismo fondo que el resto de la ventana
        auto *holder = new QWidget();
        holder->setAutoFillBackground(false);
        auto *holderLayout = new QVBoxLayout(holder);
        holderLayout->setContentsMargins(0, 0, 0, 0);
        auto *content = new QWidget();
        content->setAutoFillBackground(false);
        content->setEnabled(me.has(edit) && !me.needsAuthorization(edit));
        content->setVisible(!me.needsAuthorization(view));
        // Candado: una vez por página (se guarda sola; pedirlo en cada cambio estorbaría).
        if (me.needsAuthorization(view) || (me.has(edit) && me.needsAuthorization(edit))) {
            auto *unlock = new QPushButton(Theme::icon("lock"), content->isVisible() ? QObject::tr("Autorizar para editar") : QObject::tr("Autorizar para ver"));
            unlock->setCursor(Qt::PointingHandCursor);
            holderLayout->addWidget(unlock, 0, Qt::AlignLeft);
            connect(unlock, &QPushButton::clicked, this, [this, unlock, content, name, view, edit] {
                const User &me = SessionManager::instance().currentUser();
                if (!content->isVisible()) {
                    if (!Authorization::request(this, view, QObject::tr("Ver la configuración: %1").arg(name))) return;
                    content->setVisible(true);
                    if (edit == view) content->setEnabled(true);
                    if (edit == view || !me.has(edit) || !me.needsAuthorization(edit)) return unlock->hide();
                    return unlock->setText(QObject::tr("Autorizar para editar"));
                }
                if (!Authorization::request(this, edit, QObject::tr("Editar la configuración: %1").arg(name))) return;
                content->setEnabled(true);
                unlock->hide();
            });
        }
        holderLayout->addWidget(content, 1);
        scroll->setWidget(holder);
        pages->addWidget(scroll);
        auto *page = new QVBoxLayout(content);
        page->setContentsMargins(0, 6, 14, 0); // aire para el título del grupo y la barra de desplazamiento
        page->setSpacing(14);
        return page;
    };
    QVBoxLayout *layout = addPage("building-store", QObject::tr("Tienda y ticket"), Perm::CfgTiendaVer, Perm::CfgTienda);

    auto *storeBox = new QGroupBox(QObject::tr("Datos de la tienda"));
    auto *form = spaced(new QFormLayout(storeBox));
    m_nameEdit = new QLineEdit();
    m_contactEdit = new QLineEdit();
    m_ticketDescEdit = new QTextEdit();
    m_ticketDescEdit->setMaximumHeight(80);
    m_ticketDescEdit->setPlaceholderText(QObject::tr("Texto que aparece al pie de cada ticket (política de devoluciones, agradecimiento, etc.)"));

    form->addRow(QObject::tr("Nombre de la tienda:"), m_nameEdit);
    form->addRow(QObject::tr("Información de contacto:"), m_contactEdit);
    form->addRow(QObject::tr("Descripción del ticket:"), m_ticketDescEdit);
    m_typeCombo = new QComboBox();
    m_typeCombo->setCursor(Qt::PointingHandCursor);
    m_typeCombo->addItem(Theme::icon("building-store"), QObject::tr("Tienda"), false);
    m_typeCombo->addItem(Theme::icon("tools-kitchen"), QObject::tr("Restaurante: mesas, meseros y comandas a cocina"), true);
    m_typeCombo->setToolTip(QObject::tr("Se aplica al volver a iniciar sesión"));
    form->addRow(QObject::tr("Tipo de negocio:"), m_typeCombo);

    // Tema de toda la app: por computadora, se ve al momento sin guardar.
    auto *themeCombo = new QComboBox();
    themeCombo->setCursor(Qt::PointingHandCursor);
    for (const QString &name : Theme::names()) {
        QPixmap swatch(16, 16);
        swatch.fill(Theme::color("accent", name));
        themeCombo->addItem(QIcon(swatch), name);
    }
    themeCombo->setCurrentText(Theme::current());
    connect(themeCombo, &QComboBox::currentTextChanged, this, &Theme::apply);
    auto *darkCheck = new QCheckBox(QObject::tr("Modo oscuro"));
    darkCheck->setCursor(Qt::PointingHandCursor);
    darkCheck->setChecked(Theme::dark());
    connect(darkCheck, &QCheckBox::toggled, this, &Theme::setDark);
    // Tema personalizado: un archivo .opostema que solo cambia colores (ver ThemeFile).
    auto *loadTheme = new QPushButton(QObject::tr("Cargar tema…"));
    loadTheme->setToolTip(Theme::customName().isEmpty() ? QObject::tr("Archivo .opostema: solo cambia los colores de la app")
                                                        : QObject::tr("Personalizado cargado: %1").arg(Theme::customName()));
    connect(loadTheme, &QPushButton::clicked, this, [this, themeCombo, loadTheme] {
        const QString path = QFileDialog::getOpenFileName(this, QObject::tr("Cargar tema"), QString(), QObject::tr("Tema de OpenPOS (*.opostema)"));
        if (path.isEmpty()) return;
        const QString error = Theme::loadCustom(path);
        if (!error.isEmpty()) return void(QMessageBox::warning(this, QObject::tr("Tema"), error));
        QPixmap swatch(16, 16);
        swatch.fill(Theme::color("accent", Theme::Custom));
        const int at = themeCombo->findText(Theme::Custom);
        if (at < 0) themeCombo->addItem(QIcon(swatch), Theme::Custom);
        else themeCombo->setItemIcon(at, QIcon(swatch));
        themeCombo->setCurrentText(Theme::Custom);
        loadTheme->setToolTip(QObject::tr("Personalizado cargado: %1").arg(Theme::customName()));
    });
    auto *themeRow = new QHBoxLayout();
    themeRow->addWidget(themeCombo, 1);
    themeRow->addWidget(loadTheme);
    themeRow->addWidget(darkCheck);
    form->addRow(QObject::tr("Tema:"), themeRow);
    m_wifiSsidEdit = new QLineEdit();
    m_wifiSsidEdit->setPlaceholderText(QObject::tr("Nombre del hotspot donde los clientes ven el menú"));
    m_wifiPasswordEdit = new QLineEdit();
    m_wifiPasswordEdit->setPlaceholderText(QObject::tr("Contraseña WPA del hotspot (se imprime en el QR de cada mesa)"));
    form->addRow(QObject::tr("Wifi de clientes:"), m_wifiSsidEdit);
    QHBoxLayout *wifiPassRow = maskedRow(m_wifiPasswordEdit);
    form->addRow(QObject::tr("Contraseña del wifi:"), wifiPassRow);
    m_menu3dCheck = new QCheckBox(QObject::tr("Platillos en 3D (los que tengan modelo, en Productos)"));
    m_menu3dCheck->setCursor(Qt::PointingHandCursor);
    m_gameTruthCheck = new QCheckBox(QObject::tr("Verdad o reto"));
    m_gameTruthCheck->setCursor(Qt::PointingHandCursor);
    m_gameGuessCheck = new QCheckBox(QObject::tr("Adivina el personaje (cada quien en su teléfono)"));
    m_gameGuessCheck->setCursor(Qt::PointingHandCursor);
    m_menuDesignCombo = new QComboBox();
    m_menuDesignCombo->setCursor(Qt::PointingHandCursor);
    m_menuDesignCombo->setAccessibleName(QObject::tr("Diseño del menú de clientes"));
    const QStringList designNames{QObject::tr("Clásico (naranja y blanco)"), QObject::tr("Elegante (azul marino y dorado)"), QObject::tr("Dibujado (crema y azul, a mano)"),
                                  QObject::tr("Barra oscura (carbón y rojo)"), QObject::tr("Naranja y negro")};
    for (int i = 0; i < StoreConfig::MenuDesigns.size(); ++i) m_menuDesignCombo->addItem(designNames[i], StoreConfig::MenuDesigns[i]);
    form->addRow(QObject::tr("Diseño del menú:"), m_menuDesignCombo);
    form->addRow(QObject::tr("Menú de clientes:"), m_menu3dCheck);
    form->addRow(QObject::tr("Juegos:"), m_gameTruthCheck);
    form->addRow("", m_gameGuessCheck);
    m_blindCutCheck = new QCheckBox(QObject::tr("Corte a ciegas"));
    m_blindCutCheck->setCursor(Qt::PointingHandCursor);
    m_blindCutCheck->setToolTip(QObject::tr("El vendedor captura lo que contó sin ver cuánto debería haber; al guardar el corte se le muestra lo registrado y la diferencia"));
    form->addRow(QObject::tr("Corte de caja:"), m_blindCutCheck);
    layout->addWidget(storeBox);

    // Lo que la tienda no usa no estorba en la barra: no sale para nadie. Mismo orden que StoreConfig::Sections.
    auto *sectionsBox = new QGroupBox(QObject::tr("Secciones"));
    sectionsBox->setToolTip(QObject::tr("Se aplica al volver a iniciar sesión"));
    auto *sectionsLayout = new QVBoxLayout(sectionsBox);
    sectionsLayout->addWidget(new QLabel(QObject::tr("Desmarca las que tu negocio no usa; se ocultan para todos al volver a iniciar sesión.")));
    const QStringList sectionNames{QObject::tr("Devoluciones"), QObject::tr("Corte de caja"), QObject::tr("Estadísticas (restaurante)"),
                                   QObject::tr("Clientes"), QObject::tr("Promociones"), QObject::tr("Registros"), QObject::tr("Pedidos")};
    for (int i = 0; i < StoreConfig::Sections.size(); ++i) {
        auto *check = new QCheckBox(sectionNames[i]);
        check->setCursor(Qt::PointingHandCursor);
        m_sectionChecks.insert(StoreConfig::Sections[i], check);
        sectionsLayout->addWidget(check);
    }
    layout->addWidget(sectionsBox);

    auto *logoBox = new QGroupBox(QObject::tr("Logo del ticket"));
    auto *logoRow = new QVBoxLayout(logoBox);
    m_logoPreview = new QLabel(QObject::tr("Sin logo"));
    m_logoPreview->setFixedSize(150, 150);
    m_logoPreview->setObjectName("imagePreview");
    m_logoPreview->setAlignment(Qt::AlignCenter);
    auto *chooseLogoBtn = new QPushButton(Theme::icon("photo"), QObject::tr("Elegir logo (se mostrará en blanco y negro)"));
    m_logoPlaceCombo = new QComboBox();
    m_logoPlaceCombo->setCursor(Qt::PointingHandCursor);
    m_logoPlaceCombo->setAccessibleName(QObject::tr("Lugar del logo en el ticket"));
    m_logoPlaceCombo->addItem(QObject::tr("Arriba, centrado"), false);
    m_logoPlaceCombo->addItem(QObject::tr("En la esquina, junto al nombre (más chico)"), true);
    logoRow->addWidget(m_logoPreview);
    logoRow->addWidget(chooseLogoBtn);
    logoRow->addWidget(m_logoPlaceCombo);
    layout->addWidget(logoBox);
    connect(chooseLogoBtn, &QPushButton::clicked, this, &StoreConfigWidget::onChooseLogo);
    const auto addPreviewButton = [this, &layout] { // en Tienda y ticket, y en Impresora (por el ancho del papel)
        auto *btn = new QPushButton(Theme::icon("eye"), QObject::tr("Vista previa del ticket"));
        connect(btn, &QPushButton::clicked, this, &StoreConfigWidget::onPreviewTicket);
        layout->addWidget(btn, 0, Qt::AlignLeft);
    };
    addPreviewButton();

    layout->addStretch();
    // Impresora y Pagos usan los permisos de Tienda y ticket, de donde salieron: nadie gana ni pierde acceso.
    layout = addPage("printer", QObject::tr("Impresora"), Perm::CfgTiendaVer, Perm::CfgTienda);
    // Impresora del ticket: por computadora, como el tema; se guarda al elegir.
    auto *printerBox = new QGroupBox(QObject::tr("Impresora del ticket (esta computadora)"));
    auto *printerForm = spaced(new QFormLayout(printerBox));
    m_printerCombo = new QComboBox();
    const QString savedPrinter = QSettings().value("ticket/printer").toString();
    fillPrinters(savedPrinter.isEmpty() ? QStringList() : QStringList{savedPrinter}); // la elegida, mientras se buscan (eventFilter)
    m_printerCombo->installEventFilter(this);
    m_printerCombo->setCursor(Qt::PointingHandCursor);
    auto *paperCombo = new QComboBox();
    paperCombo->setCursor(Qt::PointingHandCursor);
    paperCombo->addItem(QObject::tr("80 mm"), 80);
    paperCombo->addItem(QObject::tr("58 mm"), 58);
    paperCombo->addItem(QObject::tr("Otro…"));
    auto *paperSpin = new QSpinBox();
    paperSpin->setRange(TicketPrinter::MinPaper, TicketPrinter::MaxPaper);
    paperSpin->setSuffix(QObject::tr(" mm"));
    paperSpin->setAccessibleName(QObject::tr("Ancho del papel:"));
    const int savedPaper = QSettings().value("ticket/paper", 80).toInt();
    paperSpin->setValue(savedPaper);
    const int paperIndex = paperCombo->findData(savedPaper);
    paperCombo->setCurrentIndex(paperIndex < 0 ? paperCombo->count() - 1 : paperIndex);
    if (paperIndex >= 0) paperSpin->hide();
    printerForm->addRow(QObject::tr("Impresora:"), m_printerCombo);
    printerForm->addRow(QObject::tr("Ancho del papel:"), paperCombo);
    printerForm->addRow(QString(), paperSpin);
    auto *printerHint = new QLabel(QObject::tr("Con una impresora elegida, tickets, pedidos y vales se imprimen directo, sin vista previa. "
                                               "Las comandas de cocina salen en la impresora predeterminada del sistema, con este mismo ancho."));
    printerHint->setWordWrap(true);
    printerHint->setObjectName("hint");
    printerForm->addRow(printerHint);
    auto *drawerCheck = new QCheckBox(QObject::tr("Abrir el cajón de dinero al cobrar en efectivo"));
    drawerCheck->setChecked(QSettings().value("ticket/drawer").toBool());
    auto *drawerBtn = new QPushButton(QObject::tr("Probar cajón"));
    auto *drawerHint = new QLabel(QObject::tr("El cajón va conectado a la impresora térmica elegida arriba. No lo actives con una impresora "
                                              "de tinta o láser: imprimiría hojas con basura."));
    drawerHint->setWordWrap(true);
    drawerHint->setObjectName("hint");
    printerForm->addRow(drawerCheck);
    printerForm->addRow(drawerHint);
    printerForm->addRow(drawerBtn);
    layout->addWidget(printerBox);
    // Sin impresora elegida no hay a dónde mandar la orden.
    const auto enableDrawer = [this, drawerCheck, drawerBtn] {
        const bool chosen = !m_printerCombo->currentData().toString().isEmpty();
        drawerCheck->setEnabled(chosen);
        drawerBtn->setEnabled(chosen);
        if (!chosen) drawerCheck->setChecked(false);
    };
    connect(drawerCheck, &QCheckBox::toggled, this, [](bool on) { QSettings().setValue("ticket/drawer", on); });
    connect(m_printerCombo, &QComboBox::currentIndexChanged, this, enableDrawer);
    enableDrawer();
    connect(drawerBtn, &QPushButton::clicked, this, [this] {
        if (!TicketPrinter::openDrawer())
            QMessageBox::warning(this, QObject::tr("Cajón de dinero"), QObject::tr("No se pudo enviar la orden a la impresora. Revisa que esté conectada."));
    });
    addPreviewButton();
    connect(m_printerCombo, &QComboBox::currentIndexChanged, this, [this] {
        QSettings().setValue("ticket/printer", m_printerCombo->currentData().toString());
    });
    const auto savePaper = [paperCombo, paperSpin] {
        const bool other = !paperCombo->currentData().isValid();
        paperSpin->setVisible(other);
        QSettings().setValue("ticket/paper", other ? paperSpin->value() : paperCombo->currentData().toInt());
    };
    connect(paperCombo, &QComboBox::currentIndexChanged, this, savePaper);
    connect(paperSpin, &QSpinBox::valueChanged, this, savePaper);

    layout->addStretch();
    layout = addPage("cash-register", QObject::tr("Pagos"), Perm::CfgTiendaVer, Perm::CfgTienda);
    // Cobro por transferencia: lo que esté puesto se muestra al cobrar; el cliente teclea el monto en su app.
    auto *transferBox = new QGroupBox(QObject::tr("Cobro por transferencia"));
    auto *transferForm = spaced(new QFormLayout(transferBox));
    m_transferInfoEdit = new QLineEdit();
    m_transferInfoEdit->setPlaceholderText(QObject::tr("Ej. 012180001234567891"));
    transferForm->addRow(QObject::tr("CLABE interbancaria:"), m_transferInfoEdit);
    m_transferHolderEdit = new QLineEdit();
    m_transferHolderEdit->setPlaceholderText(QObject::tr("Ej. Juan Pérez"));
    transferForm->addRow(QObject::tr("Titular:"), m_transferHolderEdit);
    m_transferBankEdit = new QLineEdit();
    m_transferBankEdit->setPlaceholderText(QObject::tr("Ej. BBVA"));
    transferForm->addRow(QObject::tr("Banco:"), m_transferBankEdit);
    m_codiPreview = new QLabel();
    m_codiPreview->setFixedSize(150, 150);
    m_codiPreview->setObjectName("imagePreview");
    m_codiPreview->setAlignment(Qt::AlignCenter);
    auto *chooseCodiBtn = new QPushButton(Theme::icon("photo"), QObject::tr("Elegir imagen"));
    auto *removeCodiBtn = new QPushButton(Theme::icon("trash"), QObject::tr("Quitar"));
    auto *codiButtons = new QHBoxLayout();
    codiButtons->addWidget(chooseCodiBtn);
    codiButtons->addWidget(removeCodiBtn);
    codiButtons->addStretch();
    auto *codiCol = new QVBoxLayout();
    codiCol->addWidget(m_codiPreview);
    codiCol->addLayout(codiButtons);
    auto *codiHint = new QLabel(QObject::tr("Elige una captura del QR estático de CoDi de la app de tu banco: se lee su contenido y se muestra limpio, sin el resto de la captura."));
    codiHint->setWordWrap(true);
    codiCol->addWidget(codiHint);
    transferForm->addRow(QObject::tr("QR de CoDi:"), codiCol);
    layout->addWidget(transferBox);
    connect(chooseCodiBtn, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, QObject::tr("QR de CoDi"), QString(), QObject::tr("Imágenes (*.png *.jpg *.jpeg *.bmp)"));
        if (path.isEmpty()) return;
        QFile file(path);
        const QImage img = file.size() <= 10 * 1024 * 1024 ? QImage(path) : QImage();
        if (img.isNull())
            return void(QMessageBox::warning(this, QObject::tr("QR de CoDi"), QObject::tr("No se pudo abrir la imagen (máximo 10 MB).")));
        const QString payload = BarcodeGenerator::readQrCode(img);
        if (payload.isEmpty())
            return void(QMessageBox::warning(this, QObject::tr("QR de CoDi"), QObject::tr("No se encontró un código QR en la imagen. Prueba con una captura más nítida o recortada.")));
        setCodiPayload(payload);
        m_autoSave->start();
    });
    connect(removeCodiBtn, &QPushButton::clicked, this, [this] { setCodiPayload({}); m_autoSave->start(); });

    layout->addStretch();
    layout = addPage("receipt-refund", QObject::tr("Política de devoluciones"), Perm::CfgDevolucionesVer, Perm::CfgDevoluciones);
    sections->item(sections->count() - 1)->setHidden(!me.has(Perm::CfgDevolucionesVer) || StoreConfigRepository::load().restaurant); // en restaurante no hay devoluciones
    auto *returnsBox = new QGroupBox(QObject::tr("Política de devoluciones"));
    auto *returnsForm = spaced(new QFormLayout(returnsBox));
    auto *defectLabel = new QLabel(QObject::tr("Por falla del producto: %1 días naturales desde la venta. Lo marca la ley; no se puede cambiar.")
                                       .arg(StoreConfig::DefectReturnDays));
    defectLabel->setWordWrap(true);
    returnsForm->addRow(defectLabel);
    m_returnDaysSpin = new QSpinBox();
    m_returnDaysSpin->setRange(0, 365);
    m_returnDaysSpin->setCursor(Qt::PointingHandCursor);
    m_returnDaysSpin->setAccessibleName(QObject::tr("Días de la política de devoluciones"));
    returnsForm->addRow(QObject::tr("Días:"), m_returnDaysSpin);
    auto *returnsHint = new QLabel(QObject::tr("Días naturales en que la tienda acepta devoluciones sin falla (cambio de opinión). "
                                               "0 = no hay política: solo se aceptan por falla. Ponlo también en el pie del ticket."));
    returnsHint->setWordWrap(true);
    returnsHint->setObjectName("hint");
    returnsForm->addRow(returnsHint);
    layout->addWidget(returnsBox);
    auto *warrantyBox = new QGroupBox(QObject::tr("Garantías"));
    auto *warrantyLayout = new QVBoxLayout(warrantyBox);
    auto *warrantyHint = new QLabel(QObject::tr("La garantía se activa en cada producto (Productos → \"Tiene garantía\"), con sus días; "
                                                "por ley no menos de %1. Un producto con garantía acepta devoluciones por falla "
                                                "hasta esos días.").arg(Product::MinWarrantyDays));
    warrantyHint->setWordWrap(true);
    warrantyLayout->addWidget(warrantyHint);
    layout->addWidget(warrantyBox);
    layout->addStretch();
    layout = addPage("language", QObject::tr("Idioma"), Perm::CfgIdiomaVer, Perm::CfgIdioma);

    // Idioma de la app: por computadora, como el tema. main.cpp lo carga al arrancar.
    auto *languageBox = new QGroupBox(QObject::tr("Idioma de esta computadora"));
    auto *languageForm = spaced(new QFormLayout(languageBox));
    auto *languageCombo = new QComboBox();
    languageCombo->setCursor(Qt::PointingHandCursor);
    languageCombo->setAccessibleName(QObject::tr("Idioma"));
    // Cada idioma con su propio nombre, para encontrarlo aunque la app esté en otro.
    for (const auto &[code, name] : {std::pair{"es", "Español"}, std::pair{"en", "English"}, std::pair{"pt", "Português"},
                                     std::pair{"fr", "Français"}, std::pair{"zh_CN", "中文（简体）"}})
        languageCombo->addItem(QString::fromUtf8(name), QString(code));
    languageCombo->setCurrentIndex(qMax(0, languageCombo->findData(QSettings().value("ui/language", "es").toString())));
    connect(languageCombo, &QComboBox::currentIndexChanged, this, [this, languageCombo] {
        QSettings().setValue("ui/language", languageCombo->currentData().toString());
        QMessageBox::information(this, QObject::tr("Idioma"), QObject::tr("Se aplica al volver a abrir OpenPOS."));
    });
    languageForm->addRow(QObject::tr("Idioma:"), languageCombo);
    languageForm->addRow(new QLabel(QObject::tr("Cambia los textos de las pantallas y del ticket. Lo que escribiste "
                                                "(productos, categorías, nombre de la tienda) no se traduce.")));
    layout->addWidget(languageBox);
    layout->addStretch();
    layout = addPage("send", QObject::tr("Telegram"), Perm::CfgTelegramVer, Perm::CfgTelegram);

    // --- Telegram ---
    auto *telegramBox = new QGroupBox(QObject::tr("Notificaciones por Telegram"));
    auto *telegramLayout = spaced(new QFormLayout(telegramBox));
    m_telegramEnabledCheck = new QCheckBox(QObject::tr("Habilitar notificaciones por Telegram"));
    m_telegramEnabledCheck->setCursor(Qt::PointingHandCursor);
    m_telegramTokenEdit = new QLineEdit();
    m_telegramTokenEdit->setPlaceholderText(QObject::tr("Token del bot (BotFather); se guarda solo en esta computadora"));
    m_telegramChatIdEdit = new QLineEdit();
    m_telegramChatIdEdit->setPlaceholderText(QObject::tr("Chat ID del administrador o del grupo"));
    auto *testBtn = new QPushButton(Theme::icon("send"), QObject::tr("Enviar mensaje de prueba"));

    telegramLayout->addRow(m_telegramEnabledCheck);
    telegramLayout->addRow(QObject::tr("Bot Token:"), maskedRow(m_telegramTokenEdit));
    telegramLayout->addRow(QObject::tr("Chat ID:"), m_telegramChatIdEdit);
    telegramLayout->addRow(testBtn);
    auto *groupHint = new QLabel(QObject::tr("Para avisar a un grupo: agrega el bot al grupo y pon aquí el Chat ID del grupo, que empieza con el signo menos "
                                             "(por ejemplo -1001234567890). Un número sin el menos es el chat de una persona."));
    groupHint->setWordWrap(true);
    groupHint->setObjectName("hint");
    telegramLayout->addRow(groupHint);
    layout->addWidget(telegramBox);

    auto *eventsBox = new QGroupBox(QObject::tr("Qué avisar"));
    auto *eventsLayout = new QVBoxLayout(eventsBox);
    m_notifyReturnsCheck = new QCheckBox(QObject::tr("Devoluciones"));
    m_notifyReturnsCheck->setCursor(Qt::PointingHandCursor);
    m_notifyReturnsCheck->setToolTip(QObject::tr("Sin marcar, las devoluciones solo quedan en el registro."));
    m_notifyReturnsCheck->setHidden(StoreConfigRepository::load().restaurant); // en restaurante no hay devoluciones
    eventsLayout->addWidget(m_notifyReturnsCheck);
    // Mismo orden que StoreConfig::TelegramEvents.
    const QStringList eventNames{QObject::tr("Corte de caja"), QObject::tr("Apertura de caja"), QObject::tr("Entradas y salidas de efectivo"),
                                 QObject::tr("Acciones autorizadas por un supervisor"), QObject::tr("Productos que llegan a su mínimo"),
                                 QObject::tr("Cada venta"), QObject::tr("Pedidos y cotizaciones nuevos"),
                                 QObject::tr("Tickets cancelados sin cobrar"), QObject::tr("Tickets reimpresos")};
    for (int i = 0; i < StoreConfig::TelegramEvents.size(); ++i) {
        auto *check = new QCheckBox(eventNames[i]);
        check->setCursor(Qt::PointingHandCursor);
        m_telegramChecks.insert(StoreConfig::TelegramEvents[i], check);
        eventsLayout->addWidget(check);
    }
    layout->addWidget(eventsBox);
    connect(testBtn, &QPushButton::clicked, this, &StoreConfigWidget::onTestTelegram);

    layout->addStretch();
    layout = addPage("device-mobile", QObject::tr("Escáner de teléfono"), Perm::CfgEscanerVer, Perm::CfgEscanerVer); // solo se consulta

    // --- Escáner de teléfono: datos para la app OpenPOS. El código va oculto hasta pedir verlo. ---
    auto *scannerBox = new QGroupBox(QObject::tr("Escáner de teléfono (app OpenPOS)"));
    auto *scannerLayout = spaced(new QFormLayout(scannerBox));
    auto *ipLabel = new QLabel(ScannerServer::localIp());
    auto *portLabel = new QLabel(QString::number(ScannerServer::DefaultPort));
    for (QLabel *l : {ipLabel, portLabel}) l->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto *keyEdit = new QLineEdit(ScannerServer::pairingKey());
    keyEdit->setReadOnly(true);
    scannerLayout->addRow(QObject::tr("IP local:"), ipLabel);
    scannerLayout->addRow(QObject::tr("Puerto:"), portLabel);
    scannerLayout->addRow(QObject::tr("Código:"), maskedRow(keyEdit));

    // Huella del certificado HTTPS: el teléfono solo acepta un POS con esta huella.
    QSslCertificate cert;
    QSslKey certKey;
    QString certError;
    const QString fp = TlsIdentity::load(QFileInfo(DatabaseManager::localPath()).path(), &cert, &certKey, &certError)
                           ? TlsIdentity::fingerprint(cert) : QString();
    QString fpShown = fp; // en bloques de 8 para que parta en renglones; el teléfono ignora los espacios
    for (int i = fpShown.size() - 8; i > 0; i -= 8) fpShown.insert(i, ' ');
    auto *fpLabel = new QLabel(fp.isEmpty() ? certError : fpShown);
    fpLabel->setWordWrap(true);
    fpLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    fpLabel->setStyleSheet("font-family: monospace;");
    scannerLayout->addRow(QObject::tr("Huella:"), fpLabel);

    // El QR lleva el código: oculto hasta pedirlo, como el campo de arriba.
    QUrlQuery qrQuery;
    qrQuery.addQueryItem("ip", ScannerServer::localIp());
    qrQuery.addQueryItem("port", QString::number(ScannerServer::DefaultPort));
    qrQuery.addQueryItem("k", ScannerServer::pairingKey());
    qrQuery.addQueryItem("fp", fp);
    const auto qr = qrcodegen::QrCode::encodeText(("openpos://escaner?" + qrQuery.toString(QUrl::FullyEncoded)).toUtf8().constData(),
                                                  qrcodegen::QrCode::Ecc::MEDIUM);
    const int border = 4, scale = 6, side = (qr.getSize() + 2 * border) * scale;
    QImage qrImage(side, side, QImage::Format_RGB32);
    qrImage.fill(Qt::white);
    QPainter painter(&qrImage);
    for (int y = 0; y < qr.getSize(); ++y)
        for (int x = 0; x < qr.getSize(); ++x)
            if (qr.getModule(x, y)) painter.fillRect((x + border) * scale, (y + border) * scale, scale, scale, Qt::black);
    painter.end();
    auto *qrLabel = new QLabel();
    qrLabel->setPixmap(QPixmap::fromImage(qrImage));
    qrLabel->setAccessibleName(QObject::tr("Código QR para configurar la app del teléfono"));
    qrLabel->setVisible(false);
    auto *qrBtn = new QPushButton(QObject::tr("Mostrar código QR"));
    qrBtn->setCheckable(true);
    qrBtn->setCursor(Qt::PointingHandCursor);
    qrBtn->setEnabled(!fp.isEmpty());
    connect(qrBtn, &QPushButton::toggled, qrLabel, [qrLabel, qrBtn](bool shown) {
        qrLabel->setVisible(shown);
        qrBtn->setText(shown ? QObject::tr("Ocultar código QR") : QObject::tr("Mostrar código QR"));
    });
    scannerLayout->addRow(qrBtn);
    scannerLayout->addRow(qrLabel);
    auto *hint = new QLabel(QObject::tr("En la app del teléfono: Configuración → Escanear código QR del POS. O escribe estos datos a mano. "
                            "Teléfono y computadora deben estar en la misma red wifi."));
    hint->setWordWrap(true);
    hint->setObjectName("hint");
    scannerLayout->addRow(hint);
    layout->addWidget(scannerBox);
    layout->addStretch();

    if (StoreConfigRepository::load().restaurant) { // se aplica al volver a iniciar sesión, como el resto del modo
        layout = addPage("users", QObject::tr("Personajes del juego"), Perm::CfgJuegosVer, Perm::CfgJuegos);
        layout->addWidget(new CharactersWidget(), 1);
        layout = addPage("file-text", QObject::tr("Verdad o reto"), Perm::CfgJuegosVer, Perm::CfgJuegos);
        layout->addWidget(new PromptsWidget(), 1);
    }

    // Sistema: por computadora, como la impresora.
    layout = addPage("settings", QObject::tr("Sistema"), Perm::CfgTiendaVer, Perm::CfgTienda);
    auto *systemBox = new QGroupBox(QObject::tr("En esta computadora"));
    auto *systemLayout = new QVBoxLayout(systemBox);
    auto *autostartCheck = new QCheckBox(QObject::tr("Abrir OpenPOS al encender la computadora"));
    autostartCheck->setChecked(Launcher::autostart());
    auto *autostartHint = new QLabel(QObject::tr("Se abre al iniciar sesión en la computadora y pide el usuario y la contraseña de siempre."));
    autostartHint->setWordWrap(true);
    autostartHint->setObjectName("hint");
#ifdef Q_OS_WIN
    const QString shortcutText = QObject::tr("Crear acceso directo en el escritorio");
#else
    const QString shortcutText = QObject::tr("Agregar al menú de aplicaciones (.desktop)");
#endif
    auto *shortcutBtn = new QPushButton(Theme::icon("plus"), shortcutText);
    systemLayout->addWidget(autostartCheck);
    systemLayout->addWidget(autostartHint);
    systemLayout->addWidget(shortcutBtn, 0, Qt::AlignLeft);
    layout->addWidget(systemBox);
    layout->addStretch();
    connect(autostartCheck, &QCheckBox::clicked, this, [this, autostartCheck](bool on) {
        if (Launcher::setAutostart(on, Launcher::program())) return;
        autostartCheck->setChecked(!on);
        QMessageBox::warning(this, QObject::tr("Sistema"), QObject::tr("No se pudo cambiar el inicio automático."));
    });
    connect(shortcutBtn, &QPushButton::clicked, this, [this] {
        if (Launcher::createShortcut(Launcher::program()))
            QMessageBox::information(this, QObject::tr("Sistema"), QObject::tr("Listo: ya puedes abrir OpenPOS desde ahí."));
        else QMessageBox::warning(this, QObject::tr("Sistema"), QObject::tr("No se pudo crear el acceso directo."));
    });

    layout = addPage("refresh", QObject::tr("Actualizar", "instalar una versión nueva"), Perm::CfgActualizar, Perm::CfgActualizar);
    auto *updateBox = new QGroupBox(QObject::tr("Actualizar OpenPOS"));
    auto *updateLayout = new QVBoxLayout(updateBox);
    const bool supported = !Updater::assetSuffix().isEmpty();
    QString updateText = QObject::tr("Versión instalada: %1").arg(OPENPOS_VERSION) + "\n";
    if (!supported) updateText += QObject::tr("No se publica una versión lista para este sistema: hay que compilarla.");
    else updateText += QObject::tr("Descarga la última versión publicada en GitHub y la instala. Antes respalda la base en uso en la carpeta backups.");
#ifdef Q_OS_LINUX
    if (supported) updateText += "\n" + QObject::tr("Se instala en %1").arg(Updater::appImagePath());
#endif
    auto *updateHint = new QLabel(updateText);
    updateHint->setWordWrap(true);
    updateHint->setObjectName("hint");
    auto *updateBtn = new QPushButton(Theme::icon("refresh"), QObject::tr("Buscar y aplicar actualización"));
    updateBtn->setEnabled(supported);
    auto *updateLog = new QPlainTextEdit();
    updateLog->setReadOnly(true);
    updateLog->setMinimumHeight(260);
    updateLog->setAccessibleName(QObject::tr("Avance de la actualización"));
    updateLog->setStyleSheet("font-family: monospace;");
    updateLayout->addWidget(updateHint);
    updateLayout->addWidget(updateBtn, 0, Qt::AlignLeft);
    updateLayout->addWidget(updateLog);
    layout->addWidget(updateBox);
    layout->addStretch();
    auto *updater = new Updater(this);
    connect(updateBtn, &QPushButton::clicked, this, [updater, updateBtn, updateLog] {
        updateBtn->setEnabled(false);
        updateLog->clear();
        updater->start(OPENPOS_VERSION);
    });
    connect(updater, &Updater::message, updateLog, &QPlainTextEdit::appendPlainText);
    connect(updater, &Updater::upToDate, updateBtn, [updateBtn] { updateBtn->setEnabled(true); });
    connect(updater, &Updater::failed, this, [this, updateBtn, updateLog](const QString &error) {
        updateBtn->setEnabled(true);
        updateLog->appendPlainText(error);
        QMessageBox::warning(this, QObject::tr("Actualizar", "instalar una versión nueva"), error);
    });
    connect(updater, &Updater::ready, this, [this, updateBtn](const QString &program, const QStringList &args) {
        updateBtn->setEnabled(true);
#ifdef Q_OS_WIN
        const QString question = QObject::tr("La versión nueva está descargada. ¿Cerrar OpenPOS e instalarla ahora? Se vuelve a abrir solo.\n"
                                             "Si hay un ticket abierto en Ventas, se descarta.");
#else
        const QString question = QObject::tr("Listo. ¿Reiniciar OpenPOS ahora para usar la versión nueva?\n"
                                             "Si hay un ticket abierto en Ventas, se descarta.");
#endif
        if (QMessageBox::question(this, QObject::tr("Actualizar", "instalar una versión nueva"), question) != QMessageBox::Yes) return;
        if (QProcess::startDetached(program, args)) qApp->exit(); // no quit(): ya confirmó, y MainWindow volvería a preguntar
        else QMessageBox::warning(this, QObject::tr("Actualizar", "instalar una versión nueva"), QObject::tr("No se pudo abrir la versión nueva: ciérrala y ábrela a mano."));
    });

    layout = addPage("file-text", QObject::tr("Acerca de"), 0, 0); // sin permiso propio: la ve quien entra a Configuración
    layout->addWidget(new AboutWidget(), 1);

    for (int i = 0; i < sections->count(); ++i)
        if (!sections->item(i)->isHidden()) { sections->setCurrentRow(i); break; } // la primera que puede ver

    // Fuera de las secciones: estado del autoguardado.
    m_saveStatus = new QLabel(QObject::tr("Los cambios se guardan solos."));
    auto *saveRow = new QHBoxLayout();
    saveRow->addStretch();
    saveRow->addWidget(m_saveStatus);
    outer->addLayout(saveRow);

    // Cargar valores actuales
    StoreConfig cfg = StoreConfigRepository::load();
    m_nameEdit->setText(cfg.storeName);
    m_contactEdit->setText(cfg.contactInfo);
    m_ticketDescEdit->setPlainText(cfg.ticketDescription);
    m_logoPath = cfg.logoPath;
    m_logoPlaceCombo->setCurrentIndex(cfg.logoCorner ? 1 : 0);
    m_typeCombo->setCurrentIndex(cfg.restaurant ? 1 : 0);
    m_wifiSsidEdit->setText(cfg.wifiSsid);
    m_wifiPasswordEdit->setText(cfg.wifiPassword);
    m_transferInfoEdit->setText(cfg.transferInfo);
    m_transferHolderEdit->setText(cfg.transferHolder);
    m_transferBankEdit->setText(cfg.transferBank);
    setCodiPayload(cfg.codiPayload);
    m_menu3dCheck->setChecked(cfg.menu3d);
    m_menuDesignCombo->setCurrentIndex(qMax(0, m_menuDesignCombo->findData(cfg.menuDesign)));
    m_gameTruthCheck->setChecked(cfg.gameTruth);
    m_gameGuessCheck->setChecked(cfg.gameGuess);
    m_blindCutCheck->setChecked(cfg.blindCut);
    m_returnDaysSpin->setValue(cfg.returnDays);
    m_notifyReturnsCheck->setChecked(cfg.notifyReturns);
    for (auto it = m_sectionChecks.cbegin(); it != m_sectionChecks.cend(); ++it) it.value()->setChecked(!cfg.hiddenSections.contains(it.key()));
    if (const QImage bw = TicketPrinter::logo(cfg.logoPath); !bw.isNull()) {
        m_logoPreview->setPixmap(QPixmap::fromImage(bw).scaled(150, 150, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    }
    m_telegramEnabledCheck->setChecked(cfg.telegramEnabled);
    for (auto it = m_telegramChecks.cbegin(); it != m_telegramChecks.cend(); ++it) it.value()->setChecked(cfg.telegramEvents.contains(it.key()));
    m_telegramTokenEdit->setText(cfg.telegramBotToken);
    m_telegramChatIdEdit->setText(cfg.telegramChatId);

    // Conectar después de cargar, para que llenar los campos no dispare un guardado.
    const auto schedule = [this] { m_autoSave->start(); };
    for (QLineEdit *e : {m_nameEdit, m_contactEdit, m_wifiSsidEdit, m_wifiPasswordEdit, m_transferInfoEdit, m_transferHolderEdit, m_transferBankEdit, m_telegramTokenEdit, m_telegramChatIdEdit})
        connect(e, &QLineEdit::textEdited, this, schedule);
    connect(m_ticketDescEdit, &QTextEdit::textChanged, this, schedule);
    for (QCheckBox *c : {m_menu3dCheck, m_gameTruthCheck, m_gameGuessCheck, m_blindCutCheck, m_telegramEnabledCheck, m_notifyReturnsCheck})
        connect(c, &QCheckBox::toggled, this, schedule);
    for (QCheckBox *c : m_sectionChecks) connect(c, &QCheckBox::toggled, this, schedule);
    for (QCheckBox *c : m_telegramChecks) connect(c, &QCheckBox::toggled, this, schedule);
    connect(m_returnDaysSpin, &QSpinBox::valueChanged, this, schedule);
    for (QComboBox *c : {m_typeCombo, m_menuDesignCombo, m_logoPlaceCombo})
        connect(c, &QComboBox::currentIndexChanged, this, schedule);

    // Lo del menú de clientes solo sirve en restaurante: en tienda no se ve (lo guardado se conserva).
    const auto showRestaurant = [this, form, wifiPassRow] {
        const bool restaurant = m_typeCombo->currentData().toBool();
        for (QWidget *w : std::initializer_list<QWidget *>{m_wifiSsidEdit, m_menuDesignCombo, m_menu3dCheck, m_gameTruthCheck, m_gameGuessCheck})
            form->setRowVisible(w, restaurant);
        form->setRowVisible(wifiPassRow, restaurant);
    };
    connect(m_typeCombo, &QComboBox::currentIndexChanged, this, showRestaurant);
    showRestaurant();
}

bool StoreConfigWidget::eventFilter(QObject *obj, QEvent *event) {
    // Al verse la sección y no al abrir Configuración: buscar impresoras tarda ~1 s. Cada vez, para que salgan las
    // recién conectadas; con una pausa, para que la sección se dibuje antes.
    if (obj == m_printerCombo && event->type() == QEvent::Show && !event->spontaneous())
        QTimer::singleShot(50, m_printerCombo, [this] {
            if (m_printerCombo->isVisible()) fillPrinters(QPrinterInfo::availablePrinterNames());
        });
    return QWidget::eventFilter(obj, event);
}

void StoreConfigWidget::fillPrinters(const QStringList &names) {
    const QSignalBlocker block(m_printerCombo);
    const QString saved = QSettings().value("ticket/printer").toString();
    m_printerCombo->clear();
    m_printerCombo->addItem(QObject::tr("Preguntar cada vez (vista previa)"), QString());
    for (const QString &name : names) m_printerCombo->addItem(name, name);
    if (m_printerCombo->findData(saved) < 0) m_printerCombo->addItem(QObject::tr("%1 (no disponible)").arg(saved), saved);
    m_printerCombo->setCurrentIndex(m_printerCombo->findData(saved));
}

void StoreConfigWidget::hideEvent(QHideEvent *event) {
    // Al cambiar de sección o cerrar la app con un cambio pendiente, se guarda ya.
    if (m_autoSave->isActive()) { m_autoSave->stop(); onSave(); }
    QWidget::hideEvent(event);
}

void StoreConfigWidget::setCodiPayload(const QString &payload) {
    m_codiPayload = payload;
    if (payload.isEmpty()) m_codiPreview->setText(QObject::tr("Sin QR"));
    else m_codiPreview->setPixmap(QPixmap::fromImage(BarcodeGenerator::qrCode(payload)).scaled(150, 150, Qt::KeepAspectRatio, Qt::FastTransformation));
}

void StoreConfigWidget::onChooseLogo() {
    QString path = QFileDialog::getOpenFileName(this, QObject::tr("Elegir logo"), QString(), QObject::tr("Imágenes (*.png *.jpg *.jpeg *.bmp)"));
    if (path.isEmpty()) return;
    m_logoPath = path;
    const QImage bw = TicketPrinter::logo(path);
    m_logoPreview->setPixmap(QPixmap::fromImage(bw).scaled(150, 150, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    m_autoSave->start();
}

StoreConfig StoreConfigWidget::formConfig() const {
    StoreConfig cfg;
    cfg.storeName = m_nameEdit->text().trimmed().isEmpty() ? QObject::tr("Mi Tienda") : m_nameEdit->text().trimmed();
    cfg.contactInfo = m_contactEdit->text().trimmed();
    cfg.ticketDescription = m_ticketDescEdit->toPlainText().trimmed();
    cfg.logoPath = m_logoPath;
    cfg.logoCorner = m_logoPlaceCombo->currentData().toBool();
    cfg.restaurant = m_typeCombo->currentData().toBool();
    cfg.wifiSsid = m_wifiSsidEdit->text().trimmed();
    cfg.wifiPassword = m_wifiPasswordEdit->text();
    cfg.transferInfo = m_transferInfoEdit->text().trimmed();
    cfg.transferHolder = m_transferHolderEdit->text().trimmed();
    cfg.transferBank = m_transferBankEdit->text().trimmed();
    cfg.codiPayload = m_codiPayload;
    cfg.menu3d = m_menu3dCheck->isChecked();
    cfg.menuDesign = m_menuDesignCombo->currentData().toString();
    cfg.gameTruth = m_gameTruthCheck->isChecked();
    cfg.gameGuess = m_gameGuessCheck->isChecked();
    cfg.blindCut = m_blindCutCheck->isChecked();
    cfg.returnDays = m_returnDaysSpin->value();
    cfg.notifyReturns = m_notifyReturnsCheck->isChecked();
    for (const QString &s : StoreConfig::Sections) if (!m_sectionChecks.value(s)->isChecked()) cfg.hiddenSections << s;
    cfg.telegramEnabled = m_telegramEnabledCheck->isChecked();
    cfg.telegramEvents.clear();
    for (const QString &e : StoreConfig::TelegramEvents) if (m_telegramChecks.value(e)->isChecked()) cfg.telegramEvents << e;
    cfg.telegramBotToken = m_telegramTokenEdit->text().trimmed();
    cfg.telegramChatId = m_telegramChatIdEdit->text().trimmed();
    return cfg;
}

// Con una venta inventada que enseña cada parte: número, pieza, a granel, descuento y cambio.
void StoreConfigWidget::onPreviewTicket() {
    const StoreConfig cfg = formConfig();
    Sale sale;
    sale.id = 123;
    sale.timestamp = QDateTime::currentDateTime();
    sale.sellerName = SessionManager::instance().currentUser().fullName;
    sale.storeDescription = cfg.ticketDescription;
    SaleItem piece, bulk;
    piece.title = QObject::tr("Producto de ejemplo");
    piece.quantity = 2;
    piece.unitPrice = 25;
    piece.discount = sale.totalDiscount = 5;
    bulk.title = QObject::tr("Producto a granel de ejemplo");
    bulk.byWeight = true;
    bulk.quantity = 750; // gramos
    bulk.unitPrice = 0.04;
    sale.items = {piece, bulk};
    sale.cashReceived = 100;

    QDialog dlg(this);
    dlg.setWindowTitle(QObject::tr("Vista previa del ticket"));
    auto *layout = new QVBoxLayout(&dlg);
    auto *paper = new QLabel();
    paper->setAccessibleName(QObject::tr("Ticket de ejemplo"));
    const QImage ticket = TicketPrinter::previewSaleTicket(sale, cfg);
    const qreal dpr = devicePixelRatioF();
    QPixmap pixmap = QPixmap::fromImage(ticket.scaledToWidth(qRound(ticket.width() * 0.6 * dpr), Qt::SmoothTransformation)); // ~1.3 veces el tamaño real
    pixmap.setDevicePixelRatio(dpr);
    paper->setPixmap(pixmap);
    auto *scroll = new QScrollArea();
    scroll->setWidget(paper);
    scroll->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    layout->addWidget(scroll, 1);
    auto *close = new QPushButton(QObject::tr("Cerrar"));
    close->setDefault(true);
    connect(close, &QPushButton::clicked, &dlg, &QDialog::accept);
    layout->addWidget(close, 0, Qt::AlignRight);
    const QSize size = pixmap.deviceIndependentSize().toSize();
    dlg.resize(size.width() + 60, qMin(size.height() + 90, window()->height())); // un ticket largo se recorre
    dlg.exec();
}

void StoreConfigWidget::onSave() {
    // Sin ventanas emergentes: con autoguardado saldrían a cada cambio. El error queda a la vista en rojo.
    const bool ok = StoreConfigRepository::save(formConfig());
    m_saveStatus->setText(ok ? QObject::tr("Guardado ✓") : QObject::tr("No se pudo guardar la configuración."));
    m_saveStatus->setStyleSheet(ok ? QString() : QStringLiteral("color: #c0392b; font-weight: bold;"));
}

void StoreConfigWidget::onTestTelegram() {
    m_autoSave->stop();
    onSave(); // los avisos usan lo guardado: que sea lo mismo que se prueba
    static TelegramService telegram;
    telegram.sendMessage(m_telegramTokenEdit->text().trimmed(),
                          m_telegramChatIdEdit->text().trimmed(),
                          QObject::tr("✅ Mensaje de prueba desde el POS."),
                          [self = QPointer<StoreConfigWidget>(this)](const QString &error) {
        if (!self) return; // se cambió de usuario antes de la respuesta
        if (!error.isEmpty())
            QMessageBox::warning(self, QObject::tr("Telegram"), error);
        else if (!self->m_telegramEnabledCheck->isChecked())
            QMessageBox::warning(self, QObject::tr("Telegram"),
                QObject::tr("El mensaje de prueba llegó, pero las notificaciones están apagadas: marca \"Habilitar notificaciones por Telegram\" para recibir los avisos."));
        else
            QMessageBox::information(self, QObject::tr("Enviado"), QObject::tr("Se envió el mensaje de prueba (revisa Telegram)."));
    });
}
