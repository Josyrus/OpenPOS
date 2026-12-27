#include "include/CustomerDisplay.h"
#include "include/Theme.h"
#include "../models/Product.h"
#include "../services/include/BarcodeGenerator.h"
#include <QApplication>
#include <QImageReader>
#include <QPainter>
#include <QScreen>
#include <QSettings>
#include <QWindow>

static QString money(double amount) { return QString("$%1").arg(amount, 0, 'f', 2); }

// Texto a la altura pedida (px); si no cabe en el rectángulo se achica, hasta un tercio.
static void drawText(QPainter &p, const QRectF &r, int flags, double px, const QColor &color, const QString &text, bool bold = false) {
    QFont font = p.font();
    font.setBold(bold);
    for (double size = px;; size *= 0.92) {
        font.setPixelSize(qMax(1, int(size)));
        const QRectF used = QFontMetricsF(font).boundingRect(r, flags, text);
        if ((used.width() <= r.width() && used.height() <= r.height()) || size < px / 3) break;
    }
    p.setFont(font);
    p.setPen(color);
    p.drawText(r, flags, text);
}

CustomerDisplay::CustomerDisplay() {
    setWindowTitle(QObject::tr("display_title"));
    setAttribute(Qt::WA_ShowWithoutActivating);  // el foco se queda en el campo del escáner
    setAttribute(Qt::WA_QuitOnClose, false);     // al cerrar la ventana principal, el programa termina
    setMinimumSize(320, 200);
    m_back.setSingleShot(true);
    m_back.callOnTimeout(this, [this] { setPage(Ticket); });
    // Diferido: al desconectar un monitor, Qt mueve sus ventanas a otro después de avisar.
    connect(qApp, &QGuiApplication::screenAdded, this, [this] { place(); }, Qt::QueuedConnection);
    connect(qApp, &QGuiApplication::screenRemoved, this, [this] { place(); }, Qt::QueuedConnection);
}

CustomerDisplay &CustomerDisplay::instance() {
    static QPointer<CustomerDisplay> display = new CustomerDisplay();
    return *display;
}

void CustomerDisplay::open(QWidget *cashier, const QString &storeName) {
    CustomerDisplay &d = instance();
    d.m_cashier = cashier;
    d.m_storeName = storeName;
    if (QWindow *w = cashier->windowHandle()) connect(w, &QWindow::screenChanged, &d, [&d] { d.place(); });
    reload();
}

void CustomerDisplay::reload() {
    CustomerDisplay &d = instance();
    d.m_image = {};
    const QString path = QSettings().value("display/image").toString();
    if (QSettings().value("display/mode").toString() == "image" && !path.isEmpty()) {
        QImageReader reader(path);
        reader.setAutoTransform(true); // fotos del teléfono
        // Una foto de 50 megapixeles no se queda completa en memoria.
        if (const QSize size = reader.size(); size.width() > 1920 || size.height() > 1920) reader.setScaledSize(size.scaled(1920, 1920, Qt::KeepAspectRatio));
        d.m_image = reader.read();
    }
    d.place();
    d.update();
}

void CustomerDisplay::place() {
    QString where = QSettings().value("display/screen").toString(); // "", "window" o el nombre del monitor
    QScreen *target = nullptr;
    for (QScreen *s : QGuiApplication::screens())
        if (s->name() == where) target = s;
    if (!m_cashier || (where != "window" && (!target || target == m_cashier->screen()))) where.clear();
    if (where == m_where && isVisible() == !where.isEmpty()) return;
    m_where = where;
    hide();
    if (where.isEmpty()) return;
    setWindowFlags(target ? Qt::Window | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus : Qt::Window);
    if (target) {
        setScreen(target);
        setGeometry(target->geometry());
        showFullScreen();
    } else {
        resize(960, 540);
        showNormal();
    }
}

void CustomerDisplay::setPage(Page page, int seconds) {
    m_page = page;
    if (seconds > 0) m_back.start(seconds * 1000);
    else m_back.stop();
    update();
}

void CustomerDisplay::showTicket(const QVector<SaleItem> &items) {
    CustomerDisplay &d = instance();
    d.m_items = items;
    if (d.m_page == Thanks && !items.isEmpty()) d.setPage(Ticket);
    d.update();
}

void CustomerDisplay::showTransfer(double amount, const StoreConfig &cfg) {
    CustomerDisplay &d = instance();
    d.m_amount = amount;
    d.m_qr = cfg.codiPayload.isEmpty() ? QImage() : BarcodeGenerator::qrCode(cfg.codiPayload);
    d.m_fields = {{QObject::tr("common_clabe_interbank_account"), cfg.transferInfo},
                  {QObject::tr("common_account_holder"), cfg.transferHolder},
                  {QObject::tr("common_bank"), cfg.transferBank}};
    d.m_fields.removeIf([](const auto &f) { return f.second.isEmpty(); });
    d.setPage(Transfer);
}

void CustomerDisplay::showTerminal(double amount, const QString &text) {
    CustomerDisplay &d = instance();
    d.m_amount = amount;
    d.m_text = text;
    d.setPage(Terminal);
}

void CustomerDisplay::endPayment() {
    if (instance().m_page == Transfer || instance().m_page == Terminal) instance().setPage(Ticket);
}

void CustomerDisplay::showError(const QString &text) {
    instance().m_text = text;
    instance().setPage(Error, 12);
}

void CustomerDisplay::showThanks(double change) {
    CustomerDisplay &d = instance();
    d.m_amount = change;
    d.m_text = QSettings().value("display/thanks").toString();
    if (d.m_text.isEmpty()) d.m_text = QObject::tr("display_default_thanks");
    d.setPage(Thanks, 20);
}

void CustomerDisplay::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    p.fillRect(rect(), Theme::color("window"));
    const double u = qMin(width() / 160.0, height() / 90.0); // todo se mide en esto: se ve igual en cualquier monitor
    if (m_page == Ticket) paintTicket(p, u);
    else if (m_page == Transfer) paintTransfer(p, u);
    else paintMessage(p, u);
}

void CustomerDisplay::paintTicket(QPainter &p, double u) {
    const double w = width(), pad = 4 * u;
    const QRectF footer(0, height() - 18 * u, w, 18 * u);
    const QRectF body(pad, pad, w - 2 * pad, footer.top() - 2 * pad);
    QString welcome = QSettings().value("display/welcome").toString();
    if (welcome.isEmpty()) welcome = QObject::tr("display_default_welcome");
    double total = 0;
    for (const SaleItem &it : std::as_const(m_items)) total += it.subtotal();

    p.fillRect(footer, Theme::color("accent"));
    const QRectF bar = footer.adjusted(pad, 2 * u, -pad, -2 * u);
    if (m_items.isEmpty()) {
        drawText(p, bar, Qt::AlignCenter | Qt::TextWordWrap, 8 * u, Qt::white, welcome, true);
    } else {
        drawText(p, QRectF(bar.left(), bar.top(), bar.width() * 0.4, bar.height()), Qt::AlignLeft | Qt::AlignVCenter, 7 * u, Qt::white, QObject::tr("display_total"));
        drawText(p, QRectF(bar.left() + bar.width() * 0.4, bar.top(), bar.width() * 0.6, bar.height()), Qt::AlignRight | Qt::AlignVCenter, 13 * u, Qt::white, money(total), true);
    }

    if (!m_image.isNull()) {
        const QSizeF size = QSizeF(m_image.size()).scaled(QSizeF(w, footer.top()), Qt::KeepAspectRatio);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawImage(QRectF(QPointF((w - size.width()) / 2, (footer.top() - size.height()) / 2), size), m_image);
        return;
    }
    // Sin productos, o con "imagen y total" y la imagen borrada: solo el nombre de la tienda.
    if (m_items.isEmpty() || QSettings().value("display/mode").toString() == "image")
        return drawText(p, body, Qt::AlignCenter | Qt::TextWordWrap, 14 * u, Theme::color("text"), m_storeName, true);

    // Los más recientes abajo, a la vista: si no caben todos, los primeros se resumen en un renglón.
    const double row = 7.5 * u;
    const int fit = qMax(2, int(body.height() / row));
    const int hidden = m_items.size() > fit ? m_items.size() - fit + 1 : 0;
    double y = body.top();
    if (hidden > 0) {
        drawText(p, QRectF(body.left(), y, body.width(), row), Qt::AlignLeft | Qt::AlignVCenter, 4 * u, Theme::color("muted"), QObject::tr("display_more_before").arg(hidden));
        y += row;
    }
    const double qtyWidth = 22 * u, amountWidth = 32 * u;
    for (int i = hidden; i < m_items.size(); ++i, y += row) {
        const SaleItem &it = m_items[i];
        const QRectF title(body.left() + qtyWidth, y, body.width() - qtyWidth - amountWidth, row);
        const bool last = i == m_items.size() - 1;
        drawText(p, QRectF(body.left(), y, qtyWidth - 2 * u, row), Qt::AlignLeft | Qt::AlignVCenter, 4.5 * u, Theme::color("muted"), Product::quantityText(it.quantity, it.byWeight));
        QFont font = p.font();
        font.setPixelSize(qMax(1, int(4.8 * u)));
        font.setBold(last);
        const QString discount = it.discount > 0 ? QString("   −%1").arg(money(it.discount)) : QString();
        const QFontMetricsF fm(font);
        drawText(p, title, Qt::AlignLeft | Qt::AlignVCenter, 4.8 * u, Theme::color("text"),
                 fm.elidedText(it.title, Qt::ElideRight, title.width() - fm.horizontalAdvance(discount) - u) + discount, last);
        drawText(p, QRectF(title.right(), y, amountWidth, row), Qt::AlignRight | Qt::AlignVCenter, 4.8 * u, Theme::color("text"), money(it.subtotal()), last);
        p.fillRect(QRectF(body.left(), y + row - 1, body.width(), 1), Theme::color("border"));
    }
}

void CustomerDisplay::paintTransfer(QPainter &p, double u) {
    const double pad = 6 * u;
    QRectF data = QRectF(rect()).adjusted(pad, pad, -pad, -pad);
    if (!m_qr.isNull()) {
        const bool wide = width() >= height(); // en un monitor vertical, el QR va arriba
        const double side = qMin(wide ? data.height() : data.height() * 0.5, wide ? data.width() * 0.5 : data.width());
        const QRectF box(wide ? data.left() : data.center().x() - side / 2, wide ? data.center().y() - side / 2 : data.top(), side, side);
        p.fillRect(box, Qt::white); // también en modo oscuro: si no, la cámara no lo lee
        const double margin = side * 0.05;
        p.drawImage(box.adjusted(margin, margin, -margin, -margin), m_qr); // sin suavizar
        if (wide) data.setLeft(box.right() + pad);
        else data.setTop(box.bottom() + pad / 2);
    }
    const QString note = !m_qr.isNull()        ? QObject::tr("transfer_scan_codi_qr_code_bank")
                         : m_fields.isEmpty() ? QObject::tr("display_ask_for_account")
                                              : QObject::tr("display_transfer_to_account");
    // El monto vale por dos renglones; la nota, por uno.
    const double slot = data.height() / (m_fields.size() + 3);
    const auto field = [&](double top, double height, const QString &name, const QString &value, double px, const QColor &color) {
        drawText(p, QRectF(data.left(), top, data.width(), height * 0.3), Qt::AlignLeft | Qt::AlignBottom, 3.4 * u, Theme::color("muted"), name);
        drawText(p, QRectF(data.left(), top + height * 0.3, data.width(), height * 0.6), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextWordWrap, px, color, value, true);
    };
    field(data.top(), slot * 2, QObject::tr("transfer_amount_transfer"), money(m_amount), 13 * u, Theme::color("text"));
    for (int i = 0; i < m_fields.size(); ++i) field(data.top() + slot * (i + 2), slot, m_fields[i].first, m_fields[i].second, 5.5 * u, Theme::color("text"));
    drawText(p, QRectF(data.left(), data.bottom() - slot, data.width(), slot), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextWordWrap, 4 * u, Theme::color("text"), note);
}

void CustomerDisplay::paintMessage(QPainter &p, double u) {
    const QRectF area = QRectF(rect()).adjusted(10 * u, 8 * u, -10 * u, -8 * u);
    if (m_page == Error) { // borde y signo, no solo el color
        p.fillRect(QRectF(0, 0, width(), 4 * u), Theme::color("danger"));
        p.fillRect(QRectF(0, height() - 4 * u, width(), 4 * u), Theme::color("danger"));
        drawText(p, QRectF(area.left(), area.top(), area.width(), area.height() * 0.35), Qt::AlignCenter, 24 * u, Theme::color("danger"), "!", true);
        drawText(p, QRectF(area.left(), area.top() + area.height() * 0.35, area.width(), area.height() * 0.6), Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, 8 * u,
                 Theme::color("text"), m_text, true);
        return;
    }
    const bool thanks = m_page == Thanks;
    if (thanks) p.fillRect(rect(), Theme::color("accent"));
    const QColor color = thanks ? QColor(Qt::white) : Theme::color("text");
    const bool amount = !thanks || m_amount >= 0.005;
    const QRectF top(area.left(), area.top(), area.width(), area.height() * (amount ? 0.5 : 1));
    const QRectF bottom(area.left(), top.bottom(), area.width(), area.height() * 0.5);
    if (thanks) {
        drawText(p, top, Qt::AlignCenter | Qt::TextWordWrap, 11 * u, color, m_text, true);
        if (amount) drawText(p, bottom, Qt::AlignCenter, 9 * u, color, QObject::tr("display_change").arg(money(m_amount)));
    } else {
        drawText(p, top, Qt::AlignCenter, 20 * u, color, money(m_amount), true);
        drawText(p, bottom, Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, 8 * u, color, m_text);
    }
}
