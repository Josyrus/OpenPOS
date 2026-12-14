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
    auto *title = new QLabel("Mesas");
    QFont f = title->font(); f.setBold(true); f.setPointSize(13); title->setFont(f);
    top->addWidget(title);
    top->addStretch();
    top->addWidget(new QLabel("Gris: libre   ·   Rojo: ocupada   ·   Amarillo: pide servicio   ·   Verde: pide la cuenta"));
    if (SessionManager::instance().currentUser().canManageProducts()) {
        auto *add = new QPushButton(QIcon(":/icons/plus.svg"), "Agregar mesa");
        connect(add, &QPushButton::clicked, this, [this] {
            bool ok;
            const QString name = QInputDialog::getText(this, "Agregar mesa", "Nombre de la mesa:", QLineEdit::Normal,
                                                       QString("Mesa %1").arg(RestaurantRepository::tables().size() + 1), &ok);
            if (!ok || name.trimmed().isEmpty()) return;
            const int seats = QInputDialog::getInt(this, "Agregar mesa", "Sillas:", 4, 1, 50, 1, &ok);
            if (ok && !RestaurantRepository::addTable(name, seats)) QMessageBox::critical(this, "Error", "No se pudo agregar la mesa.");
            refresh();
        });
        top->addWidget(add);
        auto *qr = new QPushButton(QIcon(":/icons/device-mobile.svg"), "Imprimir QR de mesas");
        connect(qr, &QPushButton::clicked, this, [this] {
            const StoreConfig cfg = StoreConfigRepository::load();
            if (cfg.wifiSsid.isEmpty())
                return void(QMessageBox::information(this, "QR de mesas", "Primero escribe el wifi de clientes en Configuración de tienda."));
            const QVector<DiningTable> tables = RestaurantRepository::tables();
            QStringList urls;
            for (const DiningTable &t : tables) urls << MenuServer::tableUrl(t.id, RestaurantRepository::qrKey(t.id));
            if (!tables.isEmpty()) TicketPrinter::printTableCards(tables, urls, cfg, this);
        });
        top->addWidget(qr);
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
    timer->start(4000);
}

void TablesWidget::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    refresh();
}

void TablesWidget::refresh() {
    while (QLayoutItem *item = m_grid->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    const QVector<DiningTable> tables = RestaurantRepository::tables();
    // Mesas juntadas: la cadena se escribe debajo de cada una del grupo ("⛓ Mesa 1 + Mesa 2").
    QHash<int, QStringList> chains; // mesa con la cuenta -> nombres del grupo
    for (const DiningTable &t : tables)
        if (t.joinedToId >= 0) chains[t.joinedToId] << t.name;
    for (const DiningTable &t : tables)
        if (chains.contains(t.id)) chains[t.id].prepend(t.name);
    if (tables.isEmpty()) m_grid->addWidget(new QLabel("No hay mesas. Un gerente o administrador puede agregarlas."), 0, 0);
    for (int i = 0; i < tables.size(); ++i) {
        const DiningTable &t = tables[i];
        const bool service = t.pendingRequests > 0;
        // El estado va escrito además del color: se entiende sin distinguir colores.
        const QString text = t.sessionId < 0 ? QString("%1\nLibre · %2 sillas").arg(t.name).arg(t.seats)
                             : t.joinedToId >= 0 ? QString("%1\nUnida a %2").arg(t.name, t.joinedToName)
                             : QString("%1\n%2\n%3 · %4/%5\n$%6").arg(t.name, service ? "Pide servicio" : t.status == "cuenta" ? "Pide la cuenta" : "Ocupada",
                                                                   t.waiterName).arg(t.guests).arg(t.seats).arg(t.total, 0, 'f', 2);
        const QString color = service ? "#f9a825" : t.status == "cuenta" ? "#43a047" : t.sessionId >= 0 ? "#e53935" : "#9e9e9e";
        auto *btn = new QPushButton(text);
        btn->setFixedSize(CellWidth, 120); // todas iguales, con o sin mesero o cadena
        btn->setCursor(Qt::PointingHandCursor);
        btn->setStyleSheet(QString("QPushButton { background: %1; color: %2; font-weight: bold; border-radius: 10px; }")
                               .arg(color, service ? "#1f2a24" : "white")); // texto oscuro sobre amarillo: se lee
        connect(btn, &QPushButton::clicked, this, [this, t] { onTableClicked(t); });
        auto *cell = new QWidget();
        auto *cellLayout = new QVBoxLayout(cell);
        cellLayout->setContentsMargins(0, 0, 0, 0);
        cellLayout->addWidget(btn);
        const QStringList chain = chains.value(t.joinedToId >= 0 ? t.joinedToId : t.id);
        auto *chainLabel = new QLabel(chain.isEmpty() ? QString() : "⛓ " + chain.join(" + "));
        chainLabel->setWordWrap(true);
        chainLabel->setFixedSize(CellWidth, chainLabel->fontMetrics().lineSpacing() * 2); // dos renglones aunque esté vacía
        chainLabel->setToolTip(chainLabel->text()); // si la cadena es larga, completa aquí
        cellLayout->addWidget(chainLabel);
        m_grid->addWidget(cell, i / Columns, i % Columns);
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
    QVector<User> waiters;
    for (const User &u : UserRepository::all())
        if (u.active && (u.isMesero() || u.isGerente())) { // el admin es el dueño: no atiende mesas
            waiters.append(u);
            waiter->addItem(u.fullName);
        }
    auto *guests = new QSpinBox();
    guests->setRange(1, table.seats);
    guests->setValue(qMin(2, table.seats));
    form->addRow("Mesero:", waiter);
    form->addRow(QString("Comensales (máx. %1):").arg(table.seats), guests);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    buttons->addButton("Asignar y avisar a cocina", QDialogButtonBox::AcceptRole);
    QPushButton *remove = SessionManager::instance().currentUser().canManageProducts()
                              ? buttons->addButton("Quitar mesa", QDialogButtonBox::DestructiveRole) : nullptr;
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (remove) connect(remove, &QPushButton::clicked, &dlg, [&dlg] { dlg.done(2); });
    form->addRow(buttons);

    const int result = dlg.exec();
    if (result == 2) {
        if (QMessageBox::question(this, "Quitar mesa", QString("¿Quitar %1 del plano?").arg(table.name)) == QMessageBox::Yes &&
            !RestaurantRepository::removeTable(table.id))
            QMessageBox::warning(this, "Quitar mesa", "No se pudo quitar: la mesa está ocupada.");
        return;
    }
    if (result != QDialog::Accepted) return;
    if (waiters.isEmpty())
        return void(QMessageBox::warning(this, table.name, "No hay meseros: crea usuarios con rol Mesero en Usuarios."));
    if (RestaurantRepository::open(table.id, waiters[waiter->currentIndex()], guests->value()) < 0) {
        QMessageBox::warning(this, table.name, "La mesa ya no está libre: alguien la abrió desde un teléfono.");
        return;
    }
    if (const auto opened = RestaurantRepository::table(table.id); opened && !TicketPrinter::printKitchenOrder(*opened, {}))
        QMessageBox::warning(this, table.name, "Mesa asignada, pero no se pudo imprimir el aviso a cocina.");
}

void TablesWidget::showBill(const DiningTable &table) {
    QDialog dlg(this);
    dlg.setWindowTitle(table.name);
    dlg.resize(460, 520);
    auto *layout = new QVBoxLayout(&dlg);
    QStringList joined;
    for (const DiningTable &t : RestaurantRepository::tables())
        if (t.joinedToId == table.id) joined << t.name;
    layout->addWidget(new QLabel(QString("%1%2 · %3\nMesero: %4 · %5 comensales")
                                     .arg(table.name, joined.isEmpty() ? "" : " + " + joined.join(" + "),
                                          table.status == "cuenta" ? "pide la cuenta" : "ocupada", table.waiterName)
                                     .arg(table.guests)));
    // Lo que pidió el cliente desde el menú web.
    const QVector<TableRequest> requests = RestaurantRepository::requests(table.sessionId);
    QStringList pending;
    bool onlyPreorders = true;
    for (const TableRequest &r : requests) {
        if (r.kind == "preorden") {
            QStringList lines;
            for (const TableItem &it : r.lines) lines << QString("%1 × %2").arg(it.quantity, 0, 'g', 6).arg(it.title);
            pending << "Preorden (la confirma el mesero en su teléfono): " + lines.join(", ");
        } else {
            onlyPreorders = false;
            pending << (r.kind == "platos" ? QString("Retirar platos") : "Complementos" + (r.note.isEmpty() ? QString() : ": " + r.note));
        }
    }
    QPushButton *attend = nullptr;
    if (!pending.isEmpty()) {
        auto *box = new QLabel("Pide el cliente:\n• " + pending.join("\n• "));
        box->setWordWrap(true);
        box->setStyleSheet("background: #fff3cd; padding: 8px; border-radius: 6px;");
        layout->addWidget(box);
        if (!onlyPreorders) {
            attend = new QPushButton("Marcar servicio atendido");
            layout->addWidget(attend);
        }
    }
    layout->addWidget(new QLabel("Cuenta separada: marca lo que paga esta persona."));
    const QVector<TableItem> items = RestaurantRepository::items(table.sessionId);
    auto *list = new QListWidget();
    for (const TableItem &it : items) {
        auto *row = new QListWidgetItem(QString("%1 x %2   $%3%4").arg(it.quantity, 0, 'g', 6).arg(it.title)
                                            .arg(it.quantity * it.unitPrice, 0, 'f', 2).arg(it.note.isEmpty() ? "" : "\n     " + it.note));
        row->setFlags(row->flags() | Qt::ItemIsUserCheckable);
        row->setCheckState(Qt::Unchecked);
        list->addItem(row);
    }
    layout->addWidget(list, 1);
    auto *total = new QLabel(QString("Por cobrar: $%1").arg(table.total, 0, 'f', 2));
    QFont f = total->font(); f.setBold(true); f.setPointSize(14); total->setFont(f);
    layout->addWidget(total);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    QPushButton *all = buttons->addButton("Cobrar todo", QDialogButtonBox::AcceptRole);
    QPushButton *some = buttons->addButton("Cobrar marcados", QDialogButtonBox::ActionRole);
    QPushButton *join = buttons->addButton("Juntar mesa…", QDialogButtonBox::ActionRole);
    QPushButton *split = joined.isEmpty() ? nullptr : buttons->addButton("Separar mesa…", QDialogButtonBox::ActionRole);
    // Sin consumo no hay nada que cobrar: se fueron, la mesa se libera.
    QPushButton *release = items.isEmpty() ? buttons->addButton("Liberar mesa", QDialogButtonBox::ResetRole) : nullptr;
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
            if (r.kind != "preorden") RestaurantRepository::resolveRequest(table.sessionId, r.id, SessionManager::instance().currentUser().id);
        dlg.done(QDialog::Rejected);
    });
    if (release) connect(release, &QPushButton::clicked, &dlg, [&dlg] { dlg.done(2); });
    layout->addWidget(buttons);

    const int result = dlg.exec();
    if (result == 2) RestaurantRepository::close(table.sessionId, -1);
    else if (result == 5) {
        bool ok;
        const QString pick = QInputDialog::getItem(this, "Separar mesa",
                                                   "¿Qué mesa se separa? Queda libre; lo que ya pidió sigue en esta cuenta.",
                                                   joined, 0, false, &ok);
        for (const DiningTable &t : RestaurantRepository::tables())
            if (ok && t.name == pick && t.joinedToId == table.id && !RestaurantRepository::unjoin(t.id))
                QMessageBox::warning(this, "Separar mesa", "No se pudo separar. Vuelve a intentar.");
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
                names << (t.sessionId < 0 ? t.name + " (libre)" : QString("%1 (%2, $%3)").arg(t.name, t.waiterName).arg(t.total, 0, 'f', 2));
                ids << t.id;
            }
        if (ids.isEmpty()) return void(QMessageBox::information(this, "Juntar mesa", "No hay otra mesa para juntar."));
        bool ok;
        const QString pick = QInputDialog::getItem(this, "Juntar mesa",
                                                   QString("¿Qué mesa se junta a %1? Su cuenta pasa a esta.").arg(table.name),
                                                   names, 0, false, &ok);
        if (ok && !RestaurantRepository::join(table.id, ids[names.indexOf(pick)]))
            QMessageBox::warning(this, "Juntar mesa", "No se pudo juntar: la mesa cambió. Vuelve a intentar.");
    }
}
