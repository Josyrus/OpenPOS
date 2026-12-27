#include "include/PointDialog.h"
#include "include/Authorization.h"
#include "include/CustomerDisplay.h"
#include "../database/include/DatabaseManager.h"
#include "../database/include/SaleRepository.h"
#include "../services/include/PointPayment.h"
#include <QDialog>
#include <QLabel>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QScopeGuard>
#include <QSettings>
#include <QTimer>
#include <QUuid>
#include <QVBoxLayout>

namespace {
// Esc y la X piden cancelar el cobro: la ventana no se cierra hasta saber si el cliente pagó.
class WaitDialog : public QDialog {
public:
    using QDialog::QDialog;
    std::function<void()> onCancel;
    void reject() override { onCancel(); }
};

QString stateText(PointPayment::State state) {
    switch (state) {
    case PointPayment::Sending: return QObject::tr("point_sending");
    case PointPayment::Waiting: return QObject::tr("point_waiting");
    case PointPayment::OnTerminal: return QObject::tr("point_on_terminal");
    case PointPayment::Offline: return QObject::tr("point_retrying");
    case PointPayment::Cancelling: return QObject::tr("point_cancelling");
    case PointPayment::CancelOnTerminal: return QObject::tr("point_cancel_on_terminal");
    }
    return {};
}

PointPayment::Outcome run(QWidget *parent, double amount, bool checking, const std::function<void(PointPayment &)> &begin, QString *error) {
    WaitDialog dlg(parent);
    dlg.setWindowTitle(QObject::tr("point_terminal"));
    dlg.setMinimumWidth(420);
    auto *layout = new QVBoxLayout(&dlg);
    auto *total = new QLabel(QString("$%1").arg(amount, 0, 'f', 2));
    QFont big = total->font();
    big.setPointSizeF(big.pointSizeF() * 1.8);
    big.setBold(true);
    total->setFont(big);
    total->setAlignment(Qt::AlignCenter);
    auto *text = new QLabel(checking ? QObject::tr("point_checking_previous") : stateText(PointPayment::Sending));
    text->setAlignment(Qt::AlignCenter);
    text->setWordWrap(true);
    auto *busy = new QProgressBar();
    busy->setRange(0, 0);
    busy->setTextVisible(false);
    auto *cancelBtn = new QPushButton(QObject::tr("point_cancel_charge"));
    cancelBtn->setAutoDefault(false); // Enter por descuido no cancela
    auto *leaveBtn = new QPushButton(QObject::tr("point_leave"));
    leaveBtn->setToolTip(QObject::tr("point_leave_hint"));
    leaveBtn->setAutoDefault(false);
    leaveBtn->hide();
    for (QWidget *w : {static_cast<QWidget *>(total), static_cast<QWidget *>(text), static_cast<QWidget *>(busy),
                       static_cast<QWidget *>(cancelBtn), static_cast<QWidget *>(leaveBtn)})
        layout->addWidget(w);

    PointPayment payment(PointDialog::token());
    PointPayment::Outcome outcome = PointPayment::Unknown;
    const auto offerLeave = [&dlg, leaveBtn] { QTimer::singleShot(10000, &dlg, [leaveBtn] { leaveBtn->show(); }); };
    dlg.onCancel = [&] {
        cancelBtn->setEnabled(false);
        offerLeave(); // si no se logra confirmar, que el cajero no se quede atorado
        payment.cancel();
    };
    QObject::connect(cancelBtn, &QPushButton::clicked, &dlg, &QDialog::reject);
    QObject::connect(leaveBtn, &QPushButton::clicked, &payment, &PointPayment::leave);
    QObject::connect(&payment, &PointPayment::stateChanged, &dlg, [&](PointPayment::State state) {
        if (!checking || state == PointPayment::Offline || state == PointPayment::CancelOnTerminal) text->setText(stateText(state));
        if (!checking && state == PointPayment::OnTerminal) CustomerDisplay::showTerminal(amount, QObject::tr("display_pay_on_terminal"));
    });
    QObject::connect(&payment, &PointPayment::finished, &dlg, [&](PointPayment::Outcome o, const QString &e) {
        outcome = o;
        *error = e;
        dlg.accept();
    });
    if (checking) {
        cancelBtn->hide(); // resume() ya cancela lo que nadie pagó
        offerLeave();
    }
    QTimer::singleShot(0, &payment, [&] { begin(payment); }); // ya con la ventana abierta
    dlg.exec();
    return outcome;
}

// El cobro que quedó sin venta. true = ya no hay nada pendiente, o se usó en esta venta (*used).
bool settlePending(QWidget *parent, double amount, Sale &sale, bool *used) {
    auto attempt = PointPayment::pending();
    if (!attempt) return true;
    if (SaleRepository::exists(attempt->key)) { // se cerró la app justo después de registrar la venta
        PointPayment::clear();
        return true;
    }
    if (attempt->reference.isEmpty()) {
        QString error;
        const auto outcome = run(parent, attempt->amount, true, [](PointPayment &p) { p.resume(); }, &error);
        if (outcome == PointPayment::NotPaid) return true;
        attempt = PointPayment::pending();
        if (!attempt) return true;
    }
    const bool paid = !attempt->reference.isEmpty();
    const QString when = attempt->startedAt.toString("dd/MM/yyyy HH:mm");
    QMessageBox ask(QMessageBox::Warning, QObject::tr("point_terminal"),
                    paid ? QObject::tr("point_paid_without_sale").arg(attempt->amount, 0, 'f', 2).arg(when, attempt->reference)
                         : QObject::tr("point_previous_unknown").arg(attempt->amount, 0, 'f', 2).arg(when),
                    QMessageBox::NoButton, parent);
    QPushButton *use = paid && qAbs(attempt->amount - amount) < 0.005 ? ask.addButton(QObject::tr("point_use_in_sale"), QMessageBox::AcceptRole) : nullptr;
    QPushButton *discard = ask.addButton(QObject::tr("point_already_solved"), QMessageBox::DestructiveRole);
    QPushButton *cancel = ask.addButton(QObject::tr("common_cancel"), QMessageBox::RejectRole);
    ask.setDefaultButton(cancel);
    ask.setEscapeButton(cancel);
    ask.exec();
    if (use && ask.clickedButton() == use) {
        sale.uuid = attempt->key;
        sale.cardReference = attempt->reference;
        return *used = true;
    }
    if (ask.clickedButton() == discard && Authorization::request(parent, Perm::Cancelar, QObject::tr("point_discard_action")))
        PointPayment::clear();
    return false; // también al descartar: el cajero vuelve a cobrar cuando esté listo
}
} // namespace

QString PointDialog::token() { return DatabaseManager::secret("mercadopago/token"); }
QString PointDialog::terminal() { return QSettings().value("mercadopago/terminal").toString(); }

bool PointDialog::charge(QWidget *parent, double amount, Sale &sale) {
    if (token().isEmpty()) {
        QMessageBox::warning(parent, QObject::tr("point_terminal"), QObject::tr("point_missing_token"));
        return false;
    }
    CustomerDisplay::showTerminal(amount, QObject::tr("display_one_moment"));
    const auto done = qScopeGuard([] { CustomerDisplay::endPayment(); });
    bool used = false;
    if (!settlePending(parent, amount, sale, &used)) return false;
    if (used) return true;

    sale.uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QString error;
    const auto outcome = run(parent, amount, false, [&](PointPayment &p) { p.start(sale.uuid, amount, terminal()); }, &error);
    if (outcome == PointPayment::Approved) {
        sale.cardReference = PointPayment::pending()->reference;
        return true;
    }
    sale.uuid.clear();
    // Al cliente, solo lo que le sirve: los detalles técnicos son para el cajero.
    CustomerDisplay::showError(outcome == PointPayment::NotPaid ? QObject::tr("display_payment_failed") : QObject::tr("display_payment_unknown"));
    QMessageBox::warning(parent, QObject::tr("point_terminal"),
                         outcome == PointPayment::NotPaid ? QObject::tr("point_not_charged").arg(error)
                                                          : QObject::tr("point_unknown").arg(amount, 0, 'f', 2));
    return false;
}
