#include "include/Theme.h"
#include <QApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QStandardPaths>
#include <QBuffer>
#include <QHash>
#include <QIconEngine>
#include <QImageReader>
#include <QPainter>
#include <QPalette>
#include <QRegularExpression>
#include <QSettings>
#include <QWidget>

namespace {
// Neutros (fondos, bordes, texto) y rojo de error.
struct Base {
    bool dark;
    QColor window, surface, header, alt, border, fieldBorder, divider, text, muted, disabled, scroll, scrollHover, danger;
};
const Base Light{false, "#f4f6f5", "#ffffff", "#f7f9f8", "#fafcfb", "#e3e8e5", "#d3dbd6", "#eef1ef",
                 "#1f2a24", "#5b6a62", "#9aa59f", "#c9d2cc", "#a9b5ad", "#c62828"};
const Base Dark{true, "#141917", "#1d2320", "#242b27", "#212825", "#323b36", "#3f4a44", "#2a322e",
                "#e4eae6", "#9daba3", "#5f6b65", "#46514b", "#5d6a63", "#ef6f6f"};

struct Entry {
    const char *name;
    const char *accent;
    const Base *base;
};
const Entry Themes[] = {
    {"Verde", "#43a047", &Light},   {"Verde azulado", "#0f766e", &Light}, {"Azul", "#1e5aa8", &Light},
    {"Morado", "#5e35b1", &Light}, {"Vino", "#8e2443", &Light},          {"Grafito", "#37474f", &Light},
    {"Oscuro", "#43a047", &Dark}};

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
    // Hover y texto del acento se separan del fondo: más oscuros sobre claro, más claros sobre oscuro.
    auto away = [&](int amount) { return b.dark ? accent.lighter(amount) : accent.darker(amount); };
    return {{"accent", accent},
            {"accent-hover", away(112)},
            {"accent-pressed", b.dark ? accent.darker(115) : accent.darker(125)},
            {"accent-text", away(b.dark ? 150 : 130)},
            {"accent-softer", mix(accent, b.surface, 0.07)},
            {"accent-soft", mix(accent, b.surface, 0.12)},
            {"accent-pressed-bg", mix(accent, b.surface, 0.24)},
            {"selection", mix(accent, b.surface, 0.30)},
            {"selection-text", b.dark ? b.text : accent.darker(200)},
            {"danger", b.danger},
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

namespace {
// Ícono que se dibuja cada vez con el color de texto del tema vigente: al cambiar de tema basta con repintar.
class ThemedIconEngine : public QIconEngine {
public:
    explicit ThemedIconEngine(const QString &name) : m_name(name) {}
    QIconEngine *clone() const override { return new ThemedIconEngine(m_name); }
    void paint(QPainter *painter, const QRect &rect, QIcon::Mode mode, QIcon::State state) override {
        painter->drawPixmap(rect, pixmap(rect.size() * painter->device()->devicePixelRatioF(), mode, state));
    }
    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State) override {
        const QColor ink = Theme::color(mode == QIcon::Disabled ? "disabled" : "text");
        const QString key = QString("%1/%2x%3/%4").arg(m_name).arg(size.width()).arg(size.height()).arg(ink.name());
        if (const auto it = m_cache.constFind(key); it != m_cache.cend()) return *it;
        QFile file(":/icons/" + m_name + ".svg");
        QByteArray svg = file.open(QFile::ReadOnly) ? file.readAll() : QByteArray();
        svg.replace("#3c4a42", ink.name().toUtf8()); // los "-w" son blancos: no cambian
        QBuffer buffer(&svg);
        QImageReader reader(&buffer, "svg");
        reader.setScaledSize(size);
        return m_cache[key] = QPixmap::fromImage(reader.read());
    }
private:
    QString m_name;
    QHash<QString, QPixmap> m_cache;
};
} // namespace

QIcon Theme::icon(const QString &name) { return QIcon(new ThemedIconEngine(name)); }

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

    // Las flechas de style.qss (url(icons:…)) no pasan por Theme::icon: en el tema oscuro se usa una copia con trazo claro.
    QString iconDir = ":/icons";
    if (e.base->dark) {
        iconDir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/icons-oscuro";
        QDir().mkpath(iconDir);
        for (QDirIterator it(":/icons", {"*.svg"}); it.hasNext();) {
            QFile in(it.next()), out(iconDir + "/" + it.fileInfo().fileName());
            if (in.open(QFile::ReadOnly) && out.open(QFile::WriteOnly))
                out.write(in.readAll().replace("#3c4a42", t["text"].name().toUtf8()));
        }
    }
    QDir::setSearchPaths("icons", {iconDir});

    QFile qss(":/style.qss");
    if (!qss.open(QFile::ReadOnly)) return;
    QString css = QString::fromUtf8(qss.readAll());
    for (auto it = t.begin(); it != t.end(); ++it) css.replace('@' + it.key() + '@', it.value().name());
    Q_ASSERT_X(!css.contains(QRegularExpression("@[a-z-]+@")), "Theme::apply", "ficha sin color en style.qss");
    qApp->setStyleSheet(css);
    for (QWidget *w : QApplication::allWidgets()) w->update(); // los íconos se repintan con el tema nuevo
}
