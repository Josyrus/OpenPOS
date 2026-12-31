#include "include/Theme.h"
#include "include/Authorization.h"
#include "include/CustomerWidget.h"
#include "include/CustomerAccountDialog.h"
#include "../services/include/SessionManager.h"
#include "../database/include/CustomerRepository.h"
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

CustomerWidget::CustomerWidget(QWidget *parent) : QWidget(parent) {
    // Como Productos: formulario a la izquierda y tabla a la derecha, para que los campos no se estiren a todo lo ancho.
    auto *mainLayout = new QHBoxLayout(this);
    auto *layout = new QVBoxLayout();
    mainLayout->addLayout(layout, 1);

    m_modeLabel = new QLabel();
    m_modeLabel->setObjectName("panelTitle");
    layout->addWidget(m_modeLabel);

    auto *form = new QFormLayout();
    form->setHorizontalSpacing(14);
    form->setVerticalSpacing(10);
    m_numberEdit = new QLineEdit();
    m_numberEdit->setPlaceholderText(QObject::tr("customers_assigned_saved"));
    m_numberEdit->setReadOnly(true);
    m_numberEdit->setToolTip(QObject::tr("customers_unix_seconds_sign_up_last"));
    m_nameEdit = new QLineEdit();
    m_phoneEdit = new QLineEdit();
    m_phoneEdit->setPlaceholderText(QObject::tr("customers_phone_hint"));
    m_emailEdit = new QLineEdit();
    m_emailEdit->setPlaceholderText(QObject::tr("customers_optional"));
    m_rfcEdit = new QLineEdit();
    m_rfcEdit->setPlaceholderText(QObject::tr("customers_optional_invoicing"));
    m_rfcEdit->setMaxLength(13);
    m_discountSpin = new QDoubleSpinBox();
    m_discountSpin->setCursor(Qt::PointingHandCursor);
    m_discountSpin->setRange(0, 100);
    m_discountSpin->setDecimals(1);
    m_discountSpin->setSuffix(" %");
    m_discountSpin->setToolTip(QObject::tr("customers_discounted_each_product_ticket_customer"));
    form->addRow(QObject::tr("customers_customer_no"), m_numberEdit);
    form->addRow(QObject::tr("common_name_label"), m_nameEdit);
    form->addRow(QObject::tr("customers_phone"), m_phoneEdit);
    form->addRow(QObject::tr("customers_email_label"), m_emailEdit);
    form->addRow(QObject::tr("customers_tax_id_label"), m_rfcEdit);
    form->addRow(QObject::tr("common_discount"), m_discountSpin);
    layout->addLayout(form);

    auto *btnRow = new QHBoxLayout();
    auto *newBtn = new QPushButton(Theme::icon("plus"), QObject::tr("common_new"));
    auto *saveBtn = new QPushButton(Theme::icon("device-floppy-w"), QObject::tr("customers_save_customer"));
    saveBtn->setObjectName("primary");
    auto *deleteBtn = new QPushButton(Theme::icon("trash"), QObject::tr("common_delete"));
    btnRow->addWidget(newBtn);
    btnRow->addStretch();
    Theme::makeDelete(deleteBtn, this);
    btnRow->addWidget(deleteBtn);
    btnRow->addWidget(saveBtn);
    const User &me = SessionManager::instance().currentUser();
    if (!me.has(Perm::Clientes)) saveBtn->hide();
    if (!me.has(Perm::ClientesBorrar)) deleteBtn->hide();
    layout->addLayout(btnRow);
    auto *accountBtn = new QPushButton(Theme::icon("cash-register"), QObject::tr("credit_account"));
    accountBtn->setToolTip(QObject::tr("credit_account_hint"));
    layout->addWidget(accountBtn);
    m_owedLabel = new QLabel();
    layout->addWidget(m_owedLabel);
    layout->addStretch();

    m_table = new QTableWidget(0, 7);
    m_table->setHorizontalHeaderLabels({"No.", QObject::tr("common_name"), QObject::tr("common_phone"), QObject::tr("customers_email"), QObject::tr("customers_tax_id"), QObject::tr("sell_discount"), QObject::tr("credit_balance")});
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_table->verticalHeader()->hide();
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    mainLayout->addWidget(m_table, 2);

    connect(newBtn, &QPushButton::clicked, this, &CustomerWidget::clearForm);
    connect(saveBtn, &QPushButton::clicked, this, &CustomerWidget::onSave);
    connect(deleteBtn, &QPushButton::clicked, this, &CustomerWidget::onDelete);
    connect(accountBtn, &QPushButton::clicked, this, &CustomerWidget::onAccount);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, [this] {
        const int row = m_table->currentRow();
        if (row < 0 || row >= m_customers.size() || m_table->selectedItems().isEmpty()) return;
        const Customer &c = m_customers[row];
        m_editingId = c.id;
        m_numberEdit->setText(c.number);
        m_nameEdit->setText(c.name);
        m_phoneEdit->setText(c.phone);
        m_emailEdit->setText(c.email);
        m_rfcEdit->setText(c.rfc);
        m_discountSpin->setValue(c.discount);
        m_modeLabel->setText(QObject::tr("common_editing") + c.name);
    });

    clearForm();
    refreshTable();
}

void CustomerWidget::clearForm() {
    m_editingId = -1;
    for (QLineEdit *e : {m_numberEdit, m_nameEdit, m_phoneEdit, m_emailEdit, m_rfcEdit}) e->clear();
    m_discountSpin->setValue(0);
    m_modeLabel->setText(QObject::tr("customers_new_customer"));
    m_table->clearSelection();
    m_nameEdit->setFocus();
}

void CustomerWidget::onSave() {
    if (!Authorization::request(this, Perm::Clientes, QObject::tr("customers_auth_save"))) return;
    Customer c;
    c.id = m_editingId;
    c.number = m_numberEdit->text();
    c.name = m_nameEdit->text();
    c.phone = m_phoneEdit->text();
    c.email = m_emailEdit->text();
    c.rfc = m_rfcEdit->text();
    c.discount = m_discountSpin->value();
    const QString error = CustomerRepository::validate(c);
    if (!error.isEmpty()) {
        QMessageBox::warning(this, QObject::tr("common_check_data"), error);
        return;
    }
    if (!CustomerRepository::save(c)) {
        QMessageBox::critical(this, QObject::tr("common_error"), QObject::tr("customers_could_not_save_customer"));
        return;
    }
    refreshTable();
    clearForm();
}

void CustomerWidget::onDelete() {
    if (!Authorization::request(this, Perm::ClientesBorrar, QObject::tr("customers_auth_delete"))) return;
    // El que está en el formulario, leído de nuevo: otra caja pudo fiarle o cobrarle.
    const auto found = m_editingId < 0 ? std::nullopt : CustomerRepository::find(m_editingId);
    if (!found) return;
    const Customer c = *found;
    if (c.balance != 0)
        return void(QMessageBox::warning(this, QObject::tr("customers_delete_customer"), QObject::tr("credit_delete_with_balance").arg(c.name, balanceText(c.balance))));
    if (!Theme::confirmDelete(this, QObject::tr("customers_delete_customer"), QObject::tr("customers_delete_cannot_undone").arg(c.name)))
        return;
    if (!CustomerRepository::remove(c.id, SessionManager::instance().currentUser())) QMessageBox::critical(this, QObject::tr("common_error"), QObject::tr("customers_could_not_delete_customer"));
    refreshTable();
    clearForm();
}

void CustomerWidget::onAccount() {
    if (m_editingId < 0) return void(QMessageBox::information(this, QObject::tr("credit_account"), QObject::tr("credit_choose_customer_table")));
    showCustomerAccount(m_editingId, this);
    refreshTable();
}

void CustomerWidget::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    refreshTable(); // en Ventas o en el corte pudo cambiar un saldo
}

void CustomerWidget::refreshTable() {
    m_customers = CustomerRepository::all();
    double owed = 0;
    for (const Customer &c : std::as_const(m_customers)) owed += qMax(0.0, c.balance);
    m_owedLabel->setText(QObject::tr("credit_total_owed").arg(owed, 0, 'f', 2));
    m_table->setRowCount(m_customers.size());
    for (int i = 0; i < m_customers.size(); ++i) {
        const Customer &c = m_customers[i];
        m_table->setItem(i, 0, new QTableWidgetItem(c.number));
        m_table->setItem(i, 1, new QTableWidgetItem(c.name));
        m_table->setItem(i, 2, new QTableWidgetItem(c.phone));
        m_table->setItem(i, 3, new QTableWidgetItem(c.email));
        m_table->setItem(i, 4, new QTableWidgetItem(c.rfc));
        m_table->setItem(i, 5, new QTableWidgetItem(QString::number(c.discount, 'g', 4) + " %"));
        auto *balance = new QTableWidgetItem(balanceText(c.balance));
        if (c.balance > 0) balance->setForeground(Theme::color("danger"));
        m_table->setItem(i, 6, balance);
    }
}
