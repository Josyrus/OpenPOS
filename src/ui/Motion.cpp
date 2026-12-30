#include "include/Motion.h"
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPixmap>
#include <QSettings>
#include <QTimer>
#include <QVariantAnimation>
#include <QWidget>
#include <QtMath>

namespace {
constexpr int Duration = 200;

// La foto que se anima encima de la ventana. No recibe clics ni teclas, y se borra al terminar.
class Overlay : public QWidget {
public:
    Overlay(QWidget *window, const QRect &rect) : QWidget(window) {
        setObjectName("motionOverlay");
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setFocusPolicy(Qt::NoFocus);
        setGeometry(rect);
    }
    QPixmap still, moving;      // still: fija detrás; moving: la que se desvanece o se desliza
    QColor fill;                // en vez de moving, un color
    QPointF from, to;           // recorrido de moving
    qreal opacityTo = 1;

    void open() {
        show();
        raise();
    }

protected:
    void paintEvent(QPaintEvent *) override {
        // Empieza ya que se vio el primer cuadro: si no, lo que tarda en armarse la pantalla nueva se comería la animación.
        if (!m_started) {
            m_started = true;
            QTimer::singleShot(0, this, [this] { run(); });
        }
        QPainter p(this);
        if (!still.isNull()) p.drawPixmap(0, 0, still);
        p.setOpacity(1 + (opacityTo - 1) * m_progress);
        if (fill.isValid()) p.fillRect(rect(), fill);
        else p.drawPixmap(from + (to - from) * m_progress, moving);
    }

private:
    void run() {
        auto *animation = new QVariantAnimation(this);
        animation->setStartValue(0.0);
        animation->setEndValue(1.0);
        animation->setDuration(Duration);
        animation->setEasingCurve(QEasingCurve::OutCubic);
        connect(animation, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
            m_progress = v.toReal();
            update();
        });
        connect(animation, &QVariantAnimation::finished, this, &QObject::deleteLater);
        animation->start();
    }
    qreal m_progress = 0;
    bool m_started = false;
};

// La imagen que salta (Motion::fly): se mueve ella misma, sin cubrir la ventana.
class Flyer : public QWidget {
public:
    Flyer(QWidget *window, const QPixmap &image, const QRectF &from, const QRectF &to) : QWidget(window), m_image(image) {
        setObjectName("motionFlyer");
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setFocusPolicy(Qt::NoFocus);
        setGeometry(from.toRect());
        auto *animation = new QVariantAnimation(this);
        animation->setStartValue(0.0);
        animation->setEndValue(1.0);
        animation->setDuration(420);
        animation->setEasingCurve(QEasingCurve::InOutQuad);
        connect(animation, &QVariantAnimation::valueChanged, this, [this, from, to](const QVariant &v) {
            m_progress = v.toReal();
            const QSizeF size = from.size() + (to.size() - from.size()) * m_progress;
            QPointF center = from.center() + (to.center() - from.center()) * m_progress;
            center.ry() -= 90 * qSin(M_PI * m_progress); // el salto
            setGeometry(QRectF(center - QPointF(size.width() / 2, size.height() / 2), size).toRect());
            update();
        });
        connect(animation, &QVariantAnimation::finished, this, &QObject::deleteLater);
        show();
        raise();
        animation->start();
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        p.setOpacity(qMin(1.0, (1 - m_progress) * 4)); // al llegar se funde con el renglón
        QPainterPath shape;
        shape.addRoundedRect(rect(), 8, 8);
        p.setClipPath(shape);
        p.drawPixmap(rect(), m_image);
    }

private:
    QPixmap m_image;
    qreal m_progress = 0;
};

// Se quita la anterior si aún corría: dos cambios seguidos no se enciman, ni sale en la foto.
bool ready(QWidget *widget) {
    if (!Motion::enabled() || !widget->isVisible() || widget->window()->isMinimized()) return false;
    delete widget->window()->findChild<QWidget *>("motionOverlay", Qt::FindDirectChildrenOnly);
    return true;
}

QRect inWindow(const QWidget *widget) { return {widget->mapTo(widget->window(), QPoint()), widget->size()}; }

// De la ventana entera y no de widget->grab(): así trae el fondo, que en Glassmorfismo es una foto.
QPixmap cut(const QPixmap &window, const QRect &rect) {
    const qreal ratio = window.devicePixelRatio();
    return window.copy(QRectF(QPointF(rect.topLeft()) * ratio, QSizeF(rect.size()) * ratio).toRect());
}
} // namespace

bool Motion::enabled() { return QSettings().value("ui/animations", true).toBool(); }
void Motion::setEnabled(bool on) { QSettings().setValue("ui/animations", on); }

void Motion::fade(QWidget *widget) {
    if (!ready(widget)) return;
    const QRect rect = inWindow(widget);
    auto *overlay = new Overlay(widget->window(), rect);
    overlay->moving = cut(widget->window()->grab(), rect);
    overlay->opacityTo = 0;
    overlay->open();
}

void Motion::appear(QWidget *window) {
    if (!enabled()) return;
    auto *overlay = new Overlay(window, {0, 0, 4000, 4000}); // de sobra: la ventana aún puede acomodar su tamaño
    overlay->fill = window->palette().color(QPalette::Window);
    overlay->opacityTo = 0;
    overlay->open();
}

void Motion::setOpen(QWidget *panel, bool open, Qt::Edge from) {
    if (panel->isHidden() != open) return;
    QWidget *window = panel->window();
    if (!panel->parentWidget() || !ready(panel->parentWidget())) return panel->setVisible(open);
    const QPixmap before = window->grab();
    QRect rect = inWindow(panel);
    panel->setVisible(open);
    QPixmap after;
    if (open) {
        after = window->grab(); // también acomoda el panel: antes de esto no tiene su lugar
        rect = inWindow(panel);
    }
    const QPointF outside = from == Qt::LeftEdge ? QPointF(-rect.width(), 0) : QPointF(rect.width(), 0);
    auto *overlay = new Overlay(window, rect);
    if (open) overlay->still = cut(before, rect);
    overlay->moving = cut(open ? after : before, rect);
    (open ? overlay->from : overlay->to) = outside;
    overlay->open();
}

void Motion::fly(const QPixmap &image, QWidget *from, const QRect &fromRect, QWidget *to, const QRect &toRect) {
    QWidget *window = from->window();
    if (!enabled() || image.isNull() || !from->isVisible() || !to->isVisible() || to->window() != window || window->isMinimized()) return;
    new Flyer(window, image, QRect(from->mapTo(window, fromRect.topLeft()), fromRect.size()), QRect(to->mapTo(window, toRect.topLeft()), toRect.size()));
}
