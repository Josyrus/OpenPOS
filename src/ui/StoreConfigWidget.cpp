#include "../services/include/BarcodeGenerator.h"
#include "../services/include/MenuServer.h"
#include "../database/include/ProductRepository.h"
#include "../database/include/RestaurantRepository.h"
#include "../models/Restaurant.h"
#include "include/Authorization.h"
#include "include/StoreConfigWidget.h"
#include "include/MigrationDialog.h"
#include "include/SaleTicketDialog.h"
#include "../services/include/SessionManager.h"
#include "../services/include/TicketPrinter.h"
#include "../services/include/Scale.h"
#include "../services/include/Updater.h"
#include "../services/include/ErrorLog.h"
#include "include/AboutWidget.h"
#include "../services/include/Launcher.h"
#include "include/CharactersWidget.h"
#include "include/PromptsWidget.h"
#include "../database/include/StoreConfigRepository.h"
#include "../database/include/UserRepository.h"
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
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QMessageBox>
#include <QPixmap>
#include <QImage>
#include <QPlainTextEdit>
#include <QInputDialog>
#include <QProcess>
#include <QDesktopServices>
#include <QDir>
#include <QStandardPaths>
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
#include <QDateTime>
#include <QMenu>
#include <QAction>
#include <QSerialPortInfo>
#include <QSettings>
#include <QUrlQuery>
#include <QPainter>
#include <QPointer>
#include <QSignalBlocker>
#include <QImage>
#include "include/Theme.h"
#include "include/Motion.h"
#include "include/SlideBox.h"
#include "include/ToggleSwitch.h"
#include "include/PointDialog.h"
#include "include/CustomerDisplay.h"
#include <QScreen>
#include "../services/include/PointPayment.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

// Formulario con aire entre etiquetas y campos (el espaciado por defecto queda apretado).
static QFormLayout *spaced(QFormLayout *form) {
    form->setHorizontalSpacing(14);
    form->setVerticalSpacing(10);
    return form;
}

// Campo secreto: oculto con puntos hasta tocar "Mostrar".
static QHBoxLayout *maskedRow(QLineEdit *edit) {
    edit->setEchoMode(QLineEdit::Password);
    auto *btn = new QPushButton(Theme::icon("eye"), QObject::tr("settings_show"));
    btn->setCheckable(true);
    btn->setCursor(Qt::PointingHandCursor);
    QObject::connect(btn, &QPushButton::toggled, edit, [edit, btn](bool shown) {
        edit->setEchoMode(shown ? QLineEdit::Normal : QLineEdit::Password);
        btn->setText(shown ? QObject::tr("settings_hide") : QObject::tr("settings_show"));
        btn->setIcon(Theme::icon(shown ? "eye-off" : "eye"));
    });
    auto *row = new QHBoxLayout();
    row->addWidget(edit, 1);
    row->addWidget(btn);
    return row;
}

static QStringList checkedNames(const QListWidget *list) {
    QStringList checked;
    for (int i = 0; i < list->count(); ++i)
        if (list->item(i)->checkState() == Qt::Checked) checked << list->item(i)->text();
    return checked;
}

// Tan alta como sus renglones: sin barra propia, la rueda siempre mueve la página.
static void showAllRows(QListWidget *list) {
    list->setSizeAdjustPolicy(QAbstractScrollArea::AdjustToContents);
    list->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    list->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
}

StoreConfigWidget::StoreConfigWidget(QWidget *parent) : QWidget(parent) {
    // Autoguardado: espera a que el usuario deje de teclear para no escribir en la base a cada letra.
    m_autoSave = new QTimer(this);
    m_autoSave->setSingleShot(true);
    m_autoSave->setInterval(800);
    connect(m_autoSave, &QTimer::timeout, this, &StoreConfigWidget::onSave);
    // Barra lateral de secciones: a la derecha solo se ve una, en vez de todo amontonado en una columna.
    auto *outer = new QVBoxLayout(this);
    auto *title = new QLabel(QObject::tr("settings_store_settings"));
    title->setObjectName("pageTitle");
    outer->addWidget(title);
    auto *body = new QHBoxLayout();
    body->setSpacing(18);
    auto *sections = new QListWidget();
    sections->setObjectName("subNav");
    sections->setFixedWidth(210);
    sections->setAccessibleName(QObject::tr("settings_settings_sections"));
    sections->setIconSize(QSize(20, 20));
    auto *pages = new QStackedWidget();
    body->addWidget(sections);
    body->addWidget(pages, 1);
    outer->addLayout(body, 1);
    connect(sections, &QListWidget::currentRowChanged, pages, [pages](int row) {
        Motion::fade(pages);
        pages->setCurrentIndex(row);
    });

    // Cada sección desplazable: si la ventana es baja, las filas conservan su alto y aparece la barra.
    // Cada sección con su permiso de ver y de editar: sin ver, no sale en la lista; sin editar, se ve sin poder cambiarla.
    // Se arman todas igual: onSave lee todos los campos, y los que no se tocan guardan lo que ya tenían.
    const User &me = SessionManager::instance().currentUser();
    auto addPage = [&](const QString &icon, const QString &name, qint64 view, qint64 edit) {
        auto *item = new QListWidgetItem(Theme::icon(icon), name);
        if (!me.has(view)) item->setFlags(Qt::NoItemFlags); // oculta no basta: al teclear su nombre en la lista se llegaba a ella
        // Alto fijo: si la lista se mide antes de aplicar el estilo, las filas salen encimadas.
        item->setSizeHint(QSize(0, 46));
        sections->addItem(item);
        item->setHidden(!me.has(view)); // ya en la lista: antes de agregarlo, Qt lo ignora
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
        const bool shown = me.has(view) && !me.needsAuthorization(view);
        if (!shown) content->hide(); // mostrarlo aquí, sin padre, lo abría un instante como ventana suelta
        // Candado: una vez por página (se guarda sola; pedirlo en cada cambio estorbaría).
        if (me.needsAuthorization(view) || (me.has(edit) && me.needsAuthorization(edit))) {
            auto *unlock = new QPushButton(Theme::icon("lock"), shown ? QObject::tr("settings_authorize_edit") : QObject::tr("common_authorize_view"));
            unlock->setCursor(Qt::PointingHandCursor);
            holderLayout->addWidget(unlock, 0, Qt::AlignLeft);
            connect(unlock, &QPushButton::clicked, this, [this, unlock, content, name, view, edit] {
                const User &me = SessionManager::instance().currentUser();
                if (!content->isVisible()) {
                    if (!Authorization::request(this, view, QObject::tr("settings_view_settings").arg(name))) return;
                    content->setVisible(true);
                    if (edit == view) content->setEnabled(true);
                    if (edit == view || !me.has(edit) || !me.needsAuthorization(edit)) return unlock->hide();
                    return unlock->setText(QObject::tr("settings_authorize_edit"));
                }
                if (!Authorization::request(this, edit, QObject::tr("settings_edit_settings").arg(name))) return;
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
    QVBoxLayout *layout = addPage("building-store", QObject::tr("settings_store_ticket"), Perm::CfgTiendaVer, Perm::CfgTienda);

    auto *storeBox = new QGroupBox(QObject::tr("settings_store_details"));
    auto *form = m_storeForm = spaced(new QFormLayout(storeBox));
    m_nameEdit = new QLineEdit();
    m_taxIdEdit = new QLineEdit();
    m_addressEdit = new QLineEdit();
    m_contactEdit = new QLineEdit();
    m_ticketDescEdit = new QTextEdit();
    m_ticketDescEdit->setMaximumHeight(80);
    m_ticketDescEdit->setPlaceholderText(QObject::tr("settings_text_shown_bottom_each_ticket"));

    form->addRow(QObject::tr("settings_store_name"), m_nameEdit);
    form->addRow(QObject::tr("customers_tax_id_label"), m_taxIdEdit);
    form->addRow(QObject::tr("settings_address"), m_addressEdit);
    form->addRow(QObject::tr("settings_contact_information"), m_contactEdit);
    form->addRow(QObject::tr("settings_ticket_description"), m_ticketDescEdit);
    m_typeCombo = new QComboBox();
    m_typeCombo->setCursor(Qt::PointingHandCursor);
    m_typeCombo->addItem(Theme::icon("building-store"), QObject::tr("settings_store"), false);
    m_typeCombo->addItem(Theme::icon("tools-kitchen"), QObject::tr("settings_restaurant_tables_waiters_kitchen_orders"), true);
    m_typeCombo->setToolTip(QObject::tr("settings_type_applies_now"));
    form->addRow(QObject::tr("settings_business_type"), m_typeCombo);

    m_wifiSsidEdit = new QLineEdit();
    m_wifiSsidEdit->setPlaceholderText(QObject::tr("settings_name_hotspot_where_customers_see"));
    m_wifiPasswordEdit = new QLineEdit();
    m_wifiPasswordEdit->setPlaceholderText(QObject::tr("settings_hotspot_wpa_password_printed_each"));
    form->addRow(QObject::tr("settings_customer_wifi"), m_wifiSsidEdit);
    m_wifiPassRow = maskedRow(m_wifiPasswordEdit);
    form->addRow(QObject::tr("settings_wifi_password"), m_wifiPassRow);
    m_wifiBtn = new QPushButton(Theme::icon("device-mobile"), QObject::tr("settings_use_current_wifi"));
    m_wifiBtn->setCursor(Qt::PointingHandCursor);
    connect(m_wifiBtn, &QPushButton::clicked, this, &StoreConfigWidget::useCurrentWifi);
    form->addRow("", m_wifiBtn);
    m_firewallBtn = new QPushButton(QObject::tr("settings_open_ports"));
    m_firewallBtn->setCursor(Qt::PointingHandCursor);
    m_firewallBtn->setToolTip(QObject::tr("settings_open_ports_hint").arg(MenuServer::DefaultPort).arg(ScannerServer::DefaultPort));
    connect(m_firewallBtn, &QPushButton::clicked, this, [this] { openPorts(); });
    form->addRow("", m_firewallBtn);
    m_tableMenuCheck = new QCheckBox(QObject::tr("settings_table_menu"));
    m_tableMenuCheck->setCursor(Qt::PointingHandCursor);
    m_tableMenuCheck->setToolTip(QObject::tr("settings_table_menu_hint"));
    m_menu3dCheck = new QCheckBox(QObject::tr("settings_3d_dishes_model_products"));
    m_menu3dCheck->setCursor(Qt::PointingHandCursor);
    m_gameTruthCheck = new QCheckBox(QObject::tr("settings_truth_dare"));
    m_gameTruthCheck->setCursor(Qt::PointingHandCursor);
    m_gameGuessCheck = new QCheckBox(QObject::tr("settings_guess_each_own_phone"));
    m_gameGuessCheck->setCursor(Qt::PointingHandCursor);
    m_menuDesignCombo = new QComboBox();
    m_menuDesignCombo->setCursor(Qt::PointingHandCursor);
    m_menuDesignCombo->setAccessibleName(QObject::tr("settings_customer_menu_design"));
    const QStringList designNames{QObject::tr("settings_classic_orange_white"), QObject::tr("settings_elegant_navy_gold"), QObject::tr("settings_hand_drawn_cream_blue"),
                                  QObject::tr("settings_dark_bar_charcoal_red"), QObject::tr("settings_orange_black")};
    for (int i = 0; i < StoreConfig::MenuDesigns.size(); ++i) m_menuDesignCombo->addItem(designNames[i], StoreConfig::MenuDesigns[i]);
    form->addRow(QObject::tr("settings_customer_menu"), m_tableMenuCheck);
    form->addRow(QObject::tr("settings_menu_design"), m_menuDesignCombo);
    form->addRow("", m_menu3dCheck);
    form->addRow(QObject::tr("settings_games"), m_gameTruthCheck);
    form->addRow("", m_gameGuessCheck);
    m_blindCutCheck = new QCheckBox(QObject::tr("settings_blind_cash_count"));
    m_blindCutCheck->setCursor(Qt::PointingHandCursor);
    m_blindCutCheck->setToolTip(QObject::tr("settings_cashier_enters_what_counted_without"));
    form->addRow(QObject::tr("settings_cash_count"), m_blindCutCheck);
    layout->addWidget(storeBox);

    m_menuBox = new QGroupBox(QObject::tr("settings_digital_menu"));
    auto *menuBoxLayout = new QVBoxLayout(m_menuBox);
    m_menuCheck = new QCheckBox(QObject::tr("settings_digital_menu_ask"));
    m_menuCheck->setCursor(Qt::PointingHandCursor);
    menuBoxLayout->addWidget(m_menuCheck);
    m_menuOptions = new QWidget(); // solo con la casilla marcada
    menuBoxLayout->addWidget(m_menuOptions);
    auto *menuLayout = new QVBoxLayout(m_menuOptions);
    menuLayout->setContentsMargins(0, 0, 0, 0);
    menuLayout->addWidget(Theme::help(QObject::tr("settings_digital_menu_brief"), QObject::tr("settings_digital_menu_hint")));
    m_menuCategories = new QListWidget(); // se llena en showEvent: las categorías cambian en Productos
    m_menuCategories->setAccessibleName(QObject::tr("settings_digital_menu_brief"));
    showAllRows(m_menuCategories);
    menuLayout->addWidget(m_menuCategories);
    m_menuQrBtn = new QPushButton(Theme::icon("device-mobile"), QObject::tr("settings_print_menu_qr"));
    connect(m_menuQrBtn, &QPushButton::clicked, this, &StoreConfigWidget::printMenuQr);
    menuLayout->addWidget(m_menuQrBtn, 0, Qt::AlignLeft);
    layout->addWidget(m_menuBox);

    m_barBox = new QGroupBox(QObject::tr("settings_bar_order"));
    auto *barLayout = new QVBoxLayout(m_barBox);
    barLayout->addWidget(Theme::help(QObject::tr("settings_bar_order_brief"), QObject::tr("settings_bar_order_hint")));
    m_prepCategories = new QListWidget();
    m_prepCategories->setAccessibleName(QObject::tr("settings_bar_order_brief"));
    showAllRows(m_prepCategories);
    barLayout->addWidget(m_prepCategories);
    layout->addWidget(m_barBox);

    // Lo que la tienda no usa no estorba en la barra: no sale para nadie. Mismo orden que StoreConfig::Sections.
    auto *sectionsBox = new QGroupBox(QObject::tr("settings_sections"));
    sectionsBox->setToolTip(QObject::tr("settings_applies_next_sign"));
    auto *sectionsLayout = new QVBoxLayout(sectionsBox);
    sectionsLayout->addWidget(new QLabel(QObject::tr("settings_uncheck_ones_business_not_use")));
    const QStringList sectionNames{QObject::tr("common_returns"), QObject::tr("common_cash_count"), QObject::tr("settings_statistics_restaurant"),
                                   QObject::tr("common_customers"), QObject::tr("common_promotions"), QObject::tr("common_logs"), QObject::tr("common_orders"),
                                   QObject::tr("suppliers_title")};
    for (int i = 0; i < StoreConfig::Sections.size(); ++i) {
        auto *check = new QCheckBox(sectionNames[i]);
        check->setCursor(Qt::PointingHandCursor);
        m_sectionChecks.insert(StoreConfig::Sections[i], check);
        sectionsLayout->addWidget(check);
    }
    layout->addWidget(sectionsBox);

    auto *logoBox = new QGroupBox(QObject::tr("settings_ticket_logo"));
    auto *logoRow = new QVBoxLayout(logoBox);
    m_logoPreview = new QLabel(QObject::tr("settings_no_logo"));
    m_logoPreview->setFixedSize(150, 150);
    m_logoPreview->setObjectName("imagePreview");
    m_logoPreview->setAlignment(Qt::AlignCenter);
    auto *chooseLogoBtn = new QPushButton(Theme::icon("photo"), QObject::tr("settings_choose_logo_shown_black_white"));
    m_logoPlaceCombo = new QComboBox();
    m_logoPlaceCombo->setCursor(Qt::PointingHandCursor);
    m_logoPlaceCombo->setAccessibleName(QObject::tr("settings_logo_position_ticket"));
    m_logoPlaceCombo->addItem(QObject::tr("settings_top_centered"), false);
    m_logoPlaceCombo->addItem(QObject::tr("settings_corner_next_name_smaller"), true);
    logoRow->addWidget(m_logoPreview);
    logoRow->addWidget(chooseLogoBtn);
    logoRow->addWidget(m_logoPlaceCombo);
    auto *watermarkCheck = new QCheckBox(QObject::tr("settings_logo_watermark")); // por computadora, como el tema
    watermarkCheck->setCursor(Qt::PointingHandCursor);
    watermarkCheck->setToolTip(QObject::tr("settings_logo_watermark_hint"));
    watermarkCheck->setChecked(QSettings().value("sales/watermark").toBool());
    connect(watermarkCheck, &QCheckBox::toggled, this, [](bool on) { QSettings().setValue("sales/watermark", on); });
    logoRow->addWidget(watermarkCheck);
    layout->addWidget(logoBox);
    connect(chooseLogoBtn, &QPushButton::clicked, this, &StoreConfigWidget::onChooseLogo);
    const auto addPreviewButton = [this, &layout] { // en Tienda y ticket, y en Impresora (por el ancho del papel)
        auto *btn = new QPushButton(Theme::icon("eye"), QObject::tr("settings_ticket_preview"));
        connect(btn, &QPushButton::clicked, this, &StoreConfigWidget::onPreviewTicket);
        layout->addWidget(btn, 0, Qt::AlignLeft);
    };
    addPreviewButton();

    layout->addStretch();
    // Apariencia, Impresora y Pagos usan los permisos de Tienda y ticket, de donde salieron: nadie gana ni pierde acceso.
    // Apariencia: de toda la app, por computadora, se ve al momento sin guardar.
    layout = addPage("palette", QObject::tr("settings_appearance"), Perm::CfgTiendaVer, Perm::CfgTienda);
    auto *lookBox = new QGroupBox(QObject::tr("settings_computer"));
    auto *lookForm = spaced(new QFormLayout(lookBox));
    auto *themeCombo = new QComboBox();
    themeCombo->setCursor(Qt::PointingHandCursor);
    for (const QString &name : Theme::names()) {
        QPixmap swatch(16, 16);
        swatch.fill(Theme::color("accent", name));
        themeCombo->addItem(QIcon(swatch), Theme::label(name), name);
    }
    themeCombo->setCurrentIndex(themeCombo->findData(Theme::current()));
    connect(themeCombo, &QComboBox::currentIndexChanged, this, [this, themeCombo] {
        Motion::fade(window());
        Theme::apply(themeCombo->currentData().toString());
    });
    auto *darkCheck = new ToggleSwitch(QObject::tr("settings_dark_mode"));
    darkCheck->setCursor(Qt::PointingHandCursor);
    darkCheck->setChecked(Theme::dark());
    connect(darkCheck, &QCheckBox::toggled, this, [this](bool on) {
        Motion::fade(window());
        Theme::setDark(on);
    });
    // Tema personalizado: un archivo .opostema que solo cambia colores (ver ThemeFile).
    auto *loadTheme = new QPushButton(QObject::tr("theme_load"));
    loadTheme->setToolTip(Theme::customName().isEmpty() ? QObject::tr("settings_opostema_file_changes_app_colors")
                                                        : QObject::tr("settings_custom_loaded").arg(Theme::customName()));
    connect(loadTheme, &QPushButton::clicked, this, [this, themeCombo, loadTheme] {
        const QString path = QFileDialog::getOpenFileName(this, QObject::tr("settings_load_theme"), QString(), QObject::tr("settings_openpos_theme_opostema"));
        if (path.isEmpty()) return;
        const QString error = Theme::loadCustom(path);
        if (!error.isEmpty()) return void(QMessageBox::warning(this, QObject::tr("settings_theme"), error));
        QPixmap swatch(16, 16);
        swatch.fill(Theme::color("accent", Theme::Custom));
        const int at = themeCombo->findData(QString(Theme::Custom));
        if (at < 0) themeCombo->addItem(QIcon(swatch), Theme::label(Theme::Custom), QString(Theme::Custom));
        else themeCombo->setItemIcon(at, QIcon(swatch));
        themeCombo->setCurrentIndex(themeCombo->findData(QString(Theme::Custom)));
        loadTheme->setToolTip(QObject::tr("settings_custom_loaded").arg(Theme::customName()));
    });
    auto *themeRow = new QHBoxLayout();
    themeRow->addWidget(themeCombo, 1);
    themeRow->addWidget(loadTheme);
    auto *darkBox = new SlideBox(darkCheck, lookForm->verticalSpacing());
    auto *themeColumn = new QVBoxLayout();
    themeColumn->setSpacing(0);
    themeColumn->addLayout(themeRow);
    themeColumn->addWidget(darkBox);
    lookForm->addRow(QObject::tr("settings_theme_label"), themeColumn);
    auto *designCombo = new QComboBox();
    designCombo->setCursor(Qt::PointingHandCursor);
    for (const QString &name : Theme::designs()) designCombo->addItem(Theme::designLabel(name), name);
    designCombo->setCurrentIndex(designCombo->findData(Theme::design()));
    // Glassmorfismo: siempre oscuro (el interruptor se esconde detrás del tema), y con la foto de fondo que se quiera.
    auto *photoBtn = new QPushButton(QObject::tr("settings_background_photo"));
    auto *photoMenu = new QMenu(photoBtn);
    connect(photoMenu->addAction(QObject::tr("settings_background_photo_choose")), &QAction::triggered, this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, QObject::tr("settings_background_photo_choose"), QString(), QObject::tr("settings_background_photo_filter"));
        if (!path.isEmpty() && !Theme::setGlassPhoto(path)) QMessageBox::warning(this, QObject::tr("settings_background_photo"), QObject::tr("settings_background_photo_error"));
    });
    QAction *noPhoto = photoMenu->addAction(QObject::tr("settings_background_photo_remove"));
    connect(noPhoto, &QAction::triggered, this, [] { Theme::setGlassPhoto(QString()); });
    connect(photoMenu, &QMenu::aboutToShow, this, [noPhoto] { noPhoto->setEnabled(Theme::hasGlassPhoto()); });
    photoBtn->setMenu(photoMenu);
    const auto glassOptions = [photoBtn, darkBox] {
        const bool glass = Theme::design() == "cristal";
        photoBtn->setVisible(glass);
        darkBox->setOpen(!glass);
    };
    connect(designCombo, &QComboBox::currentIndexChanged, this, [this, designCombo, glassOptions] {
        Motion::fade(window());
        Theme::setDesign(designCombo->currentData().toString());
        glassOptions();
    });
    auto *designRow = new QHBoxLayout();
    designRow->addWidget(designCombo, 1);
    designRow->addWidget(photoBtn);
    lookForm->addRow(QObject::tr("settings_design"), designRow);
    glassOptions(); // ya en su lugar: sin padre se abriría como ventana suelta
    auto *navCombo = new QComboBox();
    navCombo->setCursor(Qt::PointingHandCursor);
    navCombo->addItem(QObject::tr("settings_nav_top"), false);
    navCombo->addItem(QObject::tr("settings_nav_side"), true);
    navCombo->setCurrentIndex(QSettings().value("ui/navSide", false).toBool() ? 1 : 0);
    connect(navCombo, &QComboBox::currentIndexChanged, this, [this, navCombo] {
        QSettings().setValue("ui/navSide", navCombo->currentData().toBool()); // por computadora, como el tema
        Motion::fade(window());
        emit navMoved();
    });
    lookForm->addRow(QObject::tr("settings_nav"), navCombo);
    auto *motionCheck = new ToggleSwitch(QObject::tr("settings_animations"));
    motionCheck->setCursor(Qt::PointingHandCursor);
    motionCheck->setToolTip(QObject::tr("settings_animations_hint"));
    motionCheck->setChecked(Motion::enabled());
    connect(motionCheck, &QCheckBox::toggled, this, &Motion::setEnabled);
    lookForm->addRow("", motionCheck);
    layout->addWidget(lookBox);
    layout->addStretch();

    layout = addPage("printer", QObject::tr("common_printer"), Perm::CfgTiendaVer, Perm::CfgTienda);
    // Un cuadro por impresora: para qué es y cómo imprime. Por computadora, como el tema; se guarda al elegir.
    const auto note = [](const QString &text = QString()) {
        auto *label = new QLabel(text);
        label->setObjectName("hint");
        label->setWordWrap(true);
        return label;
    };
    // Ancho del rollo. Una impresora sin ancho propio empieza con el del ticket, y desde aquí cada una lleva el suyo.
    const auto paperRow = [this](const QString &key) {
        auto *row = new QWidget();
        auto *box = new QHBoxLayout(row);
        box->setContentsMargins(0, 0, 0, 0);
        auto *combo = new QComboBox();
        combo->setCursor(Qt::PointingHandCursor);
        combo->setAccessibleName(QObject::tr("common_paper_width"));
        combo->addItem(QObject::tr("settings_80_mm"), 80);
        combo->addItem(QObject::tr("settings_58_mm"), 58);
        combo->addItem(QObject::tr("common_other_more"));
        auto *spin = new QSpinBox();
        spin->setRange(TicketPrinter::MinPaper, TicketPrinter::MaxPaper);
        spin->setSuffix(QObject::tr("common_mm"));
        spin->setAccessibleName(QObject::tr("common_paper_width"));
        int saved = QSettings().value(key).toInt();
        if (saved <= 0) {
            saved = QSettings().value("ticket/paper", 80).toInt();
            QSettings().setValue(key, saved);
        }
        const int index = combo->findData(saved);
        spin->setValue(index < 0 ? saved : 80);
        combo->setCurrentIndex(index < 0 ? combo->count() - 1 : index);
        box->addWidget(combo, 1);
        box->addWidget(spin);
        spin->setVisible(index < 0); // ya con padre: suelto abriría su propia ventana
        const auto save = [key, combo, spin] {
            const bool other = !combo->currentData().isValid();
            spin->setVisible(other);
            QSettings().setValue(key, other ? spin->value() : combo->currentData().toInt());
        };
        connect(combo, &QComboBox::currentIndexChanged, this, save);
        connect(spin, &QSpinBox::valueChanged, this, save);
        return row;
    };
    m_printerCombo = new QComboBox();
    m_barPrinterCombo = new QComboBox();
    m_kitchenPrinterCombo = new QComboBox();
    m_labelPrinterCombo = new QComboBox();
    m_cardPrinterCombo = new QComboBox();
    QStringList savedPrinters;
    for (const auto &[combo, key] : {std::pair{m_printerCombo, "ticket/printer"}, {m_barPrinterCombo, "bar/printer"}, {m_kitchenPrinterCombo, "kitchen/printer"},
                                    {m_labelPrinterCombo, "print/etiqueta"}, {m_cardPrinterCombo, "print/tarjetas"}}) { // print/: la que PrintDialog trae puesta
        combo->setCursor(Qt::PointingHandCursor);
        const QString name = QSettings().value(key).toString();
        if (!name.isEmpty() && !savedPrinters.contains(name)) savedPrinters << name;
        connect(combo, &QComboBox::currentIndexChanged, this, [combo = combo, key = key] {
            const QString name = combo->currentData().toString();
            if (name.isEmpty()) QSettings().remove(key); // en print/, vacío sería "Guardar como PDF"
            else QSettings().setValue(key, name);
        });
    }
    fillPrinters(savedPrinters); // las elegidas, mientras se buscan (eventFilter)
    m_printerCombo->installEventFilter(this);

    auto *printerBox = new QGroupBox(QObject::tr("settings_receipt_printer_computer"));
    auto *printerForm = spaced(new QFormLayout(printerBox));
    auto *ticketHow = note(), *barHow = note();
    printerForm->addRow(note(QObject::tr("settings_ticket_printer_use")));
    printerForm->addRow(QObject::tr("common_printer_label"), m_printerCombo);
    printerForm->addRow(QObject::tr("common_paper_width"), paperRow("ticket/paper"));
    printerForm->addRow(ticketHow);
    auto *componentsCheck = new QCheckBox(QObject::tr("settings_ticket_components"));
    componentsCheck->setChecked(QSettings().value("ticket/components").toBool());
    connect(componentsCheck, &QCheckBox::toggled, this, [](bool on) { QSettings().setValue("ticket/components", on); });
    printerForm->addRow(componentsCheck);
    auto *thanksCheck = new QCheckBox(QObject::tr("settings_ticket_openpos"));
    thanksCheck->setChecked(QSettings().value("ticket/openpos").toBool());
    connect(thanksCheck, &QCheckBox::toggled, this, [](bool on) { QSettings().setValue("ticket/openpos", on); });
    printerForm->addRow(thanksCheck);
    auto *drawerCheck = new QCheckBox(QObject::tr("settings_open_cash_drawer_cash_payments"));
    drawerCheck->setChecked(QSettings().value("ticket/drawer").toBool());
    auto *movementsCheck = new QCheckBox(QObject::tr("settings_open_cash_drawer_movements"));
    movementsCheck->setChecked(QSettings().value("ticket/drawerMovements").toBool());
    auto *drawerBtn = new QPushButton(QObject::tr("settings_test_drawer"));
    auto *drawerHint = Theme::help(QObject::tr("settings_drawer_brief"), QObject::tr("settings_drawer_plugs_into_thermal_printer"));
    printerForm->addRow(drawerCheck);
    printerForm->addRow(movementsCheck);
    auto *pinCombo = new QComboBox();
    pinCombo->setCursor(Qt::PointingHandCursor);
    pinCombo->addItem(QObject::tr("settings_drawer_pin_both"), 0);
    for (int pin : {2, 5}) pinCombo->addItem(QObject::tr("settings_drawer_pin_number").arg(pin), pin);
    pinCombo->setCurrentIndex(qMax(0, pinCombo->findData(QSettings().value("ticket/drawerPin").toInt())));
    auto *detectBtn = new QPushButton(QObject::tr("settings_drawer_detect"));
    auto *pinRow = new QHBoxLayout();
    pinRow->addWidget(pinCombo, 1);
    pinRow->addWidget(detectBtn);
    printerForm->addRow(QObject::tr("settings_drawer_pin"), pinRow);
    printerForm->addRow(drawerHint);
    printerForm->addRow(drawerBtn);
    layout->addWidget(printerBox);
    // Sin impresora elegida no hay a dónde mandar la orden.
    const auto enableDrawer = [this, drawerCheck, movementsCheck, drawerBtn, pinCombo, detectBtn] {
        const bool chosen = !m_printerCombo->currentData().toString().isEmpty();
        for (QCheckBox *c : {drawerCheck, movementsCheck}) {
            c->setEnabled(chosen);
            if (!chosen) c->setChecked(false);
        }
        for (QWidget *w : std::initializer_list<QWidget *>{drawerBtn, pinCombo, detectBtn}) w->setEnabled(chosen);
    };
    connect(drawerCheck, &QCheckBox::toggled, this, [](bool on) { QSettings().setValue("ticket/drawer", on); });
    connect(movementsCheck, &QCheckBox::toggled, this, [](bool on) { QSettings().setValue("ticket/drawerMovements", on); });
    connect(m_printerCombo, &QComboBox::currentIndexChanged, this, enableDrawer);
    enableDrawer();
    connect(pinCombo, &QComboBox::currentIndexChanged, this, [pinCombo] { QSettings().setValue("ticket/drawerPin", pinCombo->currentData().toInt()); });
    // La impresora no avisa si el cajón abrió: se prueba un pin a la vez y contesta el usuario.
    connect(detectBtn, &QPushButton::clicked, this, [this, pinCombo] {
        const QString title = QObject::tr("common_cash_drawer");
        for (int pin : {2, 5}) {
            if (!TicketPrinter::openDrawer(pin)) {
                QMessageBox::warning(this, title, QObject::tr("settings_command_could_not_sent_printer"));
                return;
            }
            const auto answer = QMessageBox::question(this, title, QObject::tr("settings_drawer_opened"),
                                                      QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel);
            if (answer == QMessageBox::Yes) pinCombo->setCurrentIndex(pinCombo->findData(pin));
            if (answer != QMessageBox::No) return;
        }
        QMessageBox::warning(this, title, QObject::tr("settings_drawer_not_opened"));
    });
    connect(drawerBtn, &QPushButton::clicked, this, [this] {
        if (!TicketPrinter::openDrawer())
            QMessageBox::warning(this, QObject::tr("common_cash_drawer"), QObject::tr("settings_command_could_not_sent_printer"));
    });
    addPreviewButton();

    m_barPrinterBox = new QGroupBox(QObject::tr("settings_bar_printer")); // solo si algo se prepara (updateMenuRows)
    auto *barPrinterForm = spaced(new QFormLayout(m_barPrinterBox));
    auto *barPaper = paperRow("bar/paper");
    barPrinterForm->addRow(note(QObject::tr("settings_bar_printer_use")));
    barPrinterForm->addRow(QObject::tr("common_printer_label"), m_barPrinterCombo);
    barPrinterForm->addRow(QObject::tr("common_paper_width"), barPaper);
    barPrinterForm->addRow(barHow);
    layout->addWidget(m_barPrinterBox);
    const auto updateHow = [this, ticketHow, barHow, barPrinterForm, barPaper] {
        const bool ticket = !m_printerCombo->currentData().toString().isEmpty(), bar = !m_barPrinterCombo->currentData().toString().isEmpty();
        ticketHow->setText(ticket ? QObject::tr("settings_printer_direct") : QObject::tr("settings_printer_asks"));
        barHow->setText(bar ? QObject::tr("settings_printer_direct") : ticket ? QObject::tr("settings_printer_like_ticket") : QObject::tr("settings_printer_asks"));
        barPrinterForm->setRowVisible(barPaper, bar); // en la del ticket, el rollo es el del ticket
    };
    for (QComboBox *combo : {m_printerCombo, m_barPrinterCombo}) connect(combo, &QComboBox::currentIndexChanged, this, updateHow);
    updateHow();

    m_kitchenPrinterBox = new QGroupBox(QObject::tr("settings_kitchen_printer")); // solo en restaurante
    auto *kitchenForm = spaced(new QFormLayout(m_kitchenPrinterBox));
    kitchenForm->addRow(note(QObject::tr("settings_kitchen_printer_use")));
    kitchenForm->addRow(QObject::tr("common_printer_label"), m_kitchenPrinterCombo);
    kitchenForm->addRow(QObject::tr("common_paper_width"), paperRow("kitchen/paper"));
    kitchenForm->addRow(note(QObject::tr("settings_printer_direct")));
    layout->addWidget(m_kitchenPrinterBox);

    auto *otherBox = new QGroupBox(QObject::tr("settings_other_printing"));
    auto *otherForm = spaced(new QFormLayout(otherBox));
    otherForm->addRow(QObject::tr("settings_label_printer"), m_labelPrinterCombo);
    otherForm->addRow(QObject::tr("settings_card_printer"), m_cardPrinterCombo);
    otherForm->addRow(note(QObject::tr("settings_other_printing_use")));
    layout->addWidget(otherBox);

    layout->addStretch();
    layout = addPage("scale", QObject::tr("settings_scale_page"), Perm::CfgTiendaVer, Perm::CfgTienda);
    auto *scaleBox = new QGroupBox(QObject::tr("settings_scale"));
    auto *scaleForm = spaced(new QFormLayout(scaleBox));
    auto *scaleModelCombo = new QComboBox(), *scaleBaudCombo = new QComboBox();
    m_scalePortCombo = new QComboBox();
    scaleModelCombo->addItem(QObject::tr("settings_scale_none"), QString());
    for (const Scale::Model &m : Scale::models()) scaleModelCombo->addItem(m.name, m.key);
    scaleModelCombo->setCurrentIndex(qMax(0, scaleModelCombo->findData(QSettings().value("scale/model").toString())));
    for (int baud : {1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200}) scaleBaudCombo->addItem(QString::number(baud), baud);
    scaleBaudCombo->setCurrentIndex(scaleBaudCombo->findData(QSettings().value("scale/baud", 9600).toInt()));
    m_scalePermission = note();
    m_scaleGrantBtn = new QPushButton(QObject::tr("settings_scale_grant"));
    connect(m_scaleGrantBtn, &QPushButton::clicked, this, &StoreConfigWidget::grantScalePermission);
    auto *scaleTest = new QPushButton(QObject::tr("settings_scale_test"));
    scaleForm->addRow(note(QObject::tr("settings_scale_use")));
    scaleForm->addRow(QObject::tr("settings_scale_model"), scaleModelCombo);
    scaleForm->addRow(QObject::tr("settings_scale_port"), m_scalePortCombo);
    scaleForm->addRow(QObject::tr("settings_scale_speed"), scaleBaudCombo);
    scaleForm->addRow(Theme::help(QObject::tr("settings_scale_brief"), QObject::tr("settings_scale_help")));
    scaleForm->addRow(m_scalePermission);
    scaleForm->addRow(m_scaleGrantBtn);
    scaleForm->addRow(scaleTest);
    layout->addWidget(scaleBox);
    fillScalePorts(); // ya en su cuadro: sin padre, mostrar el aviso lo abriría como ventana
    m_scalePortCombo->installEventFilter(this);
    const auto enableScale = [this, scaleModelCombo, scaleBaudCombo, scaleTest] {
        const bool chosen = !scaleModelCombo->currentData().toString().isEmpty();
        m_scalePortCombo->setEnabled(chosen);
        scaleBaudCombo->setEnabled(chosen);
        scaleTest->setEnabled(Scale::configured());
    };
    for (const auto &[combo, key] : {std::pair{scaleModelCombo, "scale/model"}, {m_scalePortCombo, "scale/port"}, {scaleBaudCombo, "scale/baud"}}) {
        combo->setCursor(Qt::PointingHandCursor);
        connect(combo, &QComboBox::currentIndexChanged, this, [combo = combo, key = key, enableScale] {
            QSettings().setValue(key, combo->currentData());
            enableScale();
        });
    }
    enableScale();
    connect(scaleTest, &QPushButton::clicked, this, [this] {
        QDialog dlg(this);
        dlg.setWindowTitle(QObject::tr("settings_scale_test"));
        dlg.setMinimumWidth(420);
        auto *box = new QVBoxLayout(&dlg);
        auto *weight = new QLabel("…");
        weight->setObjectName("pageTitle");
        weight->setAlignment(Qt::AlignCenter);
        weight->setWordWrap(true);
        auto *close = new QPushButton(QObject::tr("sell_close"));
        connect(close, &QPushButton::clicked, &dlg, &QDialog::accept);
        box->addWidget(weight);
        box->addWidget(close, 0, Qt::AlignRight);
        connect(new Scale(&dlg), &Scale::reading, weight, [weight](double, const QString &status) { weight->setText(status); });
        dlg.exec();
    });

    layout->addStretch();
    layout = addPage("cash-register", QObject::tr("settings_payments_page"), Perm::CfgTiendaVer, Perm::CfgTienda);
    auto *copyBox = new QGroupBox(QObject::tr("settings_payment_slips"));
    auto *copyLayout = new QVBoxLayout(copyBox);
    m_paymentCopyCheck = new QCheckBox(QObject::tr("settings_print_business_copy_paid_card"));
    m_paymentCopyCheck->setCursor(Qt::PointingHandCursor);
    copyLayout->addWidget(m_paymentCopyCheck);
    auto *copyHint = Theme::help(QObject::tr("settings_copy_brief"), QObject::tr("settings_prints_after_customer_receipt_short"));
    copyLayout->addWidget(copyHint);
    layout->addWidget(copyBox);
    auto *pointBox = new QGroupBox(QObject::tr("point_settings"));
    auto *pointForm = spaced(new QFormLayout(pointBox));
    m_pointTokenEdit = new QLineEdit(PointDialog::token());
    m_pointTokenEdit->setPlaceholderText(QObject::tr("point_token_hint"));
    m_pointCombo = new QComboBox();
    m_pointCombo->setCursor(Qt::PointingHandCursor);
    m_pointCombo->addItem(QObject::tr("point_none"), QString());
    if (const QString id = PointDialog::terminal(); !id.isEmpty()) {
        m_pointCombo->addItem(id, id);
        m_pointCombo->setCurrentIndex(1);
    }
    auto *findPointBtn = new QPushButton(QObject::tr("point_find"));
    findPointBtn->setCursor(Qt::PointingHandCursor);
    pointForm->addRow(QObject::tr("point_token"), maskedRow(m_pointTokenEdit));
    pointForm->addRow(findPointBtn);
    pointForm->addRow(QObject::tr("point_terminal_label"), m_pointCombo);
    pointForm->addRow(Theme::help(QObject::tr("point_brief"), QObject::tr("point_help")));
    layout->addWidget(pointBox);
    connect(findPointBtn, &QPushButton::clicked, this, &StoreConfigWidget::findPointTerminals);
    connect(m_pointCombo, &QComboBox::activated, this, &StoreConfigWidget::choosePointTerminal);
    // Cobro por transferencia: lo que esté puesto se muestra al cobrar; el cliente teclea el monto en su app.
    auto *transferBox = new QGroupBox(QObject::tr("settings_payments"));
    auto *transferForm = spaced(new QFormLayout(transferBox));
    m_transferInfoEdit = new QLineEdit();
    m_transferInfoEdit->setPlaceholderText(QObject::tr("settings_clabe_hint"));
    transferForm->addRow(QObject::tr("common_clabe_interbank_account"), m_transferInfoEdit);
    m_transferHolderEdit = new QLineEdit();
    m_transferHolderEdit->setPlaceholderText(QObject::tr("settings_e_g_juan_p_rez"));
    transferForm->addRow(QObject::tr("common_account_holder"), m_transferHolderEdit);
    m_transferBankEdit = new QLineEdit();
    m_transferBankEdit->setPlaceholderText(QObject::tr("settings_e_g_bbva"));
    transferForm->addRow(QObject::tr("common_bank"), m_transferBankEdit);
    m_codiPreview = new QLabel();
    m_codiPreview->setFixedSize(150, 150);
    m_codiPreview->setObjectName("imagePreview");
    m_codiPreview->setAlignment(Qt::AlignCenter);
    auto *chooseCodiBtn = new QPushButton(Theme::icon("photo"), QObject::tr("settings_choose_image"));
    auto *removeCodiBtn = new QPushButton(Theme::icon("trash"), QObject::tr("common_remove"));
    auto *codiButtons = new QHBoxLayout();
    codiButtons->addWidget(chooseCodiBtn);
    codiButtons->addWidget(removeCodiBtn);
    codiButtons->addStretch();
    auto *codiCol = new QVBoxLayout();
    codiCol->addWidget(m_codiPreview);
    codiCol->addLayout(codiButtons);
    auto *codiHint = Theme::help(QObject::tr("settings_codi_brief"), QObject::tr("settings_choose_screenshot_static_codi_qr"));
    codiCol->addWidget(codiHint);
    transferForm->addRow(QObject::tr("settings_codi_qr"), codiCol);
    layout->addWidget(transferBox);
    connect(chooseCodiBtn, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, QObject::tr("common_codi_qr"), QString(), QObject::tr("common_images_png_jpg_jpeg_bmp"));
        if (path.isEmpty()) return;
        QFile file(path);
        const QImage img = file.size() <= 10 * 1024 * 1024 ? QImage(path) : QImage();
        if (img.isNull())
            return void(QMessageBox::warning(this, QObject::tr("common_codi_qr"), QObject::tr("settings_could_not_open_image_10mb")));
        const QString payload = BarcodeGenerator::readQrCode(img);
        if (payload.isEmpty())
            return void(QMessageBox::warning(this, QObject::tr("common_codi_qr"), QObject::tr("settings_no_qr_code_found_image")));
        setCodiPayload(payload);
        m_autoSave->start();
    });
    connect(removeCodiBtn, &QPushButton::clicked, this, [this] { setCodiPayload({}); m_autoSave->start(); });

    layout->addStretch();
    layout = addPage("photo", QObject::tr("display_title"), Perm::CfgTiendaVer, Perm::CfgTienda);
    addDisplayOptions(layout);
    layout->addStretch();
    layout = addPage("receipt-refund", QObject::tr("settings_returns"), Perm::CfgDevolucionesVer, Perm::CfgDevoluciones);
    sections->item(sections->count() - 1)->setHidden(!me.has(Perm::CfgDevolucionesVer) || StoreConfigRepository::load().restaurant); // en restaurante no hay devoluciones
    auto *returnsBox = new QGroupBox(QObject::tr("settings_returns"));
    auto *returnsForm = spaced(new QFormLayout(returnsBox));
    auto *defectLabel = new QLabel(QObject::tr("settings_product_defects_calendar_days_sale")
                                       .arg(StoreConfig::DefectReturnDays));
    defectLabel->setWordWrap(true);
    returnsForm->addRow(defectLabel);
    m_returnDaysSpin = new QSpinBox();
    m_returnDaysSpin->setRange(0, 365);
    m_returnDaysSpin->setCursor(Qt::PointingHandCursor);
    m_returnDaysSpin->setAccessibleName(QObject::tr("settings_return_policy_days"));
    returnsForm->addRow(QObject::tr("settings_days"), m_returnDaysSpin);
    auto *returnsHint = Theme::help(QObject::tr("settings_returns_brief"), QObject::tr("settings_calendar_days_during_store_accepts"));
    returnsForm->addRow(returnsHint);
    layout->addWidget(returnsBox);
    auto *warrantyBox = new QGroupBox(QObject::tr("settings_warranties"));
    auto *warrantyLayout = new QVBoxLayout(warrantyBox);
    auto *warrantyHint = Theme::help(QObject::tr("settings_warranty_brief").arg(Product::MinWarrantyDays),
                                     QObject::tr("settings_warranty_turned_each_product_products").arg(Product::MinWarrantyDays));
    warrantyLayout->addWidget(warrantyHint);
    layout->addWidget(warrantyBox);
    layout->addStretch();
    layout = addPage("language", QObject::tr("common_language"), Perm::CfgIdiomaVer, Perm::CfgIdioma);

    // Idioma de la app: por computadora, como el tema. main.cpp lo carga al arrancar.
    auto *languageBox = new QGroupBox(QObject::tr("settings_language_computer"));
    auto *languageForm = spaced(new QFormLayout(languageBox));
    auto *languageCombo = new QComboBox();
    languageCombo->setCursor(Qt::PointingHandCursor);
    languageCombo->setAccessibleName(QObject::tr("common_language"));
    // Cada idioma con su propio nombre, para encontrarlo aunque la app esté en otro.
    for (const auto &[code, name] : {std::pair{"es", "Español"}, std::pair{"en", "English"}, std::pair{"pt", "Português"},
                                     std::pair{"fr", "Français"}, std::pair{"zh_CN", "中文（简体）"}})
        languageCombo->addItem(QString::fromUtf8(name), QString(code));
    languageCombo->setCurrentIndex(qMax(0, languageCombo->findData(QSettings().value("ui/language", "es").toString())));
    connect(languageCombo, &QComboBox::currentIndexChanged, this, [this, languageCombo] {
        QSettings().setValue("ui/language", languageCombo->currentData().toString());
        QMessageBox::information(this, QObject::tr("common_language"), QObject::tr("settings_takes_effect_next_time_openpos"));
    });
    languageForm->addRow(QObject::tr("settings_language"), languageCombo);
    languageForm->addRow(Theme::help(QObject::tr("settings_language_brief"), QObject::tr("settings_changes_text_screens_ticket_what")));
    layout->addWidget(languageBox);
    layout->addStretch();
    layout = addPage("send", QObject::tr("settings_telegram"), Perm::CfgTelegramVer, Perm::CfgTelegram);

    // --- Telegram ---
    auto *telegramBox = new QGroupBox(QObject::tr("settings_telegram_notifications"));
    auto *telegramLayout = spaced(new QFormLayout(telegramBox));
    m_telegramEnabledCheck = new QCheckBox(QObject::tr("settings_enable_telegram_notifications"));
    m_telegramEnabledCheck->setCursor(Qt::PointingHandCursor);
    m_telegramTokenEdit = new QLineEdit();
    m_telegramTokenEdit->setPlaceholderText(QObject::tr("settings_bot_token_botfather_stored_computer"));
    m_telegramChatIdEdit = new QLineEdit();
    m_telegramChatIdEdit->setPlaceholderText(QObject::tr("settings_chat_id_administrator_group"));
    auto *testBtn = new QPushButton(Theme::icon("send"), QObject::tr("settings_send_test_message"));

    telegramLayout->addRow(m_telegramEnabledCheck);
    telegramLayout->addRow(QObject::tr("settings_bot_token"), maskedRow(m_telegramTokenEdit));
    telegramLayout->addRow(QObject::tr("settings_chat_id"), m_telegramChatIdEdit);
    telegramLayout->addRow(testBtn);
    auto *groupHint = new QLabel(QObject::tr("settings_notify_group_add_bot_group"));
    groupHint->setWordWrap(true);
    groupHint->setObjectName("hint");
    telegramLayout->addRow(groupHint);
    layout->addWidget(telegramBox);

    auto *eventsBox = new QGroupBox(QObject::tr("settings_what_notify"));
    auto *eventsLayout = new QVBoxLayout(eventsBox);
    m_notifyReturnsCheck = new QCheckBox(QObject::tr("common_returns"));
    m_notifyReturnsCheck->setCursor(Qt::PointingHandCursor);
    m_notifyReturnsCheck->setToolTip(QObject::tr("settings_unchecked_returns_kept_log"));
    if (StoreConfigRepository::load().restaurant) m_notifyReturnsCheck->hide(); // en restaurante no hay devoluciones
    eventsLayout->addWidget(m_notifyReturnsCheck);
    // Mismo orden que StoreConfig::TelegramEvents.
    const QStringList eventNames{QObject::tr("common_cash_count"), QObject::tr("cut_opening"), QObject::tr("settings_cash_cash_out"),
                                 QObject::tr("settings_actions_authorized_supervisor"), QObject::tr("settings_products_reach_minimum"),
                                 QObject::tr("settings_every_sale"), QObject::tr("settings_new_orders_quotes"),
                                 QObject::tr("settings_tickets_canceled_without_payment"), QObject::tr("settings_reprinted_receipts"),
                                 QObject::tr("settings_admin_sign_in")};
    for (int i = 0; i < StoreConfig::TelegramEvents.size(); ++i) {
        auto *check = new QCheckBox(eventNames[i]);
        check->setCursor(Qt::PointingHandCursor);
        m_telegramChecks.insert(StoreConfig::TelegramEvents[i], check);
        eventsLayout->addWidget(check);
    }
    layout->addWidget(eventsBox);
    connect(testBtn, &QPushButton::clicked, this, &StoreConfigWidget::onTestTelegram);

    layout->addStretch();
    layout = addPage("device-mobile", QObject::tr("settings_phone_scanner"), Perm::CfgEscanerVer, Perm::CfgEscanerVer); // solo se consulta

    // --- Escáner de teléfono: datos para la app OpenPOS. El código va oculto hasta pedir verlo. ---
    auto *scannerBox = new QGroupBox(QObject::tr("settings_phone_scanner_openpos_app"));
    auto *scannerLayout = spaced(new QFormLayout(scannerBox));
    auto *ipLabel = new QLabel(ScannerServer::localIp());
    auto *portLabel = new QLabel(QString::number(ScannerServer::DefaultPort));
    for (QLabel *l : {ipLabel, portLabel}) l->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto *keyEdit = new QLineEdit(ScannerServer::pairingKey());
    keyEdit->setReadOnly(true);
    scannerLayout->addRow(QObject::tr("settings_local_ip"), ipLabel);
    scannerLayout->addRow(QObject::tr("common_port"), portLabel);
    scannerLayout->addRow(QObject::tr("settings_code"), maskedRow(keyEdit));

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
    scannerLayout->addRow(QObject::tr("settings_fingerprint"), fpLabel);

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
    qrLabel->setAccessibleName(QObject::tr("settings_qr_code_set_up_phone"));
    qrLabel->setVisible(false);
    auto *qrBtn = new QPushButton(QObject::tr("settings_show_qr_code"));
    qrBtn->setCheckable(true);
    qrBtn->setCursor(Qt::PointingHandCursor);
    qrBtn->setEnabled(!fp.isEmpty());
    connect(qrBtn, &QPushButton::toggled, qrLabel, [qrLabel, qrBtn](bool shown) {
        qrLabel->setVisible(shown);
        qrBtn->setText(shown ? QObject::tr("settings_hide_qr_code") : QObject::tr("settings_show_qr_code"));
    });
    scannerLayout->addRow(qrBtn);
    scannerLayout->addRow(qrLabel);
    auto *hint = new QLabel(QObject::tr("settings_phone_app_settings_scan_pos"));
    hint->setWordWrap(true);
    hint->setObjectName("hint");
    scannerLayout->addRow(hint);
    layout->addWidget(scannerBox);
    layout->addStretch();

    if (StoreConfigRepository::load().restaurant) { // al cambiar de modo la ventana se rehace (MainWindow::applyMode)
        layout = addPage("users", QObject::tr("common_game_characters"), Perm::CfgJuegosVer, Perm::CfgJuegos);
        layout->addWidget(new CharactersWidget(), 1);
        layout = addPage("file-text", QObject::tr("settings_truth_dare"), Perm::CfgJuegosVer, Perm::CfgJuegos);
        layout->addWidget(new PromptsWidget(), 1);
    }

    // Sistema: por computadora, como la impresora.
    layout = addPage("settings", QObject::tr("settings_system"), Perm::CfgTiendaVer, Perm::CfgTienda);
    auto *systemBox = new QGroupBox(QObject::tr("settings_computer"));
    auto *systemLayout = new QVBoxLayout(systemBox);
    auto *autostartCheck = new QCheckBox(QObject::tr("settings_open_openpos_computer_starts"));
    autostartCheck->setChecked(Launcher::autostart());
    auto *autostartHint = new QLabel(QObject::tr("settings_opens_sign_computer_asks_usual"));
    autostartHint->setWordWrap(true);
    autostartHint->setObjectName("hint");
#ifdef Q_OS_WIN
    const QString shortcutText = QObject::tr("settings_create_desktop_shortcut");
#else
    const QString shortcutText = QObject::tr("settings_add_applications_menu_desktop");
#endif
    auto *shortcutBtn = new QPushButton(Theme::icon("plus"), shortcutText);
    systemLayout->addWidget(autostartCheck);
    systemLayout->addWidget(autostartHint);
    systemLayout->addWidget(shortcutBtn, 0, Qt::AlignLeft);
    layout->addWidget(systemBox);

    auto *backupBox = new QGroupBox(QObject::tr("settings_backups"));
    auto *backupLayout = new QVBoxLayout(backupBox);
    auto *backupPath = new QLabel();
    backupPath->setWordWrap(true);
    backupPath->setTextFormat(Qt::PlainText);
    backupPath->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto *backupHint = Theme::help(QObject::tr("settings_backup_brief"), QObject::tr("settings_backup_hint"));
    auto *backupChoose = new QPushButton(QObject::tr("settings_backup_choose"));
    auto *backupDefault = new QPushButton(QObject::tr("settings_backup_default"));
    auto *backupButtons = new QHBoxLayout();
    backupButtons->addWidget(backupChoose);
    backupButtons->addWidget(backupDefault);
    backupButtons->addStretch();
    auto *backupEvery = new QComboBox();
    backupEvery->setCursor(Qt::PointingHandCursor);
    backupEvery->addItem(QObject::tr("settings_backup_daily"), "day");
    backupEvery->addItem(QObject::tr("settings_backup_weekly"), "week");
    backupEvery->addItem(QObject::tr("settings_backup_monthly"), "month");
    backupEvery->setCurrentIndex(backupEvery->findData(DatabaseManager::backupEvery()));
    connect(backupEvery, &QComboBox::currentIndexChanged, this, [backupEvery] { QSettings().setValue("backup/every", backupEvery->currentData()); });
    auto *backupForm = spaced(new QFormLayout());
    backupForm->addRow(QObject::tr("settings_backup_every"), backupEvery);
    backupLayout->addLayout(backupForm);
    backupLayout->addWidget(backupPath);
    backupLayout->addLayout(backupButtons);
    backupLayout->addWidget(backupHint);
    layout->addWidget(backupBox);
    if (me.isAdmin()) addStoreData(layout); // lleva todos los datos, también los usuarios: no basta el permiso de la página
    layout->addStretch();
    const auto showBackupDir = [backupPath, backupDefault] {
        backupPath->setText(QObject::tr("settings_backup_folder") + " " + QDir::toNativeSeparators(DatabaseManager::cutBackupDir()));
        backupDefault->setEnabled(QSettings().contains("backup/dir"));
    };
    showBackupDir();
    connect(backupChoose, &QPushButton::clicked, this, [this, showBackupDir] {
        const QString dir = QFileDialog::getExistingDirectory(this, QObject::tr("settings_backup_choose"), QSettings().value("backup/dir").toString());
        if (dir.isEmpty()) return;
        QSettings().setValue("backup/dir", dir);
        showBackupDir();
    });
    connect(backupDefault, &QPushButton::clicked, this, [showBackupDir] {
        QSettings().remove("backup/dir");
        showBackupDir();
    });
    connect(autostartCheck, &QCheckBox::clicked, this, [this, autostartCheck](bool on) {
        if (Launcher::setAutostart(on, Launcher::program())) return;
        autostartCheck->setChecked(!on);
        QMessageBox::warning(this, QObject::tr("settings_system"), QObject::tr("settings_could_not_change_automatic_startup"));
    });
    connect(shortcutBtn, &QPushButton::clicked, this, [this] {
        if (Launcher::createShortcut(Launcher::program()))
            QMessageBox::information(this, QObject::tr("settings_system"), QObject::tr("settings_done_can_now_open_openpos"));
        else QMessageBox::warning(this, QObject::tr("settings_system"), QObject::tr("settings_could_not_create_shortcut"));
    });

    layout = addPage("refresh", QObject::tr("settings_update"), Perm::CfgActualizar, Perm::CfgActualizar);
    auto *updateBox = new QGroupBox(QObject::tr("common_update_openpos"));
    auto *updateLayout = new QVBoxLayout(updateBox);
    const bool supported = !Updater::assetSuffix().isEmpty();
    QString updateText = QObject::tr("settings_installed_version").arg(OPENPOS_VERSION) + "\n";
    if (!supported) updateText += QObject::tr("settings_no_ready_made_version_published");
    else updateText += QObject::tr("settings_downloads_latest_version_published_github");
#ifdef Q_OS_LINUX
    if (supported) updateText += "\n" + QObject::tr("settings_installs").arg(Updater::appImagePath());
#endif
    auto *updateHint = new QLabel(updateText);
    updateHint->setWordWrap(true);
    updateHint->setObjectName("hint");
    auto *updateBtn = new QPushButton(Theme::icon("refresh"), QObject::tr("settings_check_apply_update"));
    updateBtn->setEnabled(supported);
    auto *updateLog = new QPlainTextEdit();
    updateLog->setReadOnly(true);
    updateLog->setMinimumHeight(260);
    updateLog->setAccessibleName(QObject::tr("settings_update_progress"));
    updateLog->setStyleSheet("font-family: monospace;");
    auto *autoCheck = new QCheckBox(QObject::tr("settings_auto_update"));
    autoCheck->setChecked(Updater::automatic());
    autoCheck->setEnabled(Updater::canUpdateItself()); // compilado no se reemplaza solo
    connect(autoCheck, &QCheckBox::toggled, this, [](bool on) { Updater::setAutomatic(on); });
    auto *autoHint = new QLabel(QObject::tr("settings_auto_update_hint"));
    autoHint->setWordWrap(true);
    autoHint->setObjectName("hint");
    updateLayout->addWidget(autoCheck);
    updateLayout->addWidget(autoHint);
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
        QMessageBox::warning(this, QObject::tr("settings_update"), error);
    });
    connect(updater, &Updater::ready, this, [this, updateBtn](const QString &program, const QStringList &args) {
        updateBtn->setEnabled(true);
#ifdef Q_OS_WIN
        const QString question = QObject::tr("settings_new_version_downloaded_close_openpos");
#else
        const QString question = QObject::tr("settings_done_restart_openpos_now_use");
#endif
        if (QMessageBox::question(this, QObject::tr("settings_update"), question) != QMessageBox::Yes) return;
        if (QProcess::startDetached(program, args)) qApp->exit(Launcher::Restarting); // no quit(): ya confirmó, y MainWindow volvería a preguntar
        else QMessageBox::warning(this, QObject::tr("settings_update"), QObject::tr("settings_could_not_open_new_version"));
    });

    layout = addPage("help-circle", QObject::tr("settings_help"), 0, 0); // sin permiso propio: la ven todos
    auto *helpBox = new QGroupBox(QObject::tr("settings_guide"));
    auto *helpLayout = new QVBoxLayout(helpBox);
    auto *helpHint = new QLabel(QObject::tr("settings_guide_hint"));
    helpHint->setWordWrap(true);
    helpHint->setObjectName("hint");
    auto *guideBtn = new QPushButton(Theme::icon("file-text"), QObject::tr("settings_guide_open"));
    guideBtn->setCursor(Qt::PointingHandCursor);
    helpLayout->addWidget(helpHint);
    helpLayout->addWidget(guideBtn, 0, Qt::AlignLeft);
    layout->addWidget(helpBox);
    auto *errorBox = new QGroupBox(QObject::tr("settings_error_log"));
    auto *errorLayout = new QVBoxLayout(errorBox);
    auto *errorHint = new QLabel(QObject::tr("settings_error_log_hint"));
    errorHint->setWordWrap(true);
    errorHint->setObjectName("hint");
    auto *errorBtn = new QPushButton(Theme::icon("file-text"), QObject::tr("settings_error_log_save"));
    errorBtn->setCursor(Qt::PointingHandCursor);
    errorLayout->addWidget(errorHint);
    errorLayout->addWidget(errorBtn, 0, Qt::AlignLeft);
    layout->addWidget(errorBox);
    connect(errorBtn, &QPushButton::clicked, this, [this] {
        // .txt: se abre y se manda desde cualquier lado.
        const QString name = "/OpenPOS-errores-" + QDateTime::currentDateTime().toString("yyyy-MM-dd-HHmmss") + ".txt";
        const QString path = QFileDialog::getSaveFileName(this, QObject::tr("settings_error_log_save"),
                                                          QStandardPaths::writableLocation(QStandardPaths::DesktopLocation) + name, "TXT (*.txt)");
        if (path.isEmpty()) return;
        QFile log(ErrorLog::path()), copy(path);
        if (!log.open(QIODevice::ReadOnly) || !copy.open(QIODevice::WriteOnly) || copy.write(log.readAll()) < 0 || !copy.flush())
            return void(QMessageBox::warning(this, QObject::tr("settings_error_log"),
                                             QObject::tr("update_could_not_write").arg(QDir::toNativeSeparators(path), copy.errorString())));
        QMessageBox::information(this, QObject::tr("settings_error_log"), QObject::tr("settings_error_log_saved").arg(QDir::toNativeSeparators(path)));
    });
    layout->addStretch();
    connect(guideBtn, &QPushButton::clicked, this, [this] {
        // Solo hay en español y en inglés. El lector de PDF no ve los recursos: se copia afuera.
        const QString language = QSettings().value("ui/language", "es").toString() == "es" ? "es" : "en";
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
        const QString path = QString("%1/OpenPOS-%2-%3.pdf").arg(dir, OPENPOS_VERSION, language);
        QDir().mkpath(dir);
        QFile::remove(path); // por si quedó a medias; si está abierto en Windows no se borra y se usa ese
        QFile::copy(":/instructivo/" + language + ".pdf", path);
        QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner); // de un recurso sale de solo lectura
        if (!QFile::exists(path) || !QDesktopServices::openUrl(QUrl::fromLocalFile(path)))
            QMessageBox::warning(this, QObject::tr("settings_guide"), QObject::tr("settings_guide_not_opened"));
    });

    layout = addPage("exclamation-circle", QObject::tr("settings_about"), 0, 0); // sin permiso propio, como Ayuda: la ven todos
    layout->addWidget(new AboutWidget(), 1);

    for (int i = 0; i < sections->count(); ++i)
        if (!sections->item(i)->isHidden()) { sections->setCurrentRow(i); break; } // la primera que puede ver

    // Fuera de las secciones: estado del autoguardado.
    m_saveStatus = new QLabel(QObject::tr("common_changes_saved_automatically"));
    auto *saveRow = new QHBoxLayout();
    saveRow->addStretch();
    saveRow->addWidget(m_saveStatus);
    outer->addLayout(saveRow);

    // Cargar valores actuales
    StoreConfig cfg = StoreConfigRepository::load();
    m_nameEdit->setText(cfg.storeName);
    m_taxIdEdit->setText(cfg.taxId);
    m_addressEdit->setText(cfg.address);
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
    m_tableMenuCheck->setChecked(cfg.tableMenu);
    m_menu3dCheck->setChecked(cfg.menu3d);
    m_menuDesignCombo->setCurrentIndex(qMax(0, m_menuDesignCombo->findData(cfg.menuDesign)));
    m_gameTruthCheck->setChecked(cfg.gameTruth);
    m_gameGuessCheck->setChecked(cfg.gameGuess);
    m_blindCutCheck->setChecked(cfg.blindCut);
    m_paymentCopyCheck->setChecked(cfg.paymentCopy);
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
    for (QLineEdit *e : {m_nameEdit, m_taxIdEdit, m_addressEdit, m_contactEdit, m_wifiSsidEdit, m_wifiPasswordEdit, m_transferInfoEdit, m_transferHolderEdit, m_transferBankEdit, m_telegramTokenEdit, m_telegramChatIdEdit})
        connect(e, &QLineEdit::textEdited, this, schedule);
    connect(m_ticketDescEdit, &QTextEdit::textChanged, this, schedule);
    for (QCheckBox *c : {m_tableMenuCheck, m_menu3dCheck, m_gameTruthCheck, m_gameGuessCheck, m_blindCutCheck, m_paymentCopyCheck, m_telegramEnabledCheck, m_notifyReturnsCheck})
        connect(c, &QCheckBox::toggled, this, schedule);
    for (QCheckBox *c : m_sectionChecks) connect(c, &QCheckBox::toggled, this, schedule);
    for (QCheckBox *c : m_telegramChecks) connect(c, &QCheckBox::toggled, this, schedule);
    connect(m_returnDaysSpin, &QSpinBox::valueChanged, this, schedule);
    connect(m_typeCombo, &QComboBox::currentIndexChanged, this, [this, schedule] {
        m_autoSave->stop(); // que un guardado pendiente no aplique el cambio mientras se pregunta
        if (!m_typeCombo->currentData().toBool() && !confirmLeaveTables()) {
            const QSignalBlocker block(m_typeCombo);
            m_typeCombo->setCurrentIndex(m_typeCombo->findData(true));
        }
        schedule();
    });
    for (QComboBox *c : {m_menuDesignCombo, m_logoPlaceCombo})
        connect(c, &QComboBox::currentIndexChanged, this, schedule);

    // Encendido = con alguna categoría marcada: la casilla las marca o las quita todas, y recuerda las que había.
    connect(m_menuCheck, &QCheckBox::toggled, this, [this, schedule](bool on) {
        const QSignalBlocker block(m_menuCategories);
        if (!on) m_menuBefore = checkedNames(m_menuCategories);
        for (int i = 0; i < m_menuCategories->count(); ++i) {
            QListWidgetItem *item = m_menuCategories->item(i);
            item->setCheckState(on && (m_menuBefore.isEmpty() || m_menuBefore.contains(item->text())) ? Qt::Checked : Qt::Unchecked);
        }
        updateMenuRows();
        schedule();
    });
    for (QListWidget *list : {m_menuCategories, m_prepCategories})
        connect(list, &QListWidget::itemChanged, this, [this, schedule] { updateMenuRows(); schedule(); });
    connect(m_typeCombo, &QComboBox::currentIndexChanged, this, &StoreConfigWidget::updateMenuRows);
    connect(m_tableMenuCheck, &QCheckBox::toggled, this, &StoreConfigWidget::updateMenuRows);
    updateMenuRows();
}

// Exportar, importar y eliminar la tienda (todo lo que hay en la base de esta computadora), y traer productos de otro programa.
void StoreConfigWidget::addStoreData(QVBoxLayout *layout) {
    auto *box = new QGroupBox(QObject::tr("store_data"));
    auto *boxLayout = new QVBoxLayout(box);
    auto *exportBtn = new QPushButton(Theme::icon("file-text"), QObject::tr("store_export"));
    auto *importBtn = new QPushButton(Theme::icon("refresh"), QObject::tr("store_import"));
    auto *migrateBtn = new QPushButton(Theme::icon("package"), QObject::tr("migrate_title"));
    auto *deleteBtn = new QPushButton(Theme::icon("trash"), QObject::tr("store_delete"));
    for (QPushButton *b : {importBtn, deleteBtn}) b->setEnabled(!DatabaseManager::instance().isCentral()); // es de todas las cajas
    auto *buttons = new QHBoxLayout();
    for (QPushButton *b : {exportBtn, importBtn, migrateBtn, deleteBtn}) buttons->addWidget(b);
    buttons->addStretch();
    boxLayout->addLayout(buttons);
    boxLayout->addWidget(Theme::help(QObject::tr("store_brief"), QObject::tr("store_hint")));
    layout->addWidget(box);

    connect(exportBtn, &QPushButton::clicked, this, [this] {
        if (m_autoSave->isActive()) { m_autoSave->stop(); onSave(); } // que lleve lo recién escrito
        const QString name = "OpenPOS-" + QDateTime::currentDateTime().toString("yyyy-MM-dd-HHmmss") + ".db";
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
        // Sin ofrecer reemplazar: backup() nunca escribe encima de otro archivo.
        QString path = QFileDialog::getSaveFileName(this, QObject::tr("store_export"), dir + "/" + name, "OpenPOS (*.db)", nullptr,
                                                    QFileDialog::DontConfirmOverwrite);
        if (path.isEmpty()) return;
        if (QFileInfo(path).suffix().isEmpty()) path += ".db";
        QApplication::setOverrideCursor(Qt::WaitCursor);
        const QString error = DatabaseManager::backup(DatabaseManager::localPath(), path);
        QApplication::restoreOverrideCursor();
        if (error.isEmpty()) QMessageBox::information(this, QObject::tr("store_data"), QObject::tr("store_exported").arg(QDir::toNativeSeparators(path)));
        else QMessageBox::warning(this, QObject::tr("store_data"), error);
    });

    const auto replace = [this](const QString &title, const QString &warning, const QString &source) {
        QDialog dlg(this);
        dlg.setWindowTitle(title);
        auto *form = new QVBoxLayout(&dlg);
        auto *text = new QLabel(warning);
        text->setTextFormat(Qt::PlainText); // lleva el nombre de la tienda o del archivo
        text->setWordWrap(true);
        auto *password = new QLineEdit();
        password->setEchoMode(QLineEdit::Password);
        password->setAccessibleName(QObject::tr("common_password"));
        auto *purge = new QCheckBox(QObject::tr("store_delete_backups"));
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
        form->addWidget(text);
        form->addWidget(password);
        form->addWidget(purge);
        purge->setVisible(source.isEmpty()); // solo al eliminar
        form->addWidget(buttons);
        password->setFocus();
        if (dlg.exec() != QDialog::Accepted) return;
        QString wrong;
        if (!UserRepository::authenticateHere(SessionManager::instance().currentUser().username, password->text(), &wrong))
            return void(QMessageBox::warning(this, title, wrong));
        if (m_autoSave->isActive()) { m_autoSave->stop(); onSave(); } // que la copia de la actual lleve lo recién escrito
        QApplication::setOverrideCursor(Qt::WaitCursor);
        QString saved;
        const QString error = DatabaseManager::instance().replaceStore(source, &saved);
        // La copia se hace aunque se vaya a borrar: si algo falla antes de terminar, no se pierde la tienda.
        const QStringList left = error.isEmpty() && purge->isChecked() ? DatabaseManager::instance().removeBackups(saved) : QStringList();
        QApplication::restoreOverrideCursor();
        if (!error.isEmpty()) return void(QMessageBox::warning(this, title, QObject::tr("store_nothing_changed").arg(error)));
        if (!purge->isChecked()) QMessageBox::information(this, title, QObject::tr("store_replaced").arg(QDir::toNativeSeparators(saved)));
        else if (left.isEmpty()) QMessageBox::information(this, title, QObject::tr("store_deleted_with_backups"));
        else QMessageBox::warning(this, title, QObject::tr("store_backups_left").arg(QDir::toNativeSeparators(left.join("\n"))));
        QProcess::startDetached(Launcher::program(), {});
        qApp->exit(Launcher::Restarting); // no quit(): ya confirmó, y MainWindow volvería a preguntar
    };
    connect(importBtn, &QPushButton::clicked, this, [this, replace] {
        const QString source = QFileDialog::getOpenFileName(this, QObject::tr("store_import"), QString(), "OpenPOS (*.db)");
        if (!source.isEmpty()) replace(QObject::tr("store_import"), QObject::tr("store_import_confirm").arg(QFileInfo(source).fileName()), source);
    });
    connect(migrateBtn, &QPushButton::clicked, this, [this] {
        if (const QString path = chooseMigrationFile(this); !path.isEmpty()) emit productsFileChosen(path);
    });
    connect(deleteBtn, &QPushButton::clicked, this, [replace] {
        replace(QObject::tr("store_delete"), QObject::tr("store_delete_confirm").arg(StoreConfigRepository::load().storeName), {});
    });
}

void StoreConfigWidget::addDisplayOptions(QVBoxLayout *layout) {
    auto *box = new QGroupBox(QObject::tr("display_this_computer"));
    auto *form = spaced(new QFormLayout(box));
    auto *list = new QListWidget();
    auto *preview = new QLabel();
    const auto showPreview = [list, preview] { // la elegida en la lista, o la primera
        const QListWidgetItem *item = list->currentItem() ? list->currentItem() : list->item(0);
        const double ratio = preview->devicePixelRatioF();
        QPixmap shot = CustomerDisplay::preview(item ? item->data(Qt::UserRole).toString() : QString());
        shot = shot.scaled(QSize(384, 240) * ratio, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        shot.setDevicePixelRatio(ratio);
        preview->setPixmap(shot);
    };
    auto *previewSoon = new QTimer(preview); // al escribir el mensaje no relee la foto con cada letra
    previewSoon->setSingleShot(true);
    previewSoon->setInterval(200);
    previewSoon->callOnTimeout(preview, showPreview);
    const auto refresh = [previewSoon] {
        CustomerDisplay::reload();
        previewSoon->start();
    };
    auto *where = new QComboBox();
    where->setCursor(Qt::PointingHandCursor);
    const auto fill = [this, where] {
        const QString saved = QSettings().value("display/screen").toString();
        where->clear();
        where->addItem(QObject::tr("display_off"), QString());
        for (const QScreen *s : QGuiApplication::screens())
            if (s != screen()) where->addItem(QString("%1 (%2 × %3)").arg(s->name()).arg(s->size().width()).arg(s->size().height()), s->name());
        where->addItem(QObject::tr("display_in_window"), "window");
        if (where->findData(saved) < 0) where->addItem(QObject::tr("display_disconnected").arg(saved), saved); // no se pierde la elegida
        where->setCurrentIndex(where->findData(saved));
    };
    fill();
    connect(qApp, &QGuiApplication::screenAdded, where, fill, Qt::QueuedConnection);
    connect(qApp, &QGuiApplication::screenRemoved, where, fill, Qt::QueuedConnection);
    QTimer::singleShot(0, where, fill); // hasta que se ve la ventana no se sabe en qué monitor quedó
    connect(where, &QComboBox::activated, this, [where, refresh] {
        QSettings().setValue("display/screen", where->currentData());
        refresh();
    });
    form->addRow(QObject::tr("display_where"), where);

    auto *mode = new QComboBox();
    mode->setCursor(Qt::PointingHandCursor);
    mode->addItem(QObject::tr("display_products"), "products");
    mode->addItem(QObject::tr("display_image"), "image");
    mode->setCurrentIndex(qMax(0, mode->findData(QSettings().value("display/mode").toString())));
    form->addRow(QObject::tr("display_mode"), mode);
    // Carrusel de cuando no hay productos en el ticket: con una sola imagen, se queda fija.
    auto *carousel = new QWidget();
    auto *carouselLayout = new QVBoxLayout(carousel);
    carouselLayout->setContentsMargins(0, 0, 0, 0);
    list->setIconSize(QSize(96, 54));
    list->setFixedHeight(220);
    list->setDragDropMode(QAbstractItemView::InternalMove);
    list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    list->setAccessibleName(QObject::tr("display_images"));
    auto *empty = new QLabel(QObject::tr("display_no_image"));
    auto *add = new QPushButton(Theme::icon("photo"), QObject::tr("display_choose_image"));
    auto *remove = new QPushButton(Theme::icon("trash"), QObject::tr("common_remove"));
    auto *imageButtons = new QHBoxLayout();
    imageButtons->addWidget(add);
    imageButtons->addWidget(remove);
    imageButtons->addStretch();
    carouselLayout->addWidget(list);
    carouselLayout->addWidget(empty);
    carouselLayout->addLayout(imageButtons);
    form->addRow(QObject::tr("display_images"), carousel);
    auto *seconds = new QSpinBox();
    seconds->setCursor(Qt::PointingHandCursor);
    seconds->setRange(1, 3600);
    seconds->setSuffix(" s");
    seconds->setValue(CustomerDisplay::secondsPerImage());
    form->addRow(QObject::tr("display_seconds"), seconds);
    const auto addImage = [list](const QString &path) {
        const QImage image = CustomerDisplay::readImage(path, 192);
        auto *item = new QListWidgetItem(image.isNull() ? Theme::icon("photo") : QIcon(QPixmap::fromImage(image)), QFileInfo(path).fileName(), list);
        item->setData(Qt::UserRole, path);
        item->setToolTip(QDir::toNativeSeparators(path));
        item->setFlags(item->flags() & ~Qt::ItemIsDropEnabled); // se suelta entre dos, no encima de otra
        return !image.isNull();
    };
    for (const QString &path : CustomerDisplay::images()) addImage(path); // una que ya no está se queda en la lista: puede ser de una USB
    empty->setVisible(list->count() == 0);
    const auto saveImages = [list, empty, refresh] {
        QStringList paths;
        for (int i = 0; i < list->count(); ++i) paths << list->item(i)->data(Qt::UserRole).toString();
        QSettings().setValue("display/image", paths);
        empty->setVisible(paths.isEmpty());
        refresh();
    };
    connect(mode, &QComboBox::activated, this, [mode, refresh] {
        QSettings().setValue("display/mode", mode->currentData());
        refresh();
    });
    connect(add, &QPushButton::clicked, this, [this, list, addImage, saveImages] {
        QStringList bad;
        for (const QString &path : QFileDialog::getOpenFileNames(this, QObject::tr("display_choose_image"), QString(), QObject::tr("common_images_png_jpg_jpeg_bmp"))) {
            if (addImage(path)) continue;
            delete list->takeItem(list->count() - 1);
            bad << QFileInfo(path).fileName();
        }
        saveImages();
        if (!bad.isEmpty()) QMessageBox::warning(this, QObject::tr("display_title"), QObject::tr("display_bad_image") + "\n" + bad.join("\n"));
    });
    connect(remove, &QPushButton::clicked, this, [list, saveImages] {
        qDeleteAll(list->selectedItems());
        saveImages();
    });
    connect(list->model(), &QAbstractItemModel::rowsMoved, this, saveImages); // se arrastran para ordenarlas
    connect(seconds, &QSpinBox::valueChanged, this, [refresh](int value) {
        QSettings().setValue("display/seconds", value);
        refresh();
    });

    const auto message = [this, form, refresh](const QString &label, const QString &key, const QString &placeholder) {
        auto *edit = new QLineEdit(QSettings().value(key).toString());
        edit->setPlaceholderText(placeholder);
        edit->setMaxLength(120);
        form->addRow(label, edit);
        connect(edit, &QLineEdit::textChanged, this, [key, refresh](const QString &text) {
            QSettings().setValue(key, text.trimmed());
            refresh();
        });
        return edit;
    };
    auto *fit = new QComboBox();
    fit->setCursor(Qt::PointingHandCursor);
    fit->addItem(QObject::tr("display_fit_whole"), "whole");
    fit->addItem(QObject::tr("display_fit_fill"), "fill");
    fit->setCurrentIndex(qMax(0, fit->findData(QSettings().value("display/fit").toString())));
    connect(fit, &QComboBox::activated, this, [fit, refresh] {
        QSettings().setValue("display/fit", fit->currentData());
        refresh();
    });
    form->addRow(QObject::tr("display_fit"), fit);

    auto *showWelcome = new QCheckBox(QObject::tr("display_show_welcome"));
    showWelcome->setCursor(Qt::PointingHandCursor);
    showWelcome->setChecked(QSettings().value("display/showWelcome", true).toBool());
    form->addRow(showWelcome);
    auto *welcome = message(QObject::tr("display_welcome"), "display/welcome", QObject::tr("display_default_welcome"));
    welcome->setEnabled(showWelcome->isChecked());
    connect(showWelcome, &QCheckBox::toggled, this, [welcome, refresh](bool on) {
        QSettings().setValue("display/showWelcome", on);
        welcome->setEnabled(on);
        refresh();
    });
    message(QObject::tr("display_thanks"), "display/thanks", QObject::tr("display_default_thanks"));
    preview->setAccessibleName(QObject::tr("display_preview"));
    form->addRow(QObject::tr("display_preview"), preview);
    connect(list, &QListWidget::currentItemChanged, preview, showPreview);
    previewSoon->start(); // ya con el nombre de la tienda
    form->addRow(Theme::help(QObject::tr("display_brief"), QObject::tr("display_help")));
    layout->addWidget(box);
}

void StoreConfigWidget::findPointTerminals() {
    const QString token = m_pointTokenEdit->text().trimmed();
    DatabaseManager::setSecret("mercadopago/token", token);
    if (token.isEmpty()) return void(QMessageBox::information(this, QObject::tr("point_settings"), QObject::tr("point_missing_token")));
    auto *api = new PointApi(token, this);
    api->send("GET", "/terminals/v1/list?limit=50", {}, {}, [this, api](int status, const QJsonObject &body) {
        api->deleteLater();
        if (status != 200) return void(QMessageBox::warning(this, QObject::tr("point_settings"), PointApi::errorText(status, body)));
        const QString chosen = PointDialog::terminal();
        const QJsonArray terminals = body["data"].toObject()["terminals"].toArray();
        while (m_pointCombo->count() > 1) m_pointCombo->removeItem(1);
        for (const QJsonValue &t : terminals) {
            const QString id = t["id"].toString();
            m_pointCombo->addItem(id, id);
            m_pointCombo->setItemData(m_pointCombo->count() - 1, t["operating_mode"].toString(), Qt::UserRole + 1);
        }
        if (!chosen.isEmpty() && m_pointCombo->findData(chosen) < 0) m_pointCombo->addItem(chosen, chosen); // no se pierde la elegida
        m_pointCombo->setCurrentIndex(qMax(0, m_pointCombo->findData(chosen)));
        QMessageBox::information(this, QObject::tr("point_settings"),
                                 terminals.isEmpty() ? QObject::tr("point_no_terminals") : QObject::tr("point_choose_terminal").arg(terminals.size()));
    });
}

void StoreConfigWidget::choosePointTerminal() {
    const QString id = m_pointCombo->currentData().toString();
    if (id == PointDialog::terminal()) return;
    if (id.isEmpty()) return QSettings().remove("mercadopago/terminal");
    if (m_pointCombo->currentData(Qt::UserRole + 1).toString() == "PDV") return QSettings().setValue("mercadopago/terminal", id);
    // Solo en modo PDV recibe cobros de la caja.
    m_pointCombo->setEnabled(false);
    auto *api = new PointApi(PointDialog::token(), this);
    const QJsonObject mode{{"terminals", QJsonArray{QJsonObject{{"id", id}, {"operating_mode", "PDV"}}}}};
    api->send("PATCH", "/terminals/v1/setup", QJsonDocument(mode).toJson(QJsonDocument::Compact), {}, [this, api, id](int status, const QJsonObject &body) {
        api->deleteLater();
        m_pointCombo->setEnabled(true);
        if (status != 200) {
            m_pointCombo->setCurrentIndex(qMax(0, m_pointCombo->findData(PointDialog::terminal())));
            return void(QMessageBox::warning(this, QObject::tr("point_settings"), PointApi::errorText(status, body)));
        }
        QSettings().setValue("mercadopago/terminal", id);
        m_pointCombo->setItemData(m_pointCombo->findData(id), "PDV", Qt::UserRole + 1);
        QMessageBox::information(this, QObject::tr("point_settings"), QObject::tr("point_restart_terminal"));
    });
}

static void fillCategories(QListWidget *list, const QStringList &saved) {
    const QSignalBlocker block(list); // llenarla no es un cambio que guardar
    QStringList names = ProductRepository::categories();
    for (const QString &name : saved) if (!names.contains(name)) names << name; // aún sin productos: no se pierde al guardar
    list->clear();
    for (const QString &name : names) {
        auto *item = new QListWidgetItem(name, list);
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
        item->setCheckState(saved.contains(name) ? Qt::Checked : Qt::Unchecked);
    }
}

// Lo que no aplica al tipo de negocio no se ve (lo guardado se conserva). En tienda, el wifi y el diseño salen al encender el menú.
void StoreConfigWidget::updateMenuRows() {
    const bool restaurant = m_typeCombo->currentData().toBool(), counterMenu = !restaurant && !checkedNames(m_menuCategories).isEmpty();
    const bool tableMenu = restaurant && m_tableMenuCheck->isChecked();
    m_storeForm->setRowVisible(m_tableMenuCheck, restaurant);
    for (QWidget *w : std::initializer_list<QWidget *>{m_menu3dCheck, m_gameTruthCheck, m_gameGuessCheck}) m_storeForm->setRowVisible(w, tableMenu);
    for (QWidget *w : std::initializer_list<QWidget *>{m_wifiSsidEdit, m_menuDesignCombo}) m_storeForm->setRowVisible(w, tableMenu || counterMenu);
    m_storeForm->setRowVisible(m_wifiPassRow, tableMenu || counterMenu);
    m_menuBox->setVisible(!restaurant);
    m_barBox->setVisible(!restaurant);
    m_barPrinterBox->setVisible(!restaurant && !checkedNames(m_prepCategories).isEmpty());
    m_kitchenPrinterBox->setVisible(restaurant);
    m_storeForm->setRowVisible(m_wifiBtn, tableMenu || counterMenu);
    m_menuOptions->setVisible(m_menuCheck->isChecked());
    m_menuQrBtn->setEnabled(counterMenu);
}

void StoreConfigWidget::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    if (event->spontaneous()) return; // solo volvió de estar minimizada
    const StoreConfig cfg = StoreConfigRepository::load();
    fillCategories(m_menuCategories, cfg.menuCategories);
    {
        const QSignalBlocker block(m_menuCheck);
        m_menuCheck->setChecked(!cfg.menuCategories.isEmpty());
    }
    fillCategories(m_prepCategories, cfg.prepCategories);
    updateMenuRows();
}

// Pone en el wifi de clientes la red de esta computadora. false si no se pudo, falta la contraseña o no se quiso.
bool StoreConfigWidget::useCurrentWifi() {
    const QString title = QObject::tr("settings_use_current_wifi");
    const MenuServer::Wifi wifi = MenuServer::currentWifi();
    if (wifi.ssid.isEmpty()) {
        QMessageBox::information(this, title, QObject::tr("settings_no_current_wifi"));
        return false;
    }
    // El QR le da a cualquiera la contraseña de esa red, que suele ser la de las cajas: que lo decida sabiéndolo.
    if (QMessageBox::question(this, title, QObject::tr("settings_use_current_wifi_question").arg(wifi.ssid)) != QMessageBox::Yes) return false;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const QString password = MenuServer::wifiPassword(wifi);
    QApplication::restoreOverrideCursor();
    m_wifiSsidEdit->setText(wifi.ssid);
    m_wifiPasswordEdit->setText(password); // también vacía: la de otra red no sirve
    m_autoSave->start();
    if (!password.isEmpty()) return true;
    QMessageBox::information(this, title, QObject::tr("settings_current_wifi_no_password").arg(wifi.ssid));
    m_wifiPasswordEdit->setFocus();
    return false;
}

void StoreConfigWidget::printMenuQr() {
    if (m_wifiSsidEdit->text().trimmed().isEmpty() && !useCurrentWifi()) return;
    const StoreConfig cfg = formConfig();
    DiningTable card; // la misma tarjeta de las mesas, con "Menú" en vez del nombre de la mesa
    card.name = QObject::tr("ticket_menu");
    TicketPrinter::printTableCards({card}, {MenuServer::counterUrl()}, cfg, this);
}

void StoreConfigWidget::openPorts() {
    const QString title = QObject::tr("settings_open_ports");
    runAsAdmin(m_firewallBtn, title, MenuServer::firewallCommand(), [this, title](int code, const QString &output) {
        if (code == 0) QMessageBox::information(this, title, QObject::tr("settings_ports_opened").arg(MenuServer::DefaultPort).arg(ScannerServer::DefaultPort));
        else if (code == MenuServer::NoFirewall) QMessageBox::information(this, title, QObject::tr("settings_ports_no_firewall").arg(MenuServer::DefaultPort).arg(ScannerServer::DefaultPort));
        else QMessageBox::warning(this, title, QObject::tr("settings_ports_not_opened").arg(MenuServer::DefaultPort).arg(ScannerServer::DefaultPort) + "\n\n" + output);
    });
}

void StoreConfigWidget::grantScalePermission() {
    const QString title = QObject::tr("settings_scale_grant");
    runAsAdmin(m_scaleGrantBtn, title, Scale::permissionCommand(Scale::missingPermission().group), [this, title](int code, const QString &output) {
        fillScalePorts();
        if (code == 0) QMessageBox::information(this, title, QObject::tr("settings_scale_relogin"));
        else QMessageBox::warning(this, title, QObject::tr("settings_scale_not_granted") + "\n\n" + output);
    });
}

void StoreConfigWidget::runAsAdmin(QPushButton *button, const QString &title, const std::pair<QString, QStringList> &command,
                                   const std::function<void(int, const QString &)> &done, const QString &password) {
    button->setEnabled(false); // hasta que se conteste la contraseña
    auto *proc = new QProcess(this);
    proc->setProcessChannelMode(QProcess::MergedChannels);
    const auto finish = [this, proc, button, title, command, done, password](int code) {
        const QString output = QString::fromLocal8Bit(proc->readAll()).trimmed();
        proc->deleteLater();
        button->setEnabled(true);
#ifndef Q_OS_WIN
        // Escritorios como Hyprland o Sway pueden no tener ventana de contraseña: se pide aquí y va a sudo. No se guarda.
        if (password.isEmpty() && (code == -1 || output.contains("No authentication agent"))) {
            const QString typed = QInputDialog::getText(this, title, QObject::tr("settings_ports_password"), QLineEdit::Password);
            if (!typed.isEmpty()) runAsAdmin(button, title, command, done, typed);
            return;
        }
#endif
        done(code, output);
    };
    connect(proc, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) finish(-1);
    });
    connect(proc, &QProcess::finished, this, [finish](int code, QProcess::ExitStatus status) {
        finish(status == QProcess::NormalExit ? code : -1);
    });
    const auto &[program, args] = command;
    if (password.isEmpty()) return proc->start(program, args);
    proc->start("sudo", QStringList{"-S", "-k", "-p", "", "--"} + args.mid(1)); // lo mismo, sin la opción de pkexec
    proc->write(password.toUtf8() + '\n'); // por la entrada: en los argumentos la vería cualquier programa
    proc->closeWriteChannel();
}

bool StoreConfigWidget::eventFilter(QObject *obj, QEvent *event) {
    // Cada vez que se ve la sección, para que salgan las recién conectadas.
    if (event->type() == QEvent::Show && !event->spontaneous()) {
        if (obj == m_printerCombo) TicketPrinter::findPrinters(m_printerCombo, [this](const QStringList &names) { fillPrinters(names); });
        if (obj == m_scalePortCombo) fillScalePorts();
    }
    return QWidget::eventFilter(obj, event);
}

void StoreConfigWidget::fillScalePorts() {
    const QSignalBlocker block(m_scalePortCombo);
    const QString saved = QSettings().value("scale/port").toString();
    m_scalePortCombo->clear();
    m_scalePortCombo->addItem(QObject::tr("settings_scale_choose_port"), QString());
    for (const QSerialPortInfo &p : QSerialPortInfo::availablePorts())
        m_scalePortCombo->addItem(p.description().isEmpty() ? p.portName() : p.portName() + " · " + p.description(), p.portName());
    if (m_scalePortCombo->findData(saved) < 0) m_scalePortCombo->addItem(QObject::tr("settings_not_available").arg(saved), saved);
    m_scalePortCombo->setCurrentIndex(m_scalePortCombo->findData(saved));
    const Scale::Permission missing = Scale::missingPermission();
    m_scalePermission->setText(missing.granted ? QObject::tr("settings_scale_relogin") : QObject::tr("settings_scale_permission").arg(missing.group));
    m_scalePermission->setVisible(!missing.group.isEmpty());
    m_scaleGrantBtn->setVisible(!missing.group.isEmpty() && !missing.granted);
}

void StoreConfigWidget::fillPrinters(const QStringList &names) {
    const auto fill = [&names](QComboBox *combo, const QString &setting, const QString &none) {
        const QSignalBlocker block(combo);
        const QString saved = QSettings().value(setting).toString();
        combo->clear();
        combo->addItem(none, QString());
        for (const QString &name : names) combo->addItem(name, name);
        if (combo->findData(saved) < 0) combo->addItem(QObject::tr("settings_not_available").arg(saved), saved);
        combo->setCurrentIndex(combo->findData(saved));
    };
    fill(m_printerCombo, "ticket/printer", QObject::tr("settings_ask_every_time_preview"));
    fill(m_barPrinterCombo, "bar/printer", QObject::tr("settings_bar_printer_same"));
    fill(m_kitchenPrinterCombo, "kitchen/printer", QObject::tr("settings_kitchen_printer_default"));
    fill(m_labelPrinterCombo, "print/etiqueta", QObject::tr("settings_printer_choose_later"));
    fill(m_cardPrinterCombo, "print/tarjetas", QObject::tr("settings_printer_choose_later"));
}

void StoreConfigWidget::hideEvent(QHideEvent *event) {
    // Al cambiar de sección o cerrar la app con un cambio pendiente, se guarda ya.
    if (m_autoSave->isActive()) { m_autoSave->stop(); onSave(); }
    QWidget::hideEvent(event);
}

void StoreConfigWidget::setCodiPayload(const QString &payload) {
    m_codiPayload = payload;
    if (payload.isEmpty()) m_codiPreview->setText(QObject::tr("settings_no_qr"));
    else m_codiPreview->setPixmap(QPixmap::fromImage(BarcodeGenerator::qrCode(payload)).scaled(150, 150, Qt::KeepAspectRatio, Qt::FastTransformation));
}

void StoreConfigWidget::onChooseLogo() {
    QString path = QFileDialog::getOpenFileName(this, QObject::tr("settings_choose_logo"), QString(), QObject::tr("common_images_png_jpg_jpeg_bmp"));
    if (path.isEmpty()) return;
    m_logoPath = path;
    const QImage bw = TicketPrinter::logo(path);
    m_logoPreview->setPixmap(QPixmap::fromImage(bw).scaled(150, 150, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    m_autoSave->start();
}

StoreConfig StoreConfigWidget::formConfig() const {
    StoreConfig cfg;
    cfg.storeName = m_nameEdit->text().trimmed().isEmpty() ? QObject::tr("settings_my_store") : m_nameEdit->text().trimmed();
    cfg.taxId = m_taxIdEdit->text().trimmed().toUpper();
    cfg.address = m_addressEdit->text().trimmed();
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
    cfg.tableMenu = m_tableMenuCheck->isChecked();
    cfg.menu3d = m_menu3dCheck->isChecked();
    cfg.menuDesign = m_menuDesignCombo->currentData().toString();
    cfg.menuCategories = checkedNames(m_menuCategories);
    cfg.prepCategories = checkedNames(m_prepCategories);
    cfg.gameTruth = m_gameTruthCheck->isChecked();
    cfg.gameGuess = m_gameGuessCheck->isChecked();
    cfg.blindCut = m_blindCutCheck->isChecked();
    cfg.paymentCopy = m_paymentCopyCheck->isChecked();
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
    piece.title = QObject::tr("settings_sample_product");
    piece.quantity = 2;
    piece.unitPrice = 25;
    piece.discount = sale.totalDiscount = 5;
    piece.components = "1 " + piece.title; // sale solo si está marcado en Impresora
    bulk.title = QObject::tr("settings_sample_bulk_product");
    bulk.byWeight = ByWeight;
    bulk.quantity = 750; // gramos
    bulk.unitPrice = 0.04;
    sale.items = {piece, bulk};
    sale.cashReceived = 100;

    QDialog dlg(this);
    dlg.setWindowTitle(QObject::tr("settings_ticket_preview"));
    auto *layout = new QVBoxLayout(&dlg);
    auto *scroll = ticketPreview(sale, cfg, devicePixelRatioF());
    scroll->setAccessibleName(QObject::tr("settings_sample_ticket"));
    layout->addWidget(scroll, 1);
    auto *close = new QPushButton(QObject::tr("sell_close"));
    close->setDefault(true);
    connect(close, &QPushButton::clicked, &dlg, &QDialog::accept);
    layout->addWidget(close, 0, Qt::AlignRight);
    const QSize size = scroll->widget()->sizeHint();
    dlg.resize(size.width() + 60, qMin(size.height() + 90, window()->height())); // un ticket largo se recorre
    dlg.exec();
}

// De restaurante a tienda, las mesas con cuenta abierta dejan de verse: avisa cuáles son. true = cambiar de todos modos.
bool StoreConfigWidget::confirmLeaveTables() {
    QStringList open;
    for (const DiningTable &t : RestaurantRepository::tables())
        if (t.sessionId >= 0 && t.joinedToId < 0) open << QString("%1 ($%2)").arg(t.name).arg(t.total + t.pendingTotal, 0, 'f', 2);
    if (open.isEmpty()) return true;
    const int count = open.size();
    if (count > 10) open = open.mid(0, 10) << "…"; // que quepa en la pantalla
    return QMessageBox::question(this, QObject::tr("settings_open_tables_title"), QObject::tr("settings_open_tables_question").arg(count).arg(open.join("\n")),
                                 QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes;
}

void StoreConfigWidget::onSave() {
    // Sin ventanas emergentes: con autoguardado saldrían a cada cambio. El error queda a la vista en rojo.
    const bool ok = StoreConfigRepository::save(formConfig());
    m_saveStatus->setText(ok ? QObject::tr("common_saved") : QObject::tr("settings_could_not_save_settings"));
    m_saveStatus->setStyleSheet(ok ? QString() : QString("color: %1; font-weight: bold;").arg(Theme::color("danger").name()));
    if (ok) emit saved();
}

void StoreConfigWidget::onTestTelegram() {
    m_autoSave->stop();
    onSave(); // los avisos usan lo guardado: que sea lo mismo que se prueba
    static TelegramService telegram;
    telegram.sendMessage(m_telegramTokenEdit->text().trimmed(),
                          m_telegramChatIdEdit->text().trimmed(),
                          QObject::tr("settings_test_message_pos"),
                          [self = QPointer<StoreConfigWidget>(this)](const QString &error) {
        if (!self) return; // se cambió de usuario antes de la respuesta
        if (!error.isEmpty())
            QMessageBox::warning(self, QObject::tr("settings_telegram"), error);
        else if (!self->m_telegramEnabledCheck->isChecked())
            QMessageBox::warning(self, QObject::tr("settings_telegram"),
                QObject::tr("settings_test_message_arrived_but_notifications"));
        else
            QMessageBox::information(self, QObject::tr("settings_sent"), QObject::tr("settings_test_message_sent_check_telegram"));
    });
}
