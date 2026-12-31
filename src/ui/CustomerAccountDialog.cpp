#include "include/CustomerAccountDialog.h"
#include "include/Authorization.h"
#include "include/CashCutWidget.h"
#include "include/Theme.h"
#include "../database/include/CustomerRepository.h"
#include "../database/include/SaleRepository.h"
#include "../database/include/StoreConfigRepository.h"
#include "../services/include/SessionManager.h"
#include "../services/include/TelegramService.h"
#include "../services/include/TicketPrinter.h"
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

static QString money(double v) { return QString("$%1").arg(v, 0, 'f', 2); }

QString balanceText(double balance) {
    if (qAbs(balance) < 0.005) return "—";
    return (balance > 0 ? QObject::tr("credit_owes") : QObject::tr("credit_in_favor")).arg(qAbs(balance), 0, 'f', 2);
}

static QString kindText(const QString &kind) {
    if (kind == "fiado") return QObject::tr("credit_kind_sale");
    if (kind == "efectivo") return QObject::tr("credit_kind_cash");
    if (kind == "tarjeta") return QObject::tr("credit_paid_card");
    if (kind == "transferencia") return QObject::tr("credit_paid_transfer");
    if (kind == "devolucion") return QObject::tr("credit_kind_return");
    return QObject::tr("credit_kind_adjustment");
}

static QDoubleSpinBox *amountSpin(double min, double max, double value) {
    auto *spin = new QDoubleSpinBox();
    spin->setCursor(Qt::PointingHandCursor);
    spin->setDecimals(2);
    spin->setPrefix("$ ");
    spin->setRange(min, max);
    spin->setValue(value);
    spin->selectAll();
    return spin;
}

static QDialogButtonBox *okCancel(QDialog &dlg, const QString &ok) {
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(ok);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    return buttons;
}

static void takePayment(const Customer &customer, QWidget *parent) {
    // El dinero entra en el corte de esta caja: tiene que estar abierta.
    if (!SaleRepository::isDrawerOpen() && !CashCutWidget::openDrawer(parent)) return;
    QDialog dlg(parent);
    dlg.setWindowTitle(QObject::tr("credit_payment"));
    auto *form = new QFormLayout(&dlg);
    auto *amount = amountSpin(0.01, customer.balance, customer.balance);
    auto *method = new QComboBox();
    method->setCursor(Qt::PointingHandCursor);
    for (const char *kind : {"efectivo", "tarjeta", "transferencia"}) method->addItem(kindText(kind), kind);
    form->addRow(new QLabel(QObject::tr("credit_owes").arg(customer.balance, 0, 'f', 2)));
    form->addRow(QObject::tr("cut_amount"), amount);
    form->addRow(QObject::tr("credit_method"), method);
    form->addRow(okCancel(dlg, QObject::tr("credit_record_payment")));
    amount->setFocus();
    if (dlg.exec() != QDialog::Accepted) return;

    const User &me = SessionManager::instance().currentUser();
    const QString kind = method->currentData().toString();
    CashMovement cash;
    if (!CustomerRepository::pay(customer.id, amount->value(), kind, me, &cash))
        return void(QMessageBox::critical(parent, dlg.windowTitle(), QObject::tr("credit_could_not_record")));
    if (kind == "efectivo") {
        TelegramService::notifyCashMovement(cash);
        CashCutWidget::popDrawer(parent);
    }
    const Customer after = CustomerRepository::find(customer.id).value_or(customer);
    QMessageBox done(QMessageBox::Information, dlg.windowTitle(),
                     QObject::tr("credit_payment_recorded").arg(amount->value(), 0, 'f', 2).arg(after.balance, 0, 'f', 2), QMessageBox::Ok, parent);
    QPushButton *print = done.addButton(QObject::tr("common_print"), QMessageBox::ActionRole);
    done.setDefaultButton(print);
    done.setEscapeButton(QMessageBox::Ok);
    done.exec();
    if (done.clickedButton() == print)
        TicketPrinter::printCustomerPayment(after, amount->value(), method->currentText(), me.fullName, StoreConfigRepository::load(), parent);
}

static void adjustBalance(const Customer &customer, QWidget *parent) {
    if (!Authorization::request(parent, Perm::Clientes, QObject::tr("credit_adjust_of").arg(customer.name))) return;
    QDialog dlg(parent);
    dlg.setWindowTitle(QObject::tr("credit_adjust"));
    auto *form = new QFormLayout(&dlg);
    auto *hint = new QLabel(QObject::tr("credit_adjust_hint"));
    hint->setWordWrap(true);
    form->addRow(hint);
    auto *balance = amountSpin(-9999999, 9999999, customer.balance);
    auto *note = new QLineEdit();
    note->setMaxLength(200);
    form->addRow(QObject::tr("credit_should_owe"), balance);
    form->addRow(QObject::tr("common_reason"), note);
    form->addRow(okCancel(dlg, QObject::tr("credit_adjust")));
    balance->setFocus();
    if (dlg.exec() != QDialog::Accepted || qAbs(balance->value() - customer.balance) < 0.005) return;
    if (note->text().trimmed().isEmpty()) return void(QMessageBox::warning(parent, dlg.windowTitle(), QObject::tr("cut_enter_reason")));
    if (!CustomerRepository::adjust(customer.id, customer.balance, balance->value(), note->text().trimmed(), SessionManager::instance().currentUser()))
        QMessageBox::critical(parent, dlg.windowTitle(), QObject::tr("credit_could_not_record"));
}

void showCustomerAccount(int customerId, QWidget *parent) {
    QDialog dlg(parent);
    dlg.resize(760, 480);
    auto *layout = new QVBoxLayout(&dlg);
    auto *balance = new QLabel();
    balance->setObjectName("total");
    layout->addWidget(balance);
    auto *table = new QTableWidget(0, 5);
    table->setHorizontalHeaderLabels({QObject::tr("common_date"), QObject::tr("credit_movement"), QObject::tr("common_ticket"), QObject::tr("common_amount"),
                                      QObject::tr("credit_recorded_by")});
    table->setAccessibleName(QObject::tr("credit_account"));
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    table->verticalHeader()->hide();
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    layout->addWidget(table, 1);
    auto *row = new QHBoxLayout();
    auto *adjustBtn = new QPushButton(QObject::tr("credit_adjust"));
    adjustBtn->setAutoDefault(false);
    auto *closeBtn = new QPushButton(QObject::tr("sell_close"));
    closeBtn->setAutoDefault(false);
    auto *payBtn = new QPushButton(Theme::icon("cash-w"), QObject::tr("credit_record_payment"));
    payBtn->setObjectName("primary");
    const User &me = SessionManager::instance().currentUser();
    if (!me.has(Perm::Clientes)) adjustBtn->hide();
    if (!me.canSell()) payBtn->hide(); // como las entradas de efectivo
    row->addWidget(adjustBtn);
    row->addStretch();
    row->addWidget(closeBtn);
    row->addWidget(payBtn);
    layout->addLayout(row);

    Customer customer;
    const auto refresh = [&] {
        customer = CustomerRepository::find(customerId).value_or(Customer());
        dlg.setWindowTitle(QObject::tr("credit_account") + ": " + customer.name);
        balance->setText(customer.balance == 0 ? QObject::tr("credit_owes_nothing") : balanceText(customer.balance));
        payBtn->setEnabled(customer.balance > 0);
        const auto entries = CustomerRepository::account(customerId);
        table->setRowCount(entries.size());
        for (int i = 0; i < entries.size(); ++i) {
            const AccountEntry &e = entries[i];
            const QStringList cells{e.timestamp.toString("dd/MM/yyyy HH:mm"), e.note.isEmpty() ? kindText(e.kind) : kindText(e.kind) + ": " + e.note,
                                    e.saleId > 0 ? QString("#%1").arg(e.saleId) : QString(), (e.amount < 0 ? "-" : "+") + money(qAbs(e.amount)), e.userName};
            for (int c = 0; c < cells.size(); ++c) {
                auto *item = new QTableWidgetItem(cells[c]);
                if (c == 3) item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
                table->setItem(i, c, item);
            }
        }
    };
    QObject::connect(payBtn, &QPushButton::clicked, &dlg, [&] { takePayment(customer, &dlg); refresh(); });
    QObject::connect(adjustBtn, &QPushButton::clicked, &dlg, [&] { adjustBalance(customer, &dlg); refresh(); });
    QObject::connect(closeBtn, &QPushButton::clicked, &dlg, &QDialog::reject);
    refresh();
    dlg.exec();
}
