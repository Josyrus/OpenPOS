#include "include/Theme.h"
#include "include/Authorization.h"
#include <QJsonDocument>
#include "include/TablesWidget.h"
#include "../database/include/RestaurantRepository.h"
#include "../database/include/UserRepository.h"
#include "../services/include/SessionManager.h"
#include "../services/include/TicketPrinter.h"
#include "../services/include/MenuServer.h"
#include "../database/include/StoreConfigRepository.h"
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHash>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>

TablesWidget::TablesWidget(QWidget *parent) : QWidget(parent) {
    auto *layout = new QVBoxLayout(this);
    auto *top = new QHBoxLayout();
    auto *title = new QLabel(QObject::tr("common_tables"));
    title->setObjectName("pageTitle");
    top->addWidget(title);
    top->addStretch();
    top->addWidget(new QLabel(QObject::tr("tables_grey_free_red_occupied_yellow")));
    if (SessionManager::instance().currentUser().has(Perm::MesasAdmin)) {
        auto *add = new QPushButton(Theme::icon("plus"), QObject::tr("tables_add"));
        connect(add, &QPushButton::clicked, this, [this] {
            if (!Authorization::request(this, Perm::MesasAdmin, QObject::tr("tables_add_table"))) return;
            bool ok;
            const QString name = QInputDialog::getText(this, QObject::tr("tables_add"), QObject::tr("tables_table_name"), QLineEdit::Normal,
                                                       QObject::tr("tables_default_name").arg(RestaurantRepository::tables().size() + 1), &ok);
            if (!ok || name.trimmed().isEmpty()) return;
            const int seats = QInputDialog::getInt(this, QObject::tr("tables_add"), QObject::tr("tables_seats"), 4, 1, 50, 1, &ok);
            if (ok && !RestaurantRepository::addTable(name, seats)) QMessageBox::critical(this, QObject::tr("common_error"), QObject::tr("tables_could_not_add_table"));
            refresh();
        });
        top->addWidget(add);
        auto *qr = new QPushButton(Theme::icon("device-mobile"), QObject::tr("tables_print_table_qr_codes"));
        const auto printCards = [this](bool renew) {
            const StoreConfig cfg = StoreConfigRepository::load();
            if (cfg.wifiSsid.isEmpty())
                return void(QMessageBox::information(this, QObject::tr("tables_table_qr_codes"), QObject::tr("tables_first_enter_customer_wifi_store")));
            if (renew) {
                if (QMessageBox::question(this, QObject::tr("tables_renew_qr_codes"),
                                          QObject::tr("tables_printed_qr_codes_every_table")) != QMessageBox::Yes
                    || !Authorization::request(this, Perm::MesasAdmin, QObject::tr("tables_renew_table_qr_codes"))) return;
                if (!RestaurantRepository::renewQrKeys())
                    return void(QMessageBox::critical(this, QObject::tr("common_error"), QObject::tr("tables_qr_codes_could_not_renewed")));
            }
            const QVector<DiningTable> tables = RestaurantRepository::tables();
            QStringList urls;
            for (const DiningTable &t : tables) urls << MenuServer::tableUrl(t.id, RestaurantRepository::qrKey(t.id));
            if (!tables.isEmpty()) TicketPrinter::printTableCards(tables, urls, cfg, this);
        };
        connect(qr, &QPushButton::clicked, this, [printCards] { printCards(false); });
        top->addWidget(qr);
        auto *renewBtn = new QPushButton(QObject::tr("tables_renew_qr_codes"));
        renewBtn->setToolTip(QObject::tr("tables_changes_key_every_table_anyone"));
        connect(renewBtn, &QPushButton::clicked, this, [printCards] { printCards(true); });
        top->addWidget(renewBtn);
        m_qrButtons = {qr, renewBtn};
    }
    layout->addLayout(top);
    m_grid = new QGridLayout();
    m_grid->setSpacing(12);
    m_grid->setAlignment(Qt::AlignLeft | Qt::AlignTop); // las celdas no se estiran con la ventana
    layout->addLayout(m_grid);
    layout->addStretch();

    // Los meseros cambian mesas desde su teléfono: se ve sin tocar nada.
    auto *timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this] { if (isVisible()) refresh(); });
    timer->start(2000); // igual que la app del mesero
}

void TablesWidget::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    const bool menu = StoreConfigRepository::load().tableMenu;
    for (QPushButton *b : m_qrButtons) b->setVisible(menu);
    refresh();
}

void TablesWidget::refresh() {
    const QVector<DiningTable> tables = RestaurantRepository::tables();
    QVector<int> ids;
    for (const DiningTable &t : tables) ids << t.id;
    // Se agregó o quitó una mesa: se arma la cuadrícula de nuevo. Si no, solo cambian las mesas distintas.
    if (ids != m_ids || tables.isEmpty()) {
        while (QLayoutItem *item = m_grid->takeAt(0)) {
            delete item->widget();
            delete item;
        }
        m_cells.clear();
        m_ids = ids;
        if (tables.isEmpty()) m_grid->addWidget(new QLabel(QObject::tr("tables_none")), 0, 0);
        for (int i = 0; i < tables.size(); ++i) {
            auto *btn = new QPushButton();
            btn->setObjectName("tile"); // su color es el estado de la mesa: Neumorfismo no lo tapa
            btn->setFixedSize(CellWidth, 120); // todas iguales, con o sin mesero o cadena
            btn->setCursor(Qt::PointingHandCursor);
            connect(btn, &QPushButton::clicked, this, [this, id = tables[i].id] {
                DiningTable clicked;
                clicked.id = id; // se vuelve a leer al tocarla: pudo cambiar desde un teléfono
                onTableClicked(clicked);
            });
            auto *cell = new QWidget();
            auto *cellLayout = new QVBoxLayout(cell);
            cellLayout->setContentsMargins(0, 0, 0, 0);
            cellLayout->addWidget(btn);
            auto *chainLabel = new QLabel();
            chainLabel->setWordWrap(true);
            chainLabel->setFixedSize(CellWidth, chainLabel->fontMetrics().lineSpacing() * 2); // dos renglones aunque esté vacía
            cellLayout->addWidget(chainLabel);
            m_grid->addWidget(cell, i / Columns, i % Columns);
            m_cells[tables[i].id] = {btn, chainLabel};
        }
    }

    // Mesas juntadas: la cadena se escribe debajo de cada una del grupo ("⛓ Mesa 1 + Mesa 2").
    QHash<int, QStringList> chains; // mesa con la cuenta -> nombres del grupo
    for (const DiningTable &t : tables)
        if (t.joinedToId >= 0) chains[t.joinedToId] << t.name;
    for (const DiningTable &t : tables)
        if (chains.contains(t.id)) chains[t.id].prepend(t.name);
    for (const DiningTable &t : tables) {
        const auto [btn, chainLabel] = m_cells.value(t.id);
        const bool service = t.pendingRequests > 0;
        // El estado va escrito además del color: se entiende sin distinguir colores.
        // Lo preordenado ya suma a la vista (para no ver $0 con pedido), pero aparte: se cobra hasta confirmarlo.
        const QString unconfirmed = t.pendingTotal > 0 ? QObject::tr("tables_confirm").arg(t.pendingTotal, 0, 'f', 2) : QString();
        const QString text = t.waiting ? QObject::tr("tables_waiting_waiter").arg(t.name).arg(t.pendingTotal, 0, 'f', 2) + unconfirmed
                             : t.sessionId < 0 ? QObject::tr("tables_free_seats").arg(t.name).arg(t.seats)
                             : t.joinedToId >= 0 ? QObject::tr("tables_joined").arg(t.name, t.joinedToName)
                             : QObject::tr("tables_tile").arg(t.name, service ? QObject::tr("tables_asks_service") : t.status == "cuenta" ? QObject::tr("tables_asks_bill") : QObject::tr("tables_occupied"),
                                                                   t.waiterName).arg(t.guests).arg(t.seats).arg(t.total + t.pendingTotal, 0, 'f', 2) + unconfirmed;
        // Con texto blanco encima (el amarillo, oscuro): contraste mínimo 4.5:1.
        const QString color = t.waiting ? "#1976d2" : service ? "#f9a825" : t.status == "cuenta" ? "#38853b" : t.sessionId >= 0 ? "#d32f2f" : "#757575";
        const QString style = QString("QPushButton { background: %1; color: %2; font-weight: bold; border-radius: 10px; }")
                                  .arg(color, service && !t.waiting ? "#1f2a24" : "white"); // texto oscuro sobre amarillo: se lee
        const QStringList chain = chains.value(t.joinedToId >= 0 ? t.joinedToId : t.id);
        const QString chainText = chain.isEmpty() ? QString() : "⛓ " + chain.join(" + ");
        // Solo se toca lo que cambió: sin parpadeo y sin perder el foco del teclado.
        if (btn->text() != text) btn->setText(text);
        if (btn->styleSheet() != style) btn->setStyleSheet(style);
        if (chainLabel->text() != chainText) {
            chainLabel->setText(chainText);
            chainLabel->setToolTip(chainText); // si la cadena es larga, completa aquí
        }
    }
}

void TablesWidget::onTableClicked(const DiningTable &clicked) {
    const auto table = RestaurantRepository::billTable(clicked.id); // pudo cambiar desde un teléfono
    if (!table) return refresh();
    if (table->sessionId < 0) assign(*table);
    else showBill(*table);
    refresh();
}

void TablesWidget::assign(const DiningTable &table) {
    QDialog dlg(this);
    dlg.setWindowTitle(table.name);
    auto *form = new QFormLayout(&dlg);
    auto *waiter = new QComboBox();
    waiter->setCursor(Qt::PointingHandCursor);
    QVector<User> waiters;
    for (const User &u : UserRepository::all())
        if (u.active && u.servesTables()) { // el admin es el dueño: no atiende mesas
            waiters.append(u);
            waiter->addItem(u.fullName);
        }
    auto *guests = new QSpinBox();
    guests->setCursor(Qt::PointingHandCursor);
    guests->setRange(1, table.seats);
    guests->setValue(qMin(2, table.seats));
    form->addRow(QObject::tr("tables_waiter"), waiter);
    form->addRow(QObject::tr("tables_guests_max").arg(table.seats), guests);
    // Mesa azul: el cliente ya pidió desde su teléfono; al asignarla le llega al mesero como preorden.
    QVector<TableItem> waiting;
    RestaurantRepository::parseOrder(QJsonDocument::fromJson(RestaurantRepository::waitingOrder(table.id).toUtf8()).array(), &waiting);
    QStringList waitingLines;
    for (const TableItem &it : waiting)
        waitingLines << QString("%1 × %2%3").arg(it.quantity).arg(it.title, it.note.isEmpty() ? "" : " (" + it.note + ")");
    if (!waitingLines.isEmpty()) {
        auto *order = new QLabel(waitingLines.join("\n"));
        order->setWordWrap(true);
        order->setTextFormat(Qt::PlainText); // lo escribió el cliente
        form->addRow(QObject::tr("tables_waiting_order"), order);
    }
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    buttons->addButton(QObject::tr("tables_assign_notify_kitchen"), QDialogButtonBox::AcceptRole);
    if (table.waiting) // también si ya no se puede leer (productos dados de baja): igual se puede descartar
        connect(buttons->addButton(QObject::tr("tables_discard_waiting_order"), QDialogButtonBox::ResetRole), &QPushButton::clicked, &dlg,
                [&dlg] { dlg.done(3); });
    QPushButton *remove = SessionManager::instance().currentUser().has(Perm::MesasAdmin)
                              ? buttons->addButton(QObject::tr("tables_remove"), QDialogButtonBox::DestructiveRole) : nullptr;
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (remove) connect(remove, &QPushButton::clicked, &dlg, [&dlg] { dlg.done(2); });
    form->addRow(buttons);

    const int result = dlg.exec();
    if (result == 3) {
        if (QMessageBox::question(this, table.name, QObject::tr("tables_discard_order_customer_placed_phone").arg(table.name))
                == QMessageBox::Yes &&
            !RestaurantRepository::setWaitingOrder(table.id, {}))
            QMessageBox::warning(this, table.name, QObject::tr("tables_could_not_discard_try_again"));
        return;
    }
    if (result == 2) {
        if (QMessageBox::question(this, QObject::tr("tables_remove"), QObject::tr("tables_remove_floor_plan").arg(table.name)) == QMessageBox::Yes &&
            Authorization::request(this, Perm::MesasAdmin, QObject::tr("tables_remove_table")) && !RestaurantRepository::removeTable(table.id))
            QMessageBox::warning(this, QObject::tr("tables_remove"), QObject::tr("tables_remove_failed"));
        return;
    }
    if (result != QDialog::Accepted) return;
    if (waiters.isEmpty())
        return void(QMessageBox::warning(this, table.name, QObject::tr("tables_no_waiters_create_users_waiter")));
    if (RestaurantRepository::open(table.id, waiters[waiter->currentIndex()], guests->value()) < 0) {
        QMessageBox::warning(this, table.name, QObject::tr("tables_table_no_longer_free_someone"));
        return;
    }
    if (const auto opened = RestaurantRepository::table(table.id); opened && !TicketPrinter::printKitchenOrder(*opened, {}))
        QMessageBox::warning(this, table.name, QObject::tr("tables_table_assigned_but_kitchen_notice"));
}

void TablesWidget::showBill(const DiningTable &table) {
    QDialog dlg(this);
    dlg.setWindowTitle(table.name);
    dlg.resize(460, 520);
    auto *layout = new QVBoxLayout(&dlg);
    QStringList joined;
    for (const DiningTable &t : RestaurantRepository::tables())
        if (t.joinedToId == table.id) joined << t.name;
    layout->addWidget(new QLabel(QObject::tr("tables_waiter_guests")
                                     .arg(table.name, joined.isEmpty() ? "" : " + " + joined.join(" + "),
                                          table.status == "cuenta" ? QObject::tr("tables_status_asks_bill") : QObject::tr("tables_status_occupied"), table.waiterName)
                                     .arg(table.guests)));
    // Lo que pidió el cliente desde el menú web.
    const QVector<TableRequest> requests = RestaurantRepository::requests(table.sessionId);
    QStringList pending;
    bool onlyPreorders = true;
    for (const TableRequest &r : requests) {
        if (r.kind == "preorden") {
            QStringList lines;
            for (const TableItem &it : r.lines) lines << QString("%1 × %2").arg(it.quantity, 0, 'g', 6).arg(it.title);
            pending << QObject::tr("tables_pre_order_waiter_confirms_phone") + lines.join(", ");
        } else if (r.kind == "cliente") {
            pending << QObject::tr("tables_regular_customer_waiter_confirms_phone") + r.note;
        } else {
            onlyPreorders = false;
            pending << (r.kind == "platos" ? QObject::tr("tables_clear_plates") : QObject::tr("tables_extras") + (r.note.isEmpty() ? QString() : ": " + r.note));
        }
    }
    QPushButton *attend = nullptr;
    if (!pending.isEmpty()) {
        auto *box = new QLabel(QObject::tr("tables_customer_asks") + pending.join("\n• "));
        box->setWordWrap(true);
        box->setStyleSheet("background: #fff3cd; color: #1f2a24; padding: 8px; border-radius: 6px;"); // amarillo en ambos temas
        layout->addWidget(box);
        if (!onlyPreorders) {
            attend = new QPushButton(QObject::tr("tables_mark_service_attended"));
            layout->addWidget(attend);
        }
    }
    layout->addWidget(new QLabel(QObject::tr("tables_split_hint")));
    const QVector<TableItem> items = RestaurantRepository::items(table.sessionId);
    auto *list = new QListWidget();
    QStringList diners; // quién pidió desde su teléfono, en el orden en que aparecen
    for (const TableItem &it : items) {
        if (!it.diner.isEmpty() && !diners.contains(it.diner)) diners << it.diner;
        auto *row = new QListWidgetItem(QObject::tr("tables_bill_line").arg(it.diner.isEmpty() ? QString() : "[" + it.diner + "]  ")
                                            .arg(it.quantity, 0, 'g', 6).arg(it.title)
                                            .arg(it.quantity * it.unitPrice, 0, 'f', 2).arg(it.note.isEmpty() ? "" : "\n     " + it.note));
        row->setFlags(row->flags() | Qt::ItemIsUserCheckable);
        row->setCheckState(Qt::Unchecked);
        list->addItem(row);
    }
    layout->addWidget(list, 1);
    if (!diners.isEmpty()) { // un botón por teléfono: marca solo lo suyo y se cobra con "Cobrar marcados"
        auto *byPhone = new QHBoxLayout();
        byPhone->addWidget(new QLabel(QObject::tr("tables_phone")));
        for (const QString &d : diners) {
            auto *b = new QPushButton(d);
            b->setToolTip(QObject::tr("tables_mark_what_ordered") + d + QObject::tr("tables_from_their_phone"));
            connect(b, &QPushButton::clicked, list, [list, items, d] {
                for (int i = 0; i < list->count(); ++i) list->item(i)->setCheckState(items[i].diner == d ? Qt::Checked : Qt::Unchecked);
            });
            byPhone->addWidget(b);
        }
        byPhone->addStretch();
        layout->addLayout(byPhone);
    }
    auto *total = new QLabel(QObject::tr("tables_charge").arg(table.total, 0, 'f', 2) +
                             (table.pendingTotal > 0 ? QObject::tr("tables_confirm_value").arg(table.pendingTotal, 0, 'f', 2) : QString()));
    QFont f = total->font(); f.setBold(true); f.setPointSize(14); total->setFont(f);
    layout->addWidget(total);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    QPushButton *all = buttons->addButton(QObject::tr("tables_charge_all"), QDialogButtonBox::AcceptRole);
    QPushButton *some = buttons->addButton(QObject::tr("tables_charge_marked"), QDialogButtonBox::ActionRole);
    QPushButton *join = buttons->addButton(QObject::tr("tables_join_table_more"), QDialogButtonBox::ActionRole);
    QPushButton *split = joined.isEmpty() ? nullptr : buttons->addButton(QObject::tr("tables_split_table_more"), QDialogButtonBox::ActionRole);
    // Sin consumo no hay nada que cobrar: se fueron, la mesa se libera.
    QPushButton *release = items.isEmpty() ? buttons->addButton(QObject::tr("tables_release"), QDialogButtonBox::ResetRole) : nullptr;
    all->setEnabled(!items.isEmpty());
    some->setEnabled(false);
    connect(list, &QListWidget::itemChanged, &dlg, [list, some] {
        bool any = false;
        for (int i = 0; i < list->count(); ++i) any = any || list->item(i)->checkState() == Qt::Checked;
        some->setEnabled(any);
    });
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    connect(some, &QPushButton::clicked, &dlg, [&dlg] { dlg.done(3); });
    connect(join, &QPushButton::clicked, &dlg, [&dlg] { dlg.done(4); });
    if (split) connect(split, &QPushButton::clicked, &dlg, [&dlg] { dlg.done(5); });
    if (attend) connect(attend, &QPushButton::clicked, &dlg, [&] {
        for (const TableRequest &r : requests)
            if (r.kind == "complementos" || r.kind == "platos") RestaurantRepository::resolveRequest(table.sessionId, r.id, SessionManager::instance().currentUser().id);
        dlg.done(QDialog::Rejected);
    });
    if (release) connect(release, &QPushButton::clicked, &dlg, [&dlg] { dlg.done(2); });
    layout->addWidget(buttons);

    const int result = dlg.exec();
    if (result == 2) RestaurantRepository::close(table.sessionId, -1);
    else if (result == 5) {
        bool ok;
        const QString pick = QInputDialog::getItem(this, QObject::tr("tables_split_table"),
                                                   QObject::tr("tables_table_split_off_becomes_free"),
                                                   joined, 0, false, &ok);
        for (const DiningTable &t : RestaurantRepository::tables())
            if (ok && t.name == pick && t.joinedToId == table.id && !RestaurantRepository::unjoin(t.id))
                QMessageBox::warning(this, QObject::tr("tables_split_table"), QObject::tr("tables_could_not_split_try_again"));
    }
    else if (result == QDialog::Accepted) emit chargeRequested(table, items);
    else if (result == 3) {
        QVector<TableItem> chosen;
        for (int i = 0; i < list->count(); ++i)
            if (list->item(i)->checkState() == Qt::Checked) chosen.append(items[i]);
        emit chargeRequested(table, chosen);
    } else if (result == 4) {
        QStringList names;
        QVector<int> ids;
        for (const DiningTable &t : RestaurantRepository::tables())
            if (t.id != table.id && t.joinedToId < 0) {
                names << (t.sessionId < 0 ? t.name + QObject::tr("tables_free") : QString("%1 (%2, $%3)").arg(t.name, t.waiterName).arg(t.total, 0, 'f', 2));
                ids << t.id;
            }
        if (ids.isEmpty()) return void(QMessageBox::information(this, QObject::tr("tables_join_table"), QObject::tr("tables_no_other_table_join")));
        bool ok;
        const QString pick = QInputDialog::getItem(this, QObject::tr("tables_join_table"),
                                                   QObject::tr("tables_table_joins_bill_moves_one").arg(table.name),
                                                   names, 0, false, &ok);
        if (ok && !RestaurantRepository::join(table.id, ids[names.indexOf(pick)]))
            QMessageBox::warning(this, QObject::tr("tables_join_table"), QObject::tr("tables_could_not_join_table_changed"));
    }
}
