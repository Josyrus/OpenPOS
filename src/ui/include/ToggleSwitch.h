#pragma once
#include "Motion.h"
#include "Theme.h"
#include <QCheckBox>
#include <QPainter>
#include <QVariantAnimation>

// Casilla dibujada como interruptor (píldora con perilla) con los colores del tema.
class ToggleSwitch : public QCheckBox {
public:
    explicit ToggleSwitch(const QString &text) : QCheckBox(text) {
        m_slide.setDuration(160);
        m_slide.setEasingCurve(QEasingCurve::OutCubic);
        connect(&m_slide, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
            m_knob = v.toReal();
            update();
        });
    }
    QSize sizeHint() const override {
        return {TrackW + 10 + fontMetrics().horizontalAdvance(text()), qMax(TrackH, fontMetrics().height()) + 4};
    }

protected:
    bool hitButton(const QPoint &) const override { return true; } // clic en el texto también cambia
    void paintEvent(QPaintEvent *) override {
        // Aquí y no en toggled: con las señales bloqueadas (al cargar un producto) la perilla se quedaría en el lado viejo.
        if (const qreal target = isChecked() ? 1 : 0; target != m_target) {
            const bool first = m_target < 0;
            m_target = target;
            m_slide.stop();
            if (first || !Motion::enabled()) {
                m_knob = target;
            } else {
                m_slide.setStartValue(m_knob);
                m_slide.setEndValue(target);
                m_slide.start();
            }
        }
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF track(0, (height() - TrackH) / 2.0, TrackW, TrackH);
        p.setPen(Qt::NoPen);
        p.setBrush(Theme::color("border"));
        p.drawRoundedRect(track, TrackH / 2.0, TrackH / 2.0);
        p.setOpacity(m_knob);
        p.setBrush(Theme::color("accent"));
        p.drawRoundedRect(track, TrackH / 2.0, TrackH / 2.0);
        p.setOpacity(1);
        const qreal knob = TrackH - 6;
        p.setBrush(Qt::white);
        p.drawEllipse(QRectF(track.left() + 3 + m_knob * (TrackW - knob - 6), track.top() + 3, knob, knob));
        p.setPen(palette().color(isEnabled() ? QPalette::WindowText : QPalette::PlaceholderText));
        p.drawText(rect().adjusted(TrackW + 10, 0, 0, 0), Qt::AlignVCenter | Qt::AlignLeft, text());
        if (hasFocus()) {
            p.setPen(QPen(Theme::color("accent"), 1, Qt::DotLine));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(track.adjusted(-2, -2, 2, 2), TrackH / 2.0 + 2, TrackH / 2.0 + 2);
        }
    }

private:
    static constexpr int TrackW = 40, TrackH = 22;
    QVariantAnimation m_slide;
    qreal m_knob = 0, m_target = -1; // 0 apagado, 1 encendido; -1 = aún no se ha dibujado
};
