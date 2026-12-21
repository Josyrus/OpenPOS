#include "include/Theme.h"
#include "include/Authorization.h"
#include "include/CustomerWidget.h"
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
    m_numberEdit->setPlaceholderText(QObject::tr("Se asigna al guardar"));
    m_numberEdit->setReadOnly(true);
    m_numberEdit->setToolTip(QObject::tr("Segundos UNIX del alta. Con él y los últimos 4 dígitos de su teléfono se identifica en el menú web"));
    m_nameEdit = new QLineEdit();
    m_phoneEdit = new QLineEdit();
    m_phoneEdit->setPlaceholderText(QObject::tr("Ej. 555 123 4567"));
    m_emailEdit = new QLineEdit();
    m_emailEdit->setPlaceholderText(QObject::tr("Opcional"));
    m_rfcEdit = new QLineEdit();
    m_rfcEdit->setPlaceholderText(QObject::tr("Opcional, para facturar"));
    m_rfcEdit->setMaxLength(13);
    m_discountSpin = new QDoubleSpinBox();
    m_discountSpin->setCursor(Qt::PointingHandCursor);
    m_discountSpin->setRange(0, 100);
    m_discountSpin->setDecimals(1);
    m_discountSpin->setSuffix(" %");
    m_discountSpin->setToolTip(QObject::tr("Se descuenta de cada producto del ticket al elegir a este cliente en Ventas"));
    form->addRow(QObject::tr("No. de cliente:"), m_numberEdit);
    form->addRow(QObject::tr("Nombre:"), m_nameEdit);
    form->addRow(QObject::tr("Teléfono:"), m_phoneEdit);
    form->addRow(QObject::tr("Correo:"), m_emailEdit);
    form->addRow(QObject::tr("RFC:"), m_rfcEdit);
    form->addRow(QObject::tr("Descuento:"), m_discountSpin);
    layout->addLayout(form);

    auto *btnRow = new QHBoxLayout();
    auto *newBtn = new QPushButton(Theme::icon("plus"), QObject::tr("Nuevo"));
    auto *saveBtn = new QPushButton(Theme::icon("device-floppy-w"), QObject::tr("Guardar cliente"));
    saveBtn->setObjectName("primary");
    auto *deleteBtn = new QPushButton(Theme::icon("trash"), QObject::tr("Eliminar"));
    btnRow->addWidget(newBtn);
    btnRow->addStretch();
    Theme::makeDelete(deleteBtn, this);
    btnRow->addWidget(deleteBtn);
    btnRow->addWidget(saveBtn);
    const User &me = SessionManager::instance().currentUser();
    saveBtn->setVisible(me.has(Perm::Clientes));
    deleteBtn->setVisible(me.has(Perm::ClientesBorrar));
    layout->addLayout(btnRow);
    layout->addStretch();

    m_table = new QTableWidget(0, 6);
    m_table->setHorizontalHeaderLabels({"No.", QObject::tr("Nombre"), QObject::tr("Teléfono"), QObject::tr("Correo"), QObject::tr("RFC"), QObject::tr("Descuento")});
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
        m_modeLabel->setText(QObject::tr("Editando: ") + c.name);
    });

    clearForm();
    refreshTable();
}

void CustomerWidget::clearForm() {
    m_editingId = -1;
    for (QLineEdit *e : {m_numberEdit, m_nameEdit, m_phoneEdit, m_emailEdit, m_rfcEdit}) e->clear();
    m_discountSpin->setValue(0);
    m_modeLabel->setText(QObject::tr("Nuevo cliente"));
    m_table->clearSelection();
    m_nameEdit->setFocus();
}

void CustomerWidget::onSave() {
    if (!Authorization::request(this, Perm::Clientes, QObject::tr("Guardar un cliente"))) return;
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
        QMessageBox::warning(this, QObject::tr("Revisa los datos"), error);
        return;
    }
    if (!CustomerRepository::save(c)) {
        QMessageBox::critical(this, QObject::tr("Error"), QObject::tr("No se pudo guardar el cliente."));
        return;
    }
    refreshTable();
    clearForm();
}

void CustomerWidget::onDelete() {
    if (!Authorization::request(this, Perm::ClientesBorrar, QObject::tr("Borrar un cliente"))) return;
    const int row = m_table->currentRow();
    if (row < 0 || row >= m_customers.size() || m_table->selectedItems().isEmpty()) return;
    const Customer c = m_customers[row];
    if (!Theme::confirmDelete(this, QObject::tr("Eliminar cliente"), QObject::tr("¿Eliminar a %1? No se puede deshacer.").arg(c.name)))
        return;
    if (!CustomerRepository::remove(c.id, SessionManager::instance().currentUser())) QMessageBox::critical(this, QObject::tr("Error"), QObject::tr("No se pudo eliminar el cliente."));
    refreshTable();
    clearForm();
}

void CustomerWidget::refreshTable() {
    m_customers = CustomerRepository::all();
    m_table->setRowCount(m_customers.size());
    for (int i = 0; i < m_customers.size(); ++i) {
        const Customer &c = m_customers[i];
        m_table->setItem(i, 0, new QTableWidgetItem(c.number));
        m_table->setItem(i, 1, new QTableWidgetItem(c.name));
        m_table->setItem(i, 2, new QTableWidgetItem(c.phone));
        m_table->setItem(i, 3, new QTableWidgetItem(c.email));
        m_table->setItem(i, 4, new QTableWidgetItem(c.rfc));
        m_table->setItem(i, 5, new QTableWidgetItem(QString::number(c.discount, 'g', 4) + " %"));
    }
}
