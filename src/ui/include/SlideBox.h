#pragma once
#include "Motion.h"
#include <QEvent>
#include <QVariantAnimation>
#include <QWidget>

// Guarda [content] detrás de lo que tiene arriba, y lo de abajo sube a ocupar su lugar. Va pegada a lo de arriba (sin espacio
// entre los dos): [gap] es la separación, y se cierra junto con lo demás.
class SlideBox : public QWidget {
public:
    SlideBox(QWidget *content, int gap) : m_content(content), m_gap(gap) {
        content->setParent(this);
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        m_slide.setDuration(500);
        m_slide.setEasingCurve(QEasingCurve::Linear);
        connect(&m_slide, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) { setShown(v.toReal()); });
    }
    void setOpen(bool open) {
        m_content->setEnabled(open); // al irse ya no se pulsa
        m_slide.stop();
        const qreal end = open ? 1 : 0;
        if (!isVisible() || !Motion::enabled() || m_shown == end) return setShown(end);
        m_slide.setKeyValues({{0.0, m_shown}, {0.4, m_shown}, {1.0, end}}); // espera a que termine Motion::fade, que lo taparía
        m_slide.start();
    }
    QSize sizeHint() const override { return {m_content->sizeHint().width(), qRound((m_content->sizeHint().height() + m_gap) * m_shown)}; }
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    bool event(QEvent *e) override {
        if (e->type() == QEvent::LayoutRequest) { // el contenido cambió de tamaño (otra letra u otro diseño)
            updateGeometry();
            place();
        }
        return QWidget::event(e);
    }
    void resizeEvent(QResizeEvent *) override { place(); }

private:
    void setShown(qreal shown) {
        m_shown = shown;
        m_content->setVisible(shown > 0);
        updateGeometry();
    }
    void place() { // pegado abajo: al achicarse la caja, se mete por arriba
        const int h = m_content->sizeHint().height();
        m_content->setGeometry(0, height() - h, width(), h);
    }
    QWidget *m_content;
    int m_gap;
    qreal m_shown = 1; // 0 escondido, 1 a la vista
    QVariantAnimation m_slide;
};
