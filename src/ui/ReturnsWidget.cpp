#include "include/Theme.h"
#include "include/Authorization.h"
#include "include/ReturnsWidget.h"
#include "../database/include/ProductRepository.h"
#include "../database/include/SaleRepository.h"
#include "../services/include/SessionManager.h"
#include "../services/include/TelegramService.h"
#include <QVBoxLayout>
#include <QFormLayout>
#include <QLineEdit>
#include <QTextEdit>
#include <QDoubleSpinBox>
#include <QPushButton>
#include <QTableWidget>
#include <QHeaderView>
#include <QMessageBox>
#include <QLabel>
#include <QKeyEvent>

ReturnsWidget::ReturnsWidget(QWidget *parent) : QWidget(parent) {
    auto *layout = new QVBoxLayout(this);

    auto *title = new QLabel(QObject::tr("Registrar devolución"));
    QFont f = title->font(); f.setBold(true); f.setPointSize(13); title->setFont(f);
    layout->addWidget(title);

    auto *form = new QFormLayout();
    m_barcodeEdit = new QLineEdit();
    m_barcodeEdit->setPlaceholderText(QObject::tr("Escanea el producto devuelto y presiona Enter"));
    m_saleIdEdit = new QLineEdit();
    m_saleIdEdit->setPlaceholderText(QObject::tr("Número de venta del ticket original"));
    m_quantitySpin = new QDoubleSpinBox();
    m_quantitySpin->setCursor(Qt::PointingHandCursor);
    m_quantitySpin->setRange(0.001, 100000);
    m_quantitySpin->setDecimals(3);
    m_quantitySpin->setValue(1.0);
    m_reasonEdit = new QTextEdit();
    m_reasonEdit->setPlaceholderText(QObject::tr("Motivo de la devolución..."));
    m_reasonEdit->setMaximumHeight(80);

    m_productLabel = new QLabel();
    // El producto encontrado va junto al código: en su propio renglón dejaba un hueco mientras está vacío.
    auto *barcodeRow = new QHBoxLayout();
    barcodeRow->addWidget(m_barcodeEdit, 1);
    barcodeRow->addWidget(m_productLabel);
    m_productLabel->hide(); // vacío no ocupa lugar: el campo llega al borde como los demás
    form->addRow(QObject::tr("Código de barras:"), barcodeRow);
    form->addRow(QObject::tr("No. de venta:"), m_saleIdEdit);
    form->addRow(QObject::tr("Cantidad:"), m_quantitySpin);
    form->addRow(QObject::tr("Motivo:"), m_reasonEdit);
    layout->addLayout(form);

    auto *registerBtn = new QPushButton(Theme::icon("receipt-refund-w"), QObject::tr("Registrar devolución y notificar al administrador (Ctrl+Enter)"));
    registerBtn->setObjectName("primary");
    registerBtn->setShortcut(QKeySequence("Ctrl+Return"));
    // Enter avanza al siguiente campo en vez de obligar a usar el mouse.
    connect(m_barcodeEdit, &QLineEdit::returnPressed, this, [this] {
        const auto product = ProductRepository::findByBarcode(m_barcodeEdit->text().trimmed());
        m_productLabel->show();
        m_productLabel->setText(product ? "✔ " + product->title : QObject::tr("✘ No existe un producto con ese código"));
        m_productLabel->setStyleSheet(QString("color: %1; font-weight: bold;").arg(Theme::color(product ? "accent-text" : "danger").name()));
        if (!product) { m_barcodeEdit->selectAll(); return; }
        m_quantitySpin->setFocus();
        m_quantitySpin->selectAll();
    });
    m_saleIdEdit->installEventFilter(this);
    m_quantitySpin->installEventFilter(this);
    layout->addWidget(registerBtn);
    connect(registerBtn, &QPushButton::clicked, this, &ReturnsWidget::onRegisterReturn);

    layout->addWidget(new QLabel(QObject::tr("Historial de devoluciones:")));
    m_historyTable = new QTableWidget(0, 5);
    m_historyTable->setHorizontalHeaderLabels({QObject::tr("Fecha"), QObject::tr("Producto"), QObject::tr("Cantidad"), QObject::tr("Vendedor"), QObject::tr("Notificado")});
    // Ancho al contenido medido una vez al llenarla: ResizeToContents volvía a medir la tabla con cada celda.
    m_historyTable->horizontalHeader()->setStretchLastSection(true);
    m_historyTable->verticalHeader()->hide();
    m_historyTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    layout->addWidget(m_historyTable, 1);

    refreshHistory();
}

void ReturnsWidget::onRegisterReturn() {
    QString barcode = m_barcodeEdit->text().trimmed();
    if (barcode.isEmpty()) {
        QMessageBox::warning(this, QObject::tr("Falta información"), QObject::tr("Ingresa el código de barras del producto."));
        return;
    }

    auto productOpt = ProductRepository::findByBarcode(barcode);
    if (!productOpt.has_value()) {
        QMessageBox::warning(this, QObject::tr("No encontrado"), QObject::tr("No existe un producto con ese código de barras."));
        return;
    }

    ReturnRecord ret;
    ret.saleId = m_saleIdEdit->text().trimmed().toInt();
    ret.productId = productOpt->id;
    ret.productTitle = productOpt->title;
    ret.quantity = m_quantitySpin->value();
    ret.reason = m_reasonEdit->toPlainText().trimmed();
    ret.userId = SessionManager::instance().currentUser().id;
    ret.sellerName = SessionManager::instance().currentUser().fullName;
    ret.timestamp = QDateTime::currentDateTime();

    QString error;
    QVector<ReturnRecord> rows;
    if (!SaleRepository::previewReturn(ret, &rows, &error))
        return void(QMessageBox::warning(this, QObject::tr("Devolución"), QObject::tr("No se registró la devolución: %1").arg(error)));
    if (rows.size() > 1) { // NxM de categoría: entran otros productos; que el cajero los tenga en la mano antes de registrar
        QStringList list;
        for (const ReturnRecord &r : rows) list << QString("• %1 ×%2").arg(r.productTitle).arg(r.quantity, 0, 'g', 6);
        if (QMessageBox::question(this, QObject::tr("Promoción completa"),
                                  QObject::tr("Ese producto entró en una promoción y se devuelve completa. Recibe todo esto:\n\n%1\n\n¿Lo tienes todo?")
                                      .arg(list.join("\n"))) != QMessageBox::Yes)
            return;
    }
    if (!Authorization::request(this, Perm::Devoluciones, QObject::tr("Registrar una devolución"))) return;
    if (!SaleRepository::createReturn(ret, &error, &rows))
        return void(QMessageBox::warning(this, QObject::tr("Devolución"), QObject::tr("No se registró la devolución: %1").arg(error)));

    double refund = 0;
    for (const ReturnRecord &r : rows) {
        TelegramService::notifyReturn(r);
        refund += r.refund;
    }
    QMessageBox::information(this, QObject::tr("Listo"), QObject::tr("Devolución registrada. El administrador ha sido notificado en su log.\n\n"
                                         "Reembolsa al cliente: $%1 (lo que pagó por esas piezas, con descuentos y vale).").arg(refund, 0, 'f', 2));
    m_barcodeEdit->clear();
    m_saleIdEdit->clear();
    m_reasonEdit->clear();
    m_quantitySpin->setValue(1.0);
    m_productLabel->clear();
    m_productLabel->hide();
    refreshHistory();
    m_barcodeEdit->setFocus();
}

bool ReturnsWidget::eventFilter(QObject *watched, QEvent *event) {
    if (event->type() == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent *>(event)->key();
        if ((key == Qt::Key_Return || key == Qt::Key_Enter) && !(static_cast<QKeyEvent *>(event)->modifiers() & Qt::ControlModifier)) {
            if (watched == m_saleIdEdit) { m_quantitySpin->setFocus(); m_quantitySpin->selectAll(); return true; }
            if (watched == m_quantitySpin) { m_reasonEdit->setFocus(); return true; }
        }
    }
    return QWidget::eventFilter(watched, event);
}

void ReturnsWidget::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    m_barcodeEdit->setFocus(); // F2 y a escanear
}

void ReturnsWidget::refreshHistory() {
    auto returns = SaleRepository::allReturns();
    m_historyTable->setRowCount(returns.size());
    for (int i = 0; i < returns.size(); ++i) {
        const auto &r = returns[i];
        m_historyTable->setItem(i, 0, new QTableWidgetItem(r.timestamp.toString("dd/MM/yyyy HH:mm")));
        m_historyTable->setItem(i, 1, new QTableWidgetItem(r.productTitle));
        m_historyTable->setItem(i, 2, new QTableWidgetItem(QString::number(r.quantity, 'f', 3)));
        m_historyTable->setItem(i, 3, new QTableWidgetItem(r.sellerName));
        m_historyTable->setItem(i, 4, new QTableWidgetItem(r.adminNotified ? QObject::tr("Sí") : QObject::tr("No")));
    }
    m_historyTable->resizeColumnsToContents();
}
