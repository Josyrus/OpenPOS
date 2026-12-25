#include "include/Theme.h"
#include "../services/include/ThemeFile.h"
#include <QApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QStandardPaths>
#include <QBuffer>
#include <QHash>
#include <QIconEngine>
#include <cmath>
#include <QImageReader>
#include <QPainter>
#include <QPalette>
#include <QRegularExpression>
#include <QSettings>
#include <QWidget>
#include <QDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QShortcut>
#include <QStyle>
#include <QToolButton>
#include <QToolTip>
#include <QVBoxLayout>

namespace {
// Neutros (fondos, bordes, texto) y rojo de error.
struct Base {
    bool dark;
    QColor window, surface, header, alt, border, fieldBorder, divider, text, muted, disabled, scroll, scrollHover, danger;
    QColor warning;                  // avisos amarillos: sale del acento (turn())
    QColor success, customer, order; // botones de cantidad, cliente y pedido: solo si los trae el tema personalizado
};
const Base Light{false, "#f4f6f5", "#ffffff", "#f7f9f8", "#fafcfb", "#e3e8e5", "#d3dbd6", "#eef1ef",
                 "#1f2a24", "#5b6a62", "#9aa59f", "#c9d2cc", "#a9b5ad", "#c62828", {}, {}, {}, {}};
const Base Dark{true, "#0f1311", "#181d1b", "#1f2522", "#1c2220", "#36403b", "#4a5650", "#262d29",
                "#f1f5f2", "#b4c2ba", "#6b7871", "#46514b", "#5d6a63", "#ef6f6f", {}, {}, {}, {}};

// El color va aparte de claro/oscuro: cualquiera sirve en los dos.
// warning: a cuántos grados del acento está el color de los avisos.
// Tríada: 120 y 240. Tétrada (cuadrado): dos de 90, 180 y 270; se evita el que cae en rojo (se confunde con Quitar).
struct Entry {
    const char *name;  // se guarda en la configuración: no se traduce
    const char *label; // clave del nombre en pantalla
    const char *accent;
    int warning;
};
// El primero es el de fábrica. Todo acento lleva texto blanco encima: contraste mínimo 4.5:1.
const Entry Themes[] = {
    {"Naranja", QT_TRANSLATE_NOOP("QObject", "theme_orange"), "#c05700", 180},
    {"Rojo", QT_TRANSLATE_NOOP("QObject", "theme_red"), "#d32f2f", 240},
    {"Verde", QT_TRANSLATE_NOOP("QObject", "theme_green"), "#38853b", 270},
    {"Verde azulado", QT_TRANSLATE_NOOP("QObject", "theme_teal"), "#0f766e", 240},
    {"Azul", QT_TRANSLATE_NOOP("QObject", "theme_blue"), "#1e5aa8", 180},
    {"Morado", QT_TRANSLATE_NOOP("QObject", "theme_purple"), "#5e35b1", 240},
    {"Vino", QT_TRANSLATE_NOOP("QObject", "theme_wine"), "#8e2443", 240},
    {"Grafito", QT_TRANSLATE_NOOP("QObject", "theme_graphite"), "#37474f", 180}};

QColor mix(const QColor &a, const QColor &b, double t) { // t de a sobre b
    return QColor::fromRgbF(a.redF() * t + b.redF() * (1 - t), a.greenF() * t + b.greenF() * (1 - t),
                            a.blueF() * t + b.blueF() * (1 - t));
}

// El acento con la luminancia relativa target (0 negro … 1 blanco), mismo tono y saturación.
// En oscuro todos los acentos quedan igual de visibles: 0.20 se ve sobre el fondo (4.5:1) y deja leer
// texto blanco encima (4.2:1). La app hace lo mismo (Color.kt, tone).
double luminance(const QColor &c) {
    auto f = [](double x) { return x <= 0.03928 ? x / 12.92 : std::pow((x + 0.055) / 1.055, 2.4); };
    return 0.2126 * f(c.redF()) + 0.7152 * f(c.greenF()) + 0.0722 * f(c.blueF());
}
QColor tone(const QColor &c, double target) {
    const float h = qMax(0.0f, c.hslHueF()), s = c.hslSaturationF();
    double lo = 0, hi = 1;
    for (int i = 0; i < 20; ++i) (luminance(QColor::fromHslF(h, s, (lo + hi) / 2)) < target ? lo : hi) = (lo + hi) / 2;
    return QColor::fromHslF(h, s, (lo + hi) / 2);
}

// El acento girado deg grados en el círculo de color, con la luminancia target (ver tone).
QColor turn(const QColor &c, int deg, double target) {
    const double h = std::fmod(qMax(0.0f, c.hslHueF()) + deg / 360.0, 1.0);
    return tone(QColor::fromHslF(h, c.hslSaturationF(), 0.5), target);
}

const Entry &find(const QString &name) {
    for (const Entry &e : Themes)
        if (name == e.name) return e;
    return Themes[0];
}

ThemeColors colorsOf(const Base &b, const QColor &accent) {
    return {accent, b.window, b.surface, b.text, b.muted, b.border, b.success, b.warning, b.danger, b.customer, b.order};
}

// El tema personalizado guardado (ya revisado al cargarlo; se vuelve a revisar por si alguien editó la configuración).
std::optional<ThemeFile> &customFile() {
    static std::optional<ThemeFile> file;
    static bool read = false;
    if (!read) {
        read = true;
        QString error;
        file = ThemeFile::parse(QSettings().value("ui/customTheme").toByteArray(), colorsOf(Light, Themes[0].accent), colorsOf(Dark, Themes[0].accent), &error);
    }
    return file;
}

QHash<QString, QColor> tokens(const QString &name) {
    Base b = Theme::dark() ? Dark : Light;
    const bool custom = name == Theme::Custom && customFile();
    QColor base = custom ? (b.dark ? customFile()->dark : customFile()->light).accent : QColor(find(name).accent);
    // Los avisos llevan otro color de la tríada o tétrada del acento, con texto oscuro (luminancia 0.40: 6:1).
    b.warning = turn(base, custom ? 240 : find(name).warning, 0.40);
    // Con un acento rojo, Cobrar y Eliminar se confundirían: Eliminar pasa a gris oscuro.
    const int gap = qAbs(base.hslHue() - b.danger.hslHue()) % 360;
    QColor remove = base.hslSaturation() > 100 && qMin(gap, 360 - gap) < 20 ? QColor("#4f5b62") : b.danger;
    if (custom) {
        // Lo que trae el archivo reemplaza a los neutros; los demás tonos salen de esos, como los de siempre.
        const ThemeColors c = ThemeFile::resolve(b.dark ? customFile()->dark : customFile()->light, colorsOf(b, base));
        const bool given = c.window != b.window || c.surface != b.surface || c.text != b.text || c.border != b.border;
        b.window = c.window; b.surface = c.surface; b.text = c.text; b.muted = c.muted; b.border = c.border;
        b.success = c.success; b.warning = c.warning;
        b.customer = c.customer; b.order = c.order;
        if (c.danger != b.danger) remove = b.danger = c.danger; // "eliminar" del archivo manda
        b.dark = b.window.lightness() < 128;
        if (given) {
            b.header = mix(b.surface, b.window, 0.6);
            b.alt = mix(b.surface, b.window, 0.7);
            b.fieldBorder = mix(b.text, b.border, 0.15);
            b.divider = mix(b.border, b.surface, 0.6);
            b.disabled = mix(b.muted, b.surface, 0.55);
            b.scroll = mix(b.text, b.border, 0.12);
            b.scrollHover = mix(b.text, b.border, 0.3);
        }
        base = c.accent;
    }
    const QColor accent = b.dark ? tone(base, 0.20) : base;
    // Los tonos del acento salen del propio acento: un tema nuevo es una línea en Themes.
    // Hover y texto del acento se separan del fondo: más oscuros sobre claro, más claros sobre oscuro.
    return {{"accent", accent},
            {"accent-hover", b.dark ? tone(accent, 0.26) : accent.darker(112)},
            {"accent-pressed", b.dark ? tone(accent, 0.15) : accent.darker(125)},
            {"accent-text", b.dark ? tone(accent, 0.50) : accent.darker(130)},
            // En oscuro, los tintes del acento más cargados: con 7 % no se distinguían del fondo.
            {"accent-softer", mix(accent, b.surface, b.dark ? 0.14 : 0.07)},
            {"accent-soft", mix(accent, b.surface, b.dark ? 0.22 : 0.12)},
            {"accent-pressed-bg", mix(accent, b.surface, b.dark ? 0.32 : 0.24)},
            {"selection", mix(accent, b.surface, b.dark ? 0.40 : 0.30)},
            {"selection-text", b.dark ? b.text : accent.darker(200)},
            {"danger", b.danger},
            {"delete", remove},
            {"delete-hover", remove.darker(112)},
            {"delete-pressed", remove.darker(125)},
            {"success", b.success},
            {"success-hover", b.success.darker(112)},
            {"success-pressed", b.success.darker(125)},
            {"customer", b.customer},
            {"customer-hover", b.customer.darker(112)},
            {"customer-pressed", b.customer.darker(125)},
            {"order", b.order},
            {"order-hover", b.order.darker(112)},
            {"order-pressed", b.order.darker(125)},
            {"warning", b.warning},
            {"warning-hover", b.warning.darker(108)},
            {"warning-pressed", b.warning.darker(118)},
            {"warning-text", QColor(ThemeFile::WarningText)},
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

// En Ventas solo llevan color Cobrar y lo que borra. Cantidad, descuento, cliente y pedido, solo si su dueño
// se lo puso en el tema personalizado.
bool tinted(const QString &kind) {
    if (kind == "danger") return true;
    if (Theme::current() != Theme::Custom || !customFile()) return false;
    const ThemeColors &c = Theme::dark() ? customFile()->dark : customFile()->light;
    return (kind == "success" ? c.success : kind == "warning" ? c.warning : kind == "customer" ? c.customer : c.order).isValid();
}
} // namespace

namespace {
// Ícono que se dibuja cada vez con el color de texto del tema vigente: al cambiar de tema basta con repintar.
class ThemedIconEngine : public QIconEngine {
public:
    explicit ThemedIconEngine(const QString &name, const QString &kind = {}) : m_name(name), m_kind(kind) {}
    QIconEngine *clone() const override { return new ThemedIconEngine(m_name, m_kind); }
    void paint(QPainter *painter, const QRect &rect, QIcon::Mode mode, QIcon::State state) override {
        painter->drawPixmap(rect, pixmap(rect.size() * painter->device()->devicePixelRatioF(), mode, state));
    }
    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State) override {
        const bool colored = !m_kind.isEmpty() && mode != QIcon::Disabled && tinted(m_kind); // como el texto de su botón
        const QColor ink = colored && m_kind != "warning" ? QColor(Qt::white)
                                                          : Theme::color(mode == QIcon::Disabled ? "disabled" : colored ? "warning-text" : "text");
        const QString key = QString("%1/%2x%3/%4").arg(m_name).arg(size.width()).arg(size.height()).arg(ink.name());
        if (const auto it = m_cache.constFind(key); it != m_cache.cend()) return *it;
        QFile file(":/icons/" + m_name + ".svg");
        QColor stroke = ink;
        if (!file.exists() && m_name.endsWith("-w")) { // sin versión blanca propia: la normal, en blanco
            file.setFileName(":/icons/" + m_name.chopped(2) + ".svg");
            stroke = Qt::white;
        }
        QByteArray svg = file.open(QFile::ReadOnly) ? file.readAll() : QByteArray();
        svg.replace("#3c4a42", stroke.name().toUtf8()); // los "-w" son blancos: no cambian
        QBuffer buffer(&svg);
        QImageReader reader(&buffer, "svg");
        reader.setScaledSize(size);
        return m_cache[key] = QPixmap::fromImage(reader.read());
    }
private:
    QString m_name, m_kind; // m_kind: el del botón (ver tint); vacío = un ícono suelto
    QHash<QString, QPixmap> m_cache;
};
} // namespace

QIcon Theme::icon(const QString &name) { return QIcon(new ThemedIconEngine(name)); }

void Theme::tint(QPushButton *button, const char *kind, const QString &iconName) {
    button->setIcon(QIcon(new ThemedIconEngine(iconName, kind)));
    button->setProperty("kind", kind); // propiedad y no objectName: el botón conserva su tamaño ("small", "cancel")
    button->setCursor(Qt::PointingHandCursor);
}

void Theme::makeDanger(QPushButton *button) {
    tint(button, "danger", "trash");
}

void Theme::makeDelete(QPushButton *button, QWidget *scope) {
    makeDanger(button);
    button->setToolTip(button->text() + " (" + QKeySequence(Qt::Key_Delete).toString(QKeySequence::NativeText) + ")");
    // Supr con el foco dentro de scope; un campo de texto se queda con su Supr (borrar letras).
    auto *shortcut = new QShortcut(QKeySequence(Qt::Key_Delete), scope);
    shortcut->setContext(Qt::WidgetWithChildrenShortcut);
    QObject::connect(shortcut, &QShortcut::activated, button, [button] { if (button->isVisible() && button->isEnabled()) button->click(); });
}

QWidget *Theme::help(const QString &brief, const QString &full) {
    auto *box = new QWidget();
    auto *row = new QHBoxLayout(box);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(4);
    auto *label = new QLabel(brief);
    label->setObjectName("hint");
    auto *more = new QToolButton();
    more->setObjectName("helpButton");
    more->setIcon(icon("info"));
    more->setIconSize(QSize(18, 18));
    more->setCursor(Qt::PointingHandCursor);
    more->setFocusPolicy(Qt::TabFocus); // con clic no quita el foco del campo del escáner
    more->setToolTip("<qt>" + full.toHtmlEscaped().replace("\n", "<br>") + "</qt>"); // con formato, Qt parte los renglones
    more->setAccessibleName(QObject::tr("common_more_information"));
    more->setAccessibleDescription(full);
    QObject::connect(more, &QToolButton::clicked, more, [more] { QToolTip::showText(more->mapToGlobal(QPoint(0, more->height())), more->toolTip(), more); });
    row->addWidget(label);
    row->addWidget(more);
    row->addStretch();
    return box;
}

QWidget *Theme::filterMark() {
    auto *mark = new QToolButton();
    mark->setObjectName("filterMark");
    mark->setIcon(icon("filter"));
    mark->setIconSize(QSize(18, 18));
    mark->setFocusPolicy(Qt::NoFocus);
    mark->setAttribute(Qt::WA_TransparentForMouseEvents); // solo señala: los filtros están a su lado
    mark->setAccessibleName(QObject::tr("common_filter"));
    return mark;
}

bool Theme::confirmDelete(QWidget *parent, const QString &title, const QString &text, const QString &action) {
    QDialog dlg(parent);
    dlg.setWindowTitle(title);
    dlg.setFixedWidth(460); // todas las advertencias del mismo tamaño
    auto *layout = new QVBoxLayout(&dlg);
    layout->setContentsMargins(22, 20, 22, 18);
    layout->setSpacing(16);
    auto *body = new QHBoxLayout();
    body->setSpacing(16);
    auto *warn = new QLabel();
    warn->setPixmap(dlg.style()->standardIcon(QStyle::SP_MessageBoxWarning).pixmap(40, 40));
    warn->setAlignment(Qt::AlignTop);
    auto *texts = new QVBoxLayout();
    auto *heading = new QLabel(title);
    QFont f = heading->font();
    f.setBold(true);
    f.setPointSizeF(f.pointSizeF() * 1.15);
    heading->setFont(f);
    auto *message = new QLabel(text);
    message->setWordWrap(true);
    texts->addWidget(heading);
    texts->addWidget(message);
    texts->addStretch();
    body->addWidget(warn);
    body->addLayout(texts, 1);
    layout->addLayout(body);
    auto *buttons = new QHBoxLayout();
    auto *cancel = new QPushButton(QObject::tr("common_cancel_esc"));
    auto *remove = new QPushButton(action.isEmpty() ? QObject::tr("common_delete") : action);
    makeDanger(remove);
    for (QPushButton *b : {cancel, remove}) b->setCursor(Qt::PointingHandCursor);
    cancel->setDefault(true); // Enter por descuido no borra; Esc cierra el diálogo y también cancela
    cancel->setFocus();
    buttons->addStretch();
    buttons->addWidget(cancel);
    buttons->addWidget(remove);
    layout->addLayout(buttons);
    QObject::connect(cancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    QObject::connect(remove, &QPushButton::clicked, &dlg, &QDialog::accept);
    return dlg.exec() == QDialog::Accepted;
}

const char *const Theme::Custom = "Personalizado";

QString Theme::label(const QString &name) { return name == Custom ? QObject::tr("theme_custom") : QObject::tr(find(name).label); }

QStringList Theme::names() {
    QStringList out;
    for (const Entry &e : Themes) out << e.name;
    if (customFile()) out << Custom;
    return out;
}

QString Theme::current() {
    const QString saved = QSettings().value("ui/theme").toString();
    return saved == Custom && customFile() ? QString(Custom) : find(saved).name;
}

QString Theme::customName() { return customFile() ? customFile()->name : QString(); }

QString Theme::loadCustom(const QString &path) {
    QFile f(path);
    if (!f.open(QFile::ReadOnly)) return QObject::tr("common_could_not_open_file");
    if (f.size() > ThemeFile::MaxBytes) return QObject::tr("theme_err_too_big");
    const QByteArray json = f.readAll();
    QString error;
    auto parsed = ThemeFile::parse(json, colorsOf(Light, Themes[0].accent), colorsOf(Dark, Themes[0].accent), &error);
    if (!parsed) return error;
    QSettings().setValue("ui/customTheme", json); // una copia: el archivo se puede borrar o mover
    customFile() = parsed;
    apply(Custom);
    return QString();
}

QByteArray Theme::posHeader() {
    const auto t = tokens(current());
    QByteArray h = t["accent"].name().toUtf8() + (t["window"].lightness() < 128 ? " 1" : " 0");
    if (current() == Custom) // las apps de antes solo leen las dos primeras partes
        for (const char *k : {"window", "surface", "text", "muted", "border"}) h += ' ' + t[k].name().toUtf8();
    return h;
}

// Antes "Oscuro" era un tema más (verde oscuro): sin "ui/dark" guardado se respeta. find() lo lee como el de fábrica.
bool Theme::dark() { QSettings s; return s.value("ui/dark", s.value("ui/theme").toString() == "Oscuro").toBool(); }

void Theme::setDark(bool on) {
    QSettings().setValue("ui/dark", on);
    apply(current());
}

QColor Theme::color(const QString &token, const QString &theme) { return tokens(theme).value(token); }

void Theme::apply(const QString &requested) {
    const QString name = requested == Custom && customFile() ? QString(Custom) : QString(find(requested).name);
    QSettings().setValue("ui/theme", name); // por computadora: cada caja puede tener el suyo
    const auto t = tokens(name);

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
    pal.setColor(QPalette::Link, t["accent-text"]);
    qApp->setPalette(pal);

    // Las flechas de style.qss (url(icons:…)) no pasan por Theme::icon: en el tema oscuro se usa una copia con trazo claro.
    QString iconDir = ":/icons";
    if (t["window"].lightness() < 128) { // modo oscuro, o tema personalizado de fondo oscuro
        iconDir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/icons-oscuro";
        QDir().mkpath(iconDir);
        for (QDirIterator it(":/icons", {"*.svg"}); it.hasNext();) {
            QFile in(it.next()), out(iconDir + "/" + it.fileInfo().fileName());
            if (in.open(QFile::ReadOnly) && out.open(QFile::WriteOnly))
                out.write(in.readAll().replace("#3c4a42", t["text"].name().toUtf8()));
        }
    }
    QDir::setSearchPaths("icons", {iconDir});

    // Ícono de las ventanas: el logo con el acento del tema.
    if (QFile logo(":/icon.svg"); logo.open(QFile::ReadOnly)) {
        QByteArray svg = logo.readAll().replace("#ef6c00", t["accent"].name().toUtf8());
        QIcon windowIcon;
        for (int size : {16, 32, 64, 256}) {
            QBuffer buffer(&svg);
            QImageReader reader(&buffer, "svg");
            reader.setScaledSize({size, size});
            windowIcon.addPixmap(QPixmap::fromImage(reader.read()));
        }
        qApp->setWindowIcon(windowIcon);
    }

    QFile qss(":/style.qss");
    if (!qss.open(QFile::ReadOnly)) return;
    QString css = QString::fromUtf8(qss.readAll());
    for (const QString kind : {"success", "warning", "customer", "order"}) // sin color propio, su regla no aplica: botón normal
        if (!tinted(kind)) css.replace("[kind=\"" + kind + "\"]", "[kind=\"" + kind + "-off\"]");
    for (auto it = t.begin(); it != t.end(); ++it) css.replace('@' + it.key() + '@', it.value().name());
    Q_ASSERT_X(!css.contains(QRegularExpression("@[a-z-]+@")), "Theme::apply", "ficha sin color en style.qss");
    qApp->setStyleSheet(css);
    for (QWidget *w : QApplication::allWidgets()) w->update(); // los íconos se repintan con el tema nuevo
}
