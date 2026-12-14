#include "include/Theme.h"
#include <QApplication>
#include <QFile>
#include <QHash>
#include <QPalette>
#include <QRegularExpression>
#include <QSettings>

namespace {
// Neutros (fondos, bordes, texto). Un tema oscuro solo agrega otra tabla como esta.
struct Base {
    QColor window, surface, header, alt, border, fieldBorder, divider, text, muted, disabled, scroll, scrollHover;
};
const Base Light{"#f4f6f5", "#ffffff", "#f7f9f8", "#fafcfb", "#e3e8e5", "#d3dbd6", "#eef1ef",
                 "#1f2a24", "#5b6a62", "#9aa59f", "#c9d2cc", "#a9b5ad"};

struct Entry {
    const char *name;
    const char *accent;
    const Base *base;
};
const Entry Themes[] = {
    {"Verde", "#43a047", &Light},   {"Verde azulado", "#0f766e", &Light}, {"Azul", "#1e5aa8", &Light},
    {"Morado", "#5e35b1", &Light}, {"Vino", "#8e2443", &Light},          {"Grafito", "#37474f", &Light}};

QColor mix(const QColor &a, const QColor &b, double t) { // t de a sobre b
    return QColor::fromRgbF(a.redF() * t + b.redF() * (1 - t), a.greenF() * t + b.greenF() * (1 - t),
                            a.blueF() * t + b.blueF() * (1 - t));
}

const Entry &find(const QString &name) {
    for (const Entry &e : Themes)
        if (name == e.name) return e;
    return Themes[0];
}

QHash<QString, QColor> tokens(const Entry &e) {
    const Base &b = *e.base;
    const QColor accent(e.accent);
    // Los tonos del acento salen del propio acento: un tema nuevo es una línea en Themes.
    // shortcut: "más oscuro" para hover/texto solo sirve en temas claros; el oscuro necesitará lighter().
    return {{"accent", accent},
            {"accent-hover", accent.darker(112)},
            {"accent-pressed", accent.darker(125)},
            {"accent-text", accent.darker(130)},
            {"accent-softer", mix(accent, b.surface, 0.07)},
            {"accent-soft", mix(accent, b.surface, 0.12)},
            {"accent-pressed-bg", mix(accent, b.surface, 0.24)},
            {"selection", mix(accent, b.surface, 0.30)},
            {"selection-text", accent.darker(200)},
            {"window", b.window},
            {"surface", b.surface},
            {"header", b.header},
            {"alt", b.alt},
            {"border", b.border},
            {"field-border", b.fieldBorder},
            {"divider", b.divider},
            {"text", b.text},
            {"muted", b.muted},
            {"disabled", b.disabled},
            {"scroll", b.scroll},
            {"scroll-hover", b.scrollHover}};
}
} // namespace

QStringList Theme::names() {
    QStringList out;
    for (const Entry &e : Themes) out << e.name;
    return out;
}

QString Theme::current() { return find(QSettings().value("ui/theme").toString()).name; }

QColor Theme::color(const QString &token, const QString &theme) { return tokens(find(theme)).value(token); }

void Theme::apply(const QString &name) {
    const Entry &e = find(name);
    QSettings().setValue("ui/theme", QString(e.name)); // por computadora: cada caja puede tener el suyo
    const auto t = tokens(e);

    QPalette pal;
    pal.setColor(QPalette::Window, t["window"]);
    pal.setColor(QPalette::WindowText, t["text"]);
    pal.setColor(QPalette::Base, t["surface"]);
    pal.setColor(QPalette::AlternateBase, t["alt"]);
    pal.setColor(QPalette::Text, t["text"]);
    pal.setColor(QPalette::Button, t["surface"]);
    pal.setColor(QPalette::ButtonText, t["text"]);
    pal.setColor(QPalette::Highlight, t["accent"]);
    pal.setColor(QPalette::HighlightedText, Qt::white);
    pal.setColor(QPalette::ToolTipBase, t["surface"]);
    pal.setColor(QPalette::ToolTipText, t["text"]);
    pal.setColor(QPalette::PlaceholderText, t["muted"]);
    qApp->setPalette(pal);

    QFile qss(":/style.qss");
    if (!qss.open(QFile::ReadOnly)) return;
    QString css = QString::fromUtf8(qss.readAll());
    for (auto it = t.begin(); it != t.end(); ++it) css.replace('@' + it.key() + '@', it.value().name());
    Q_ASSERT_X(!css.contains(QRegularExpression("@[a-z-]+@")), "Theme::apply", "ficha sin color en style.qss");
    qApp->setStyleSheet(css);
}
