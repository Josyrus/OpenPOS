#include "include/WhatsNew.h"
#include "include/Theme.h"
#include "../database/include/StoreConfigRepository.h"
#include "../services/include/Updater.h"
#include <QDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace {
struct Page {
    const char *version; // en la que salió
    const char *icon;    // de resources/icons, o una imagen (":/...") que va arriba del título
    const char *title;
    const char *text;    // una novedad por renglón
    bool storeOnly;      // no sale en modo restaurante
};
// Al publicar una versión con novedades, agrega aquí sus pantallas; si solo corrige errores, no hace falta.
const Page News[] = {
    {"1.2.4", ":/67.jpg", QT_TRANSLATE_NOOP("QObject", "whatsnew_2027_title"), QT_TRANSLATE_NOOP("QObject", "whatsnew_2027_text"), false},
    {"1.2.4", "address-book", QT_TRANSLATE_NOOP("QObject", "whatsnew_credit_title"), QT_TRANSLATE_NOOP("QObject", "whatsnew_credit_text"), false},
    {"1.2.4", "package", QT_TRANSLATE_NOOP("QObject", "whatsnew_expiry_title"), QT_TRANSLATE_NOOP("QObject", "whatsnew_expiry_text"), false},
    {"1.2.4", "shopping-cart", QT_TRANSLATE_NOOP("QObject", "whatsnew_restock_title"), QT_TRANSLATE_NOOP("QObject", "whatsnew_restock_text"), false},
    {"1.2.4", "scale", QT_TRANSLATE_NOOP("QObject", "whatsnew_scale_title"), QT_TRANSLATE_NOOP("QObject", "whatsnew_scale_text"), false},
    {"1.2.1", "shopping-cart", QT_TRANSLATE_NOOP("QObject", "whatsnew_bulk_title"), QT_TRANSLATE_NOOP("QObject", "whatsnew_bulk_text"), false},
    {"1.2.1", "package", QT_TRANSLATE_NOOP("QObject", "whatsnew_services_title"), QT_TRANSLATE_NOOP("QObject", "whatsnew_services_text"), false},
    {"1.2.1", "cash-register", QT_TRANSLATE_NOOP("QObject", "whatsnew_drawer_title"), QT_TRANSLATE_NOOP("QObject", "whatsnew_drawer_text"), false},
    {"1.2.0", "palette", QT_TRANSLATE_NOOP("QObject", "whatsnew_look_title"), QT_TRANSLATE_NOOP("QObject", "whatsnew_look_text"), false},
    {"1.2.0", "switch-horizontal", QT_TRANSLATE_NOOP("QObject", "whatsnew_motion_title"), QT_TRANSLATE_NOOP("QObject", "whatsnew_motion_text"), false},
    {"1.2.0", "building-store", QT_TRANSLATE_NOOP("QObject", "whatsnew_setup_title"), QT_TRANSLATE_NOOP("QObject", "whatsnew_setup_text"), false},
    {"1.2.0", "cash-register", QT_TRANSLATE_NOOP("QObject", "whatsnew_point_title"), QT_TRANSLATE_NOOP("QObject", "whatsnew_point_text"), false},
    {"1.2.0", "shopping-cart", QT_TRANSLATE_NOOP("QObject", "whatsnew_display_title"), QT_TRANSLATE_NOOP("QObject", "whatsnew_display_text"), false},
    {"1.2.0", "package", QT_TRANSLATE_NOOP("QObject", "whatsnew_labels_title"), QT_TRANSLATE_NOOP("QObject", "whatsnew_labels_text"), false},
    {"1.2.0", "cash-register", QT_TRANSLATE_NOOP("QObject", "whatsnew_profit_title"), QT_TRANSLATE_NOOP("QObject", "whatsnew_profit_text"), false},
    {"1.1.1", "package", QT_TRANSLATE_NOOP("QObject", "whatsnew_fixes_title"), QT_TRANSLATE_NOOP("QObject", "whatsnew_fixes_text"), false},
    {"1.1.1", "receipt-refund", QT_TRANSLATE_NOOP("QObject", "whatsnew_store_fixes_title"), QT_TRANSLATE_NOOP("QObject", "whatsnew_store_fixes_text"), true},
    {"1.1.0", "shopping-cart", QT_TRANSLATE_NOOP("QObject", "whatsnew_sales_title"), QT_TRANSLATE_NOOP("QObject", "whatsnew_sales_text"), false},
    {"1.1.0", "package", QT_TRANSLATE_NOOP("QObject", "whatsnew_stock_title"), QT_TRANSLATE_NOOP("QObject", "whatsnew_stock_text"), false},
    {"1.1.0", "receipt-refund", QT_TRANSLATE_NOOP("QObject", "whatsnew_returns_title"), QT_TRANSLATE_NOOP("QObject", "whatsnew_returns_text"), true},
    {"1.1.0", "device-mobile", QT_TRANSLATE_NOOP("QObject", "whatsnew_menu_title"), QT_TRANSLATE_NOOP("QObject", "whatsnew_menu_text"), true},
    {"1.1.0", "tools-kitchen", QT_TRANSLATE_NOOP("QObject", "whatsnew_bar_title"), QT_TRANSLATE_NOOP("QObject", "whatsnew_bar_text"), true},
    {"1.1.0", "cash-register", QT_TRANSLATE_NOOP("QObject", "whatsnew_cash_title"), QT_TRANSLATE_NOOP("QObject", "whatsnew_cash_text"), false}};

// Las pantallas de versiones más nuevas que since; vacía = todas.
void showSince(QWidget *parent, const QString &since) {
    const bool restaurant = StoreConfigRepository::load().restaurant;
    QDialog dlg(parent);
    dlg.setWindowTitle(QObject::tr("whatsnew_title").arg(OPENPOS_VERSION));
    dlg.setFixedWidth(560);
    auto *layout = new QVBoxLayout(&dlg);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto *pages = new QStackedWidget();
    for (const Page &n : News) {
        if ((!since.isEmpty() && !Updater::isNewer(n.version, since)) || (n.storeOnly && restaurant)) continue;
        auto *page = new QWidget();
        auto *pageLayout = new QVBoxLayout(page);
        pageLayout->setContentsMargins(0, 0, 0, 0);
        auto *header = new QFrame();
        header->setObjectName("topBar"); // el mismo color que la barra superior, y su texto
        auto *headerLayout = new QVBoxLayout(header);
        headerLayout->setContentsMargins(28, 24, 28, 20);
        auto *icon = new QLabel();
        icon->setAlignment(Qt::AlignCenter);
        const bool image = n.icon[0] == ':';
        if (image) {
            pageLayout->setSpacing(0); // pegada a la barra del título
            const qreal ratio = dlg.devicePixelRatioF();
            QPixmap picture = QPixmap(n.icon).scaledToHeight(qRound(260 * ratio), Qt::SmoothTransformation);
            picture.setDevicePixelRatio(ratio);
            icon->setPixmap(picture);
            icon->setStyleSheet("background: white"); // el fondo de la imagen, también en modo oscuro
        } else {
            icon->setPixmap(Theme::barIcon(n.icon).pixmap(56, 56));
        }
        auto *title = new QLabel(QObject::tr(n.title));
        title->setObjectName("pageTitle");
        title->setAlignment(Qt::AlignCenter);
        (image ? pageLayout : headerLayout)->addWidget(icon);
        headerLayout->addWidget(title);
        pageLayout->addWidget(header);
        auto *lines = new QVBoxLayout();
        lines->setContentsMargins(32, 20, 32, 12);
        lines->setSpacing(12);
        for (const QString &line : QObject::tr(n.text).split('\n')) {
            auto *label = new QLabel("•  " + line);
            label->setWordWrap(true);
            lines->addWidget(label);
        }
        pageLayout->addLayout(lines);
        pageLayout->addStretch();
        pages->addWidget(page);
    }
    if (pages->count() == 0) {
        delete pages; // aún no tiene padre
        return;
    }
    layout->addWidget(pages, 1);

    auto *buttons = new QHBoxLayout();
    buttons->setContentsMargins(20, 8, 20, 18);
    auto *close = new QPushButton(QObject::tr("sell_close"));
    auto *position = new QLabel();
    position->setObjectName("hint");
    auto *previous = new QPushButton(QObject::tr("whatsnew_previous"));
    auto *next = new QPushButton();
    next->setObjectName("primary");
    next->setDefault(true);
    buttons->addWidget(close);
    buttons->addStretch();
    buttons->addWidget(position);
    buttons->addStretch();
    buttons->addWidget(previous);
    buttons->addWidget(next);
    layout->addLayout(buttons);
    const auto show = [=](int index) {
        const bool last = index == pages->count() - 1;
        pages->setCurrentIndex(index);
        position->setText(QString("%1 / %2").arg(index + 1).arg(pages->count()));
        position->setVisible(pages->count() > 1);
        previous->setVisible(index > 0);
        close->setVisible(!last); // en la última, el botón principal ya cierra
        next->setText(last ? QObject::tr("whatsnew_done") : QObject::tr("whatsnew_next"));
    };
    QObject::connect(close, &QPushButton::clicked, &dlg, &QDialog::reject); // también Esc y la ✕ de la ventana
    QObject::connect(previous, &QPushButton::clicked, &dlg, [=] { show(pages->currentIndex() - 1); });
    QObject::connect(next, &QPushButton::clicked, &dlg, [=, &dlg] {
        if (pages->currentIndex() == pages->count() - 1) return dlg.accept();
        show(pages->currentIndex() + 1);
    });
    show(0);
    next->setFocus();
    dlg.exec();
}
} // namespace

void WhatsNew::showIfUpdated(QWidget *parent, bool firstRun) {
    QSettings settings;
    const QString last = settings.value("app/lastVersion").toString(); // vacía: viene de una versión que no la anotaba
    if (last == OPENPOS_VERSION) return;
    settings.setValue("app/lastVersion", OPENPOS_VERSION); // antes de mostrarlas: cerrarlas a medias también cuenta como vistas
    if (!firstRun) showSince(parent, last.isEmpty() ? QString("1.0.9") : last);
}

void WhatsNew::showAll(QWidget *parent) { showSince(parent, {}); }
