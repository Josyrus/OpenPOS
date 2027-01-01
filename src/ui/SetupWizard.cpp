#include "include/SetupWizard.h"
#include "include/DatabaseDialog.h"
#include "include/MigrationDialog.h"
#include "include/Motion.h"
#include "include/SlideBox.h"
#include "include/Theme.h"
#include "include/ToggleSwitch.h"
#include "include/WhatsNew.h"
#include "../database/include/DatabaseManager.h"
#include "../database/include/ProductRepository.h"
#include "../database/include/StoreConfigRepository.h"
#include "../database/include/UserRepository.h"
#include "../services/include/SessionManager.h"
#include "../services/include/TicketPrinter.h"
#include <QApplication>
#include <QButtonGroup>
#include <QComboBox>
#include <QDialog>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace {
enum Step { Welcome, Business, Account, Ticket, Look, Products };

// Círculo con el color de un tema; el elegido lleva un aro.
class Swatch : public QAbstractButton {
public:
    explicit Swatch(const QString &theme) : m_theme(theme) {
        setCheckable(true);
        setFixedSize(40, 40);
        setToolTip(Theme::label(theme));
        setAccessibleName(toolTip());
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QColor color = Theme::color("accent", m_theme);
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawEllipse(rect().adjusted(6, 6, -6, -6));
        p.setBrush(Qt::NoBrush);
        if (isChecked()) p.setPen(QPen(color, 2.5));
        else if (hasFocus() || underMouse()) p.setPen(QPen(Theme::color("muted"), 1));
        p.drawEllipse(QRectF(rect()).adjusted(2, 2, -2, -2));
    }

private:
    QString m_theme;
};

// Botón grande con el nombre y, debajo, para qué es.
QPushButton *choice(const char *icon, const QString &title, const QString &detail) {
    auto *button = new QPushButton(Theme::icon(icon), "  " + title + "\n  " + detail);
    button->setObjectName("choice");
    button->setIconSize({32, 32});
    button->setAutoDefault(false); // Enter es para Siguiente
    return button;
}

// Venta de muestra para ver cómo queda el ticket.
QPixmap ticketSample(const StoreConfig &config, const QString &seller, const QSize &box, double ratio) {
    Sale sale;
    sale.id = 1;
    sale.timestamp = QDateTime::currentDateTime();
    sale.sellerName = seller;
    sale.storeDescription = config.ticketDescription;
    SaleItem item;
    item.title = QObject::tr("settings_sample_product");
    item.quantity = 2;
    item.unitPrice = 25;
    sale.items = {item};
    sale.cashReceived = 100;
    QPixmap shot = QPixmap::fromImage(TicketPrinter::previewSaleTicket(sale, config)).scaled(box * ratio, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    shot.setDevicePixelRatio(ratio);
    return shot;
}

// Ventas en miniatura, con los mismos nombres de style.qss: toma sola el color, el diseño y el modo oscuro que se elijan.
QWidget *salesSample(QLabel *storeName) {
    auto *sample = new QWidget();
    sample->setAttribute(Qt::WA_TransparentForMouseEvents); // solo se mira
    auto *root = new QVBoxLayout(sample);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);
    auto *bar = new QFrame();
    bar->setObjectName("topBar");
    auto *barLayout = new QHBoxLayout(bar);
    barLayout->setContentsMargins(12, 6, 12, 6);
    storeName->setObjectName("appTitle");
    auto *user = new QPushButton(Theme::barIcon("switch-horizontal"), QObject::tr("perm_administrator"));
    user->setObjectName("userButton");
    barLayout->addWidget(storeName, 1);
    barLayout->addWidget(user);
    root->addWidget(bar);

    auto *body = new QHBoxLayout();
    body->setSpacing(12);
    root->addLayout(body, 1);
    auto *card = new QFrame();
    card->setObjectName("card");
    auto *cardLayout = new QVBoxLayout(card);
    auto *product = new QLabel(QObject::tr("settings_sample_product"));
    product->setObjectName("cardTitle");
    product->setWordWrap(true);
    auto *price = new QLabel("$25.00");
    price->setObjectName("total");
    cardLayout->addWidget(product);
    cardLayout->addStretch();
    cardLayout->addWidget(price);
    body->addWidget(card, 1);

    auto *ticket = new QFrame();
    ticket->setObjectName("ticketPanel");
    auto *ticketLayout = new QVBoxLayout(ticket);
    auto *totalRow = new QHBoxLayout();
    auto *caption = new QLabel(QObject::tr("common_total"));
    caption->setObjectName("totalCaption");
    auto *total = new QLabel("$50.00");
    total->setObjectName("total");
    totalRow->addWidget(caption);
    totalRow->addStretch();
    totalRow->addWidget(total);
    auto *charge = new QPushButton(QObject::tr("sell_charge_button"));
    charge->setObjectName("charge");
    ticketLayout->addStretch();
    ticketLayout->addLayout(totalRow);
    ticketLayout->addWidget(charge);
    body->addWidget(ticket, 1);
    for (QPushButton *b : {user, charge}) {
        b->setFocusPolicy(Qt::NoFocus);
        b->setAutoDefault(false);
    }
    return sample;
}
} // namespace

SetupWizard::Result SetupWizard::run(QString *productsCsv) {
    const bool central = DatabaseManager::instance().isCentral();
    Result result = Result::Cancelled;
    QDialog dlg;
    dlg.setWindowTitle("OpenPOS");
    dlg.setFixedSize(660, 640); // caben el paso del ticket con la impresora de cocina y la muestra de Ventas
    auto *layout = new QVBoxLayout(&dlg);
    layout->setContentsMargins(36, 28, 36, 24);
    layout->setSpacing(14);
    auto *pages = new QStackedWidget();
    layout->addWidget(pages, 1);
    const auto addPage = [pages](const QString &title, const QString &hint) {
        auto *page = new QWidget();
        auto *box = new QVBoxLayout(page);
        box->setContentsMargins(0, 0, 0, 0);
        box->setSpacing(12);
        auto *heading = new QLabel(title);
        heading->setObjectName("pageTitle");
        auto *text = new QLabel(hint);
        text->setObjectName("hint");
        text->setWordWrap(true);
        box->addWidget(heading);
        box->addWidget(text);
        box->addSpacing(8);
        pages->addWidget(page);
        return box;
    };
    const auto newForm = [](QVBoxLayout *box) {
        auto *form = new QFormLayout();
        form->setHorizontalSpacing(14);
        form->setVerticalSpacing(12);
        box->addLayout(form);
        return form;
    };

    // --- Bienvenida ---
    QVBoxLayout *box = addPage(QObject::tr("setup_welcome"), QObject::tr("setup_welcome_hint"));
    auto *createBtn = choice("building-store", QObject::tr("setup_new_store"), QObject::tr("setup_new_store_hint"));
    auto *migrateBtn = choice("package", QObject::tr("setup_migrate"), QObject::tr("setup_migrate_hint"));
    auto *openBtn = choice("file-text", QObject::tr("setup_open_store"), QObject::tr("setup_open_store_hint"));
    auto *centralBtn = choice("switch-horizontal", QObject::tr("setup_central"),
                              central ? QObject::tr("setup_central_on").arg(DatabaseManager::central().host) : QObject::tr("setup_central_hint"));
    openBtn->setEnabled(!central); // la central es de todas las cajas: no se reemplaza desde una
    for (QPushButton *b : {createBtn, migrateBtn, openBtn, centralBtn}) box->addWidget(b);
    box->addStretch();

    // --- Negocio ---
    box = addPage(QObject::tr("setup_business"), QObject::tr("setup_business_hint"));
    auto *storeBtn = choice("building-store", QObject::tr("settings_store"), QObject::tr("setup_store_hint"));
    auto *restaurantBtn = choice("tools-kitchen", QObject::tr("setup_restaurant"), QObject::tr("setup_restaurant_hint"));
    auto *kinds = new QButtonGroup(&dlg);
    for (QPushButton *b : {storeBtn, restaurantBtn}) {
        b->setCheckable(true);
        kinds->addButton(b);
        box->addWidget(b);
    }
    storeBtn->setChecked(true);
    box->addSpacing(8);
    auto *nameEdit = new QLineEdit();
    newForm(box)->addRow(QObject::tr("settings_store_name"), nameEdit);
    box->addStretch();

    // --- Administrador ---
    box = addPage(QObject::tr("setup_account"), QObject::tr("setup_account_hint"));
    auto *form = newForm(box);
    auto *fullNameEdit = new QLineEdit(), *userEdit = new QLineEdit(), *passEdit = new QLineEdit(), *confirmEdit = new QLineEdit();
    for (QLineEdit *e : {passEdit, confirmEdit}) e->setEchoMode(QLineEdit::Password);
    form->addRow(QObject::tr("common_full_name"), fullNameEdit);
    form->addRow(QObject::tr("common_user"), userEdit);
    form->addRow(QObject::tr("common_password"), passEdit);
    form->addRow(QObject::tr("login_repeat_password"), confirmEdit);
    auto *accountError = new QLabel();
    accountError->setObjectName("error");
    box->addWidget(accountError);
    box->addStretch();

    // --- Ticket e impresoras ---
    box = addPage(QObject::tr("setup_ticket"), QObject::tr("setup_later_hint"));
    auto *columns = new QHBoxLayout();
    columns->setSpacing(24);
    auto *left = new QVBoxLayout();
    columns->addLayout(left, 1);
    box->addLayout(columns, 1);
    form = newForm(left);
    form->setRowWrapPolicy(QFormLayout::WrapAllRows);
    form->setVerticalSpacing(8);
    auto *printerCombo = new QComboBox(), *paperCombo = new QComboBox(), *kitchenCombo = new QComboBox();
    for (QComboBox *c : {printerCombo, kitchenCombo}) { // nombres largos: que no ensanchen la ventana
        c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        c->setMinimumContentsLength(14);
    }
    paperCombo->addItem(QObject::tr("settings_80_mm"), 80);
    paperCombo->addItem(QObject::tr("settings_58_mm"), 58);
    paperCombo->setCurrentIndex(qMax(0, paperCombo->findData(QSettings().value("ticket/paper", 80).toInt())));
    auto *contactEdit = new QLineEdit(), *footerEdit = new QLineEdit();
    contactEdit->setPlaceholderText(QObject::tr("setup_contact_hint"));
    footerEdit->setPlaceholderText(QObject::tr("setup_footer_hint"));
    form->addRow(QObject::tr("common_printer_label"), printerCombo);
    form->addRow(QObject::tr("common_paper_width"), paperCombo);
    form->addRow(QObject::tr("setup_kitchen_printer"), kitchenCombo);
    form->addRow(QObject::tr("setup_contact"), contactEdit);
    form->addRow(QObject::tr("setup_footer"), footerEdit);
    left->addStretch();
    auto *sample = new QLabel();
    sample->setFixedSize(210, 320);
    sample->setAlignment(Qt::AlignTop | Qt::AlignHCenter);
    sample->setAccessibleName(QObject::tr("settings_sample_ticket"));
    columns->addWidget(sample, 0, Qt::AlignTop);
    const auto fillPrinters = [printerCombo, kitchenCombo](const QStringList &names) {
        for (const auto &[combo, key, none] : {std::tuple{printerCombo, "ticket/printer", QObject::tr("setup_printer_ask")},
                                               std::tuple{kitchenCombo, "kitchen/printer", QObject::tr("settings_kitchen_printer_default")}}) {
            const QSignalBlocker block(combo);
            combo->clear();
            combo->addItem(none, QString());
            for (const QString &name : names) combo->addItem(name, name);
            combo->setCurrentIndex(qMax(0, combo->findData(QSettings().value(key).toString())));
        }
    };
    fillPrinters({});

    // --- Apariencia: por computadora, se ve al momento ---
    box = addPage(QObject::tr("setup_look"), QObject::tr("setup_later_hint"));
    auto *swatches = new QHBoxLayout();
    swatches->setSpacing(8);
    auto *colors = new QButtonGroup(&dlg);
    for (const QString &name : Theme::names()) {
        auto *swatch = new Swatch(name);
        swatch->setChecked(name == Theme::current());
        colors->addButton(swatch);
        swatches->addWidget(swatch);
        QObject::connect(swatch, &QAbstractButton::clicked, &dlg, [&dlg, name] {
            Motion::fade(&dlg);
            Theme::apply(name);
        });
    }
    swatches->addStretch();
    form = newForm(box);
    form->addRow(QObject::tr("setup_color"), swatches);
    auto *designCombo = new QComboBox();
    for (const QString &name : Theme::designs()) designCombo->addItem(Theme::designLabel(name), name);
    designCombo->setCurrentIndex(designCombo->findData(Theme::design()));
    auto *darkCheck = new ToggleSwitch(QObject::tr("settings_dark_mode"));
    darkCheck->setChecked(Theme::dark());
    auto *darkBox = new SlideBox(darkCheck, form->verticalSpacing());
    darkBox->setOpen(Theme::design() != "cristal"); // ese diseño siempre es oscuro
    auto *designColumn = new QVBoxLayout();
    designColumn->setSpacing(0);
    designColumn->addWidget(designCombo);
    designColumn->addWidget(darkBox);
    form->addRow(QObject::tr("settings_design"), designColumn);
    auto *sampleName = new QLabel();
    box->addWidget(salesSample(sampleName), 1);
    QObject::connect(designCombo, &QComboBox::currentIndexChanged, &dlg, [&dlg, designCombo, darkBox] {
        Motion::fade(&dlg);
        Theme::setDesign(designCombo->currentData().toString());
        darkBox->setOpen(Theme::design() != "cristal");
    });
    QObject::connect(darkCheck, &QCheckBox::toggled, &dlg, [&dlg](bool on) {
        Motion::fade(&dlg);
        Theme::setDark(on);
    });

    // --- Productos: aquí solo se elige; el archivo se importa al final, con el importador de Productos ---
    box = addPage(QObject::tr("setup_products"), QObject::tr("setup_products_hint"));
    auto *noProductsBtn = choice("package", QObject::tr("setup_products_none"), QObject::tr("setup_products_none_hint"));
    auto *csvBtn = choice("file-text", QObject::tr("setup_products_csv"), QObject::tr("setup_products_csv_hint"));
    auto *catalogBtn = choice("building-store", QObject::tr("setup_products_catalog"), QObject::tr("setup_products_catalog_hint"));
    auto *sources = new QButtonGroup(&dlg);
    for (QPushButton *b : {noProductsBtn, catalogBtn, csvBtn}) {
        b->setCheckable(true);
        sources->addButton(b);
        box->addWidget(b);
    }
    noProductsBtn->setChecked(true);
    auto *countryCombo = new QComboBox();
    countryCombo->setAccessibleName(QObject::tr("setup_products_catalog"));
    countryCombo->addItem(QObject::tr("setup_catalog_all"), QStringList{":/catalog/mx.json", ":/catalog/us.json", ":/catalog/fr.json", ":/catalog/cn.json"});
    countryCombo->addItem(QObject::tr("setup_catalog_mexico"), QStringList{":/catalog/mx.json"});
    countryCombo->addItem(QObject::tr("setup_catalog_usa"), QStringList{":/catalog/us.json"});
    countryCombo->addItem(QObject::tr("setup_catalog_france"), QStringList{":/catalog/fr.json"});
    countryCombo->addItem(QObject::tr("setup_catalog_china"), QStringList{":/catalog/cn.json"});
    countryCombo->setVisible(false);
    box->insertWidget(box->indexOf(catalogBtn) + 1, countryCombo);
    QObject::connect(catalogBtn, &QPushButton::toggled, countryCombo, &QWidget::setVisible);
    auto *csvName = new QLabel();
    csvName->setTextFormat(Qt::PlainText);
    box->addWidget(csvName);
    box->addStretch();
    const auto setCsv = [=](const QString &path) {
        *productsCsv = path;
        (path.isEmpty() ? noProductsBtn : csvBtn)->setChecked(true);
        csvName->setText(csvName->fontMetrics().elidedText(QFileInfo(path).fileName(), Qt::ElideMiddle, 560));
    };
    QObject::connect(noProductsBtn, &QPushButton::clicked, &dlg, [setCsv] { setCsv({}); });
    QObject::connect(catalogBtn, &QPushButton::clicked, &dlg, [=] {
        setCsv({});
        catalogBtn->setChecked(true);
    });
    QObject::connect(csvBtn, &QPushButton::clicked, &dlg, [&dlg, setCsv, productsCsv] {
        const QString path = QFileDialog::getOpenFileName(&dlg, QObject::tr("products_import_products"), QString(), QObject::tr("products_csv_csv_txt"));
        setCsv(path.isEmpty() ? *productsCsv : path); // canceló: se queda como estaba
    });

    // --- Botones ---
    auto *buttons = new QHBoxLayout();
    auto *back = new QPushButton(QObject::tr("whatsnew_previous"));
    auto *next = new QPushButton();
    auto *position = new QLabel();
    back->setAutoDefault(false);
    next->setObjectName("primary");
    next->setDefault(true);
    position->setObjectName("hint");
    buttons->addWidget(back);
    buttons->addStretch();
    buttons->addWidget(position);
    buttons->addStretch();
    buttons->addWidget(next);
    layout->addLayout(buttons);

    const auto config = [=] { // lo que ya trae la base, más lo escrito aquí
        StoreConfig c = StoreConfigRepository::load();
        if (const QString name = nameEdit->text().trimmed(); !name.isEmpty()) c.storeName = name;
        c.restaurant = restaurantBtn->isChecked();
        c.contactInfo = contactEdit->text().trimmed();
        c.ticketDescription = footerEdit->text().trimmed();
        return c;
    };
    const auto showSample = [=] {
        sample->setPixmap(ticketSample(config(), fullNameEdit->text().trimmed(), sample->size(), sample->devicePixelRatioF()));
    };
    const auto show = [=](int step) {
        Motion::fade(pages);
        pages->setCurrentIndex(step);
        for (QWidget *w : {static_cast<QWidget *>(back), static_cast<QWidget *>(next), static_cast<QWidget *>(position)}) w->setVisible(step != Welcome);
        position->setText(QString("%1 / %2").arg(step).arg(int(Products)));
        next->setText(step == Products ? QObject::tr("setup_finish") : QObject::tr("whatsnew_next"));
        if (step == Business) nameEdit->setFocus();
        if (step == Account) fullNameEdit->setFocus();
        if (step == Look) sampleName->setText(sampleName->fontMetrics().elidedText(config().storeName, Qt::ElideRight, 320));
        if (step != Ticket) return;
        qobject_cast<QFormLayout *>(left->itemAt(0)->layout())->setRowVisible(kitchenCombo, restaurantBtn->isChecked());
        showSample();
        TicketPrinter::findPrinters(pages, fillPrinters);
    };
    for (QLineEdit *e : {contactEdit, footerEdit}) QObject::connect(e, &QLineEdit::textChanged, &dlg, showSample);
    QObject::connect(paperCombo, &QComboBox::currentIndexChanged, &dlg, [=] {
        QSettings().setValue("ticket/paper", paperCombo->currentData());
        showSample();
    });
    for (const auto &[combo, key] : {std::pair{printerCombo, "ticket/printer"}, std::pair{kitchenCombo, "kitchen/printer"}})
        QObject::connect(combo, &QComboBox::currentIndexChanged, &dlg, [combo = combo, key = key] { QSettings().setValue(key, combo->currentData().toString()); });

    // Mismas reglas que al crear un usuario en Usuarios. Vacío si está bien.
    const auto accountProblem = [=]() -> QString {
        const QString user = userEdit->text().trimmed(), password = passEdit->text();
        if (user.isEmpty() || fullNameEdit->text().trimmed().isEmpty() || password.isEmpty()) return QObject::tr("common_fill_user_name_password");
        if (password.length() < 6) return QObject::tr("common_use_least_6_characters");
        if (password != confirmEdit->text()) return QObject::tr("login_passwords_not_match");
        if (UserRepository::findByUsername(user)) return QObject::tr("common_username_already_use");
        return {};
    };
    const auto finish = [&, config, accountProblem] {
        if (const QString problem = accountProblem(); !problem.isEmpty()) {
            show(Account);
            return accountError->setText(problem);
        }
        // El usuario, al final: mientras no exista, la bienvenida vuelve a salir.
        if (!StoreConfigRepository::save(config())) return void(QMessageBox::warning(&dlg, "OpenPOS", QObject::tr("settings_could_not_save_settings")));
        User admin;
        admin.username = userEdit->text().trimmed();
        admin.fullName = fullNameEdit->text().trimmed();
        admin.role = Role::Admin;
        admin.perms = Perm::All;
        admin.active = true;
        if (!UserRepository::create(admin, passEdit->text())) return void(QMessageBox::warning(&dlg, "OpenPOS", QObject::tr("common_could_not_create_user")));
        const auto session = UserRepository::authenticate(admin.username, passEdit->text());
        if (!session) return void(QMessageBox::warning(&dlg, "OpenPOS", QObject::tr("common_could_not_create_user")));
        SessionManager::instance().login(*session);
        if (catalogBtn->isChecked()) {
            QApplication::setOverrideCursor(Qt::WaitCursor);
            const bool added = ProductRepository::addCatalog(countryCombo->currentData().toStringList());
            QApplication::restoreOverrideCursor();
            if (!added) QMessageBox::warning(&dlg, "OpenPOS", QObject::tr("setup_catalog_failed")); // la tienda ya quedó creada
        }
        result = Result::Ready;
        dlg.accept();
    };
    QObject::connect(back, &QPushButton::clicked, &dlg, [=] { show(pages->currentIndex() - 1); });
    QObject::connect(next, &QPushButton::clicked, &dlg, [=] {
        const int step = pages->currentIndex();
        if (step == Products) return finish();
        if (step == Account) {
            const QString problem = accountProblem();
            accountError->setText(problem);
            if (!problem.isEmpty()) return;
        }
        show(step + 1);
    });

    // --- Los cuatro caminos ---
    const auto restart = [&] {
        WhatsNew::showIfUpdated(nullptr, true); // solo anota la versión: recién instalado no hay novedades que contar
        result = Result::Restart;
        dlg.accept();
    };
    QObject::connect(createBtn, &QPushButton::clicked, &dlg, [=] { show(Business); });
    QObject::connect(migrateBtn, &QPushButton::clicked, &dlg, [&dlg, setCsv, show] { // igual que una nueva, con el archivo ya elegido
        const QString path = chooseMigrationFile(&dlg);
        if (path.isEmpty()) return;
        setCsv(path);
        show(Business);
    });
    QObject::connect(openBtn, &QPushButton::clicked, &dlg, [&, restart] {
        const QString source = QFileDialog::getOpenFileName(&dlg, QObject::tr("setup_open_store"), QString(), "OpenPOS (*.db)");
        if (source.isEmpty()) return;
        QApplication::setOverrideCursor(Qt::WaitCursor);
        QString saved;
        const QString error = DatabaseManager::instance().replaceStore(source, &saved); // trabaja sobre una copia: el archivo no se toca
        QApplication::restoreOverrideCursor();
        if (!error.isEmpty()) return void(QMessageBox::warning(&dlg, QObject::tr("setup_open_store"), QObject::tr("store_nothing_changed").arg(error)));
        restart();
    });
    QObject::connect(centralBtn, &QPushButton::clicked, &dlg, [&, restart] {
        if (editDatabaseConnection(&dlg)) restart(); // la conexión se elige al arrancar
    });

    for (QAbstractButton *b : dlg.findChildren<QAbstractButton *>()) b->setCursor(Qt::PointingHandCursor);
    for (QComboBox *c : dlg.findChildren<QComboBox *>()) c->setCursor(Qt::PointingHandCursor);
    show(Welcome);
    dlg.exec();
    return result;
}
