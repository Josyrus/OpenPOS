#include "include/TransferDialog.h"
#include "include/CustomerDisplay.h"
#include "../services/include/BarcodeGenerator.h"
#include <QDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

bool confirmTransfer(QWidget *parent, double amount, const StoreConfig &cfg) {
    QDialog dlg(parent);
    dlg.setWindowTitle(QObject::tr("transfer_bank_transfer_payment"));
    auto *layout = new QHBoxLayout(&dlg);
    layout->setContentsMargins(24, 24, 24, 24);
    layout->setSpacing(24);

    auto *data = new QVBoxLayout();
    data->setSpacing(4);
    // Un dato: su nombre chico y debajo el valor grande, que se puede seleccionar para copiarlo.
    const auto addField = [data](const QString &name, const QString &value, const char *style) {
        if (value.isEmpty()) return;
        auto *caption = new QLabel(name);
        caption->setObjectName("hint");
        auto *text = new QLabel(value);
        text->setObjectName(style);
        text->setTextFormat(Qt::PlainText);
        text->setWordWrap(true);
        text->setTextInteractionFlags(Qt::TextSelectableByMouse);
        data->addWidget(caption);
        data->addWidget(text);
        data->addSpacing(12);
    };
    const auto addNote = [data](const QString &note) {
        auto *label = new QLabel(note);
        label->setWordWrap(true);
        data->addWidget(label);
        data->addSpacing(12);
    };
    int width = 440;
    addField(QObject::tr("transfer_amount_transfer"), QString("$%1").arg(amount, 0, 'f', 2), "total");
    addField(QObject::tr("common_clabe_interbank_account"), cfg.transferInfo, "panelTitle");
    addField(QObject::tr("common_account_holder"), cfg.transferHolder, "panelTitle");
    addField(QObject::tr("common_bank"), cfg.transferBank, "panelTitle");

    // El QR ocupa 2/3 del ancho; su lado es 2/3 de la ventana de la app, así el cliente lo escanea de lejos y siempre cabe.
    if (!cfg.codiPayload.isEmpty()) {
        const QSize app = parent->window()->size();
        const int side = qMax(260, qMin(app.width(), app.height()) * 2 / 3);
        auto *qr = new QLabel();
        qr->setPixmap(QPixmap::fromImage(BarcodeGenerator::qrCode(cfg.codiPayload)).scaled(side, side, Qt::KeepAspectRatio, Qt::FastTransformation));
        qr->setFixedSize(side, side);
        qr->setAccessibleName(QObject::tr("common_codi_qr"));
        layout->addWidget(qr, 0, Qt::AlignCenter);
        addNote(QObject::tr("transfer_scan_codi_qr_code_bank"));
        width = side * 3 / 2;
    } else if (cfg.transferInfo.isEmpty()) {
        addNote(QObject::tr("transfer_no_clabe_codi_qr_configured"));
    }
    data->addStretch();
    addNote(QObject::tr("transfer_confirm_bank_transfer_arrived"));
    auto *ok = new QPushButton(QObject::tr("transfer_received_enter"));
    ok->setObjectName("primary");
    ok->setDefault(true);
    auto *cancel = new QPushButton(QObject::tr("common_cancel_esc"));
    cancel->setAutoDefault(false);
    data->addWidget(ok);
    data->addWidget(cancel);
    layout->addLayout(data, 1);
    QObject::connect(ok, &QPushButton::clicked, &dlg, &QDialog::accept);
    QObject::connect(cancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    dlg.setFixedWidth(qMax(width, dlg.minimumSizeHint().width())); // con la app chica, los datos no se enciman al QR
    ok->setFocus();
    CustomerDisplay::showTransfer(amount, cfg);
    const bool received = dlg.exec() == QDialog::Accepted;
    if (received) CustomerDisplay::endPayment();
    else CustomerDisplay::showError(QObject::tr("display_transfer_not_confirmed"));
    return received;
}
