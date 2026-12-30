#include "include/Theme.h"
#include "../services/include/ThemeFile.h"
#include <QApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QStandardPaths>
#include <QBuffer>
#include <QAbstractItemView>
#include <QCalendarWidget>
#include <QCompleter>
#include <QCryptographicHash>
#include <QDebug>
#include <QDateTime>
#include <QFileInfo>
#include <QScreen>
#include <QHash>
#include <QIconEngine>
#include <cmath>
#include <QImageReader>
#include <QPainter>
#include <QPainterPath>
#include <qdrawutil.h>
#include <QPalette>
#include <QRegularExpression>
#include <QSettings>
#include <QWidget>
#include <QDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QProxyStyle>
#include <QPushButton>
#include <QShortcut>
#include <QStyle>
#include <QStyleOption>
#include <QStyledItemDelegate>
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

// Cambian la forma, no los colores del tema. bar: de dónde sale el color de la barra superior.
enum class Bar { Accent, Surface, Soft, Dark };
struct Design {
    const char *name;  // se guarda en la configuración: no se traduce. También es su archivo en resources/designs
    const char *label;
    Bar bar;
    int cardRadius;
};
// El primero es el de fábrica: style.qss tal cual, sin archivo propio.
const Design Designs[] = {
    {"clasico", QT_TRANSLATE_NOOP("QObject", "theme_design_classic"), Bar::Accent, 10},
    {"minimalista", QT_TRANSLATE_NOOP("QObject", "theme_design_minimal"), Bar::Surface, 6},
    {"suave", QT_TRANSLATE_NOOP("QObject", "theme_design_soft"), Bar::Soft, 16},
    {"profesional", QT_TRANSLATE_NOOP("QObject", "theme_design_professional"), Bar::Dark, 3},
    {"material", QT_TRANSLATE_NOOP("QObject", "theme_design_material"), Bar::Surface, 12},
    {"neumorfismo", QT_TRANSLATE_NOOP("QObject", "theme_design_neumorphism"), Bar::Surface, 8},
    {"cristal", QT_TRANSLATE_NOOP("QObject", "theme_design_glass"), Bar::Surface, 14}};

const Design &findDesign(const QString &name) {
    for (const Design &d : Designs)
        if (name == d.name) return d;
    return Designs[0];
}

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

QColor alpha(QColor c, double a) {
    c.setAlphaF(float(a));
    return c;
}

bool glass() { return Theme::design() == "cristal"; }
bool relief() { return Theme::design() == "neumorfismo"; }

QHash<QString, QColor> tokens(const QString &name) {
    Base b = Theme::dark() || glass() ? Dark : Light;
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
    if (relief()) { // el relieve solo se nota si todo es del tono del fondo, y ni blanco ni negro: caben la luz y la sombra
        if (!custom) b.window = QColor(b.dark ? "#2a302d" : "#e9eeeb");
        b.surface = b.window;
        b.header = mix(b.text, b.surface, 0.04);
        b.alt = mix(b.text, b.surface, 0.02);
        b.border = mix(b.text, b.surface, 0.12);
        b.fieldBorder = mix(b.text, b.surface, 0.20);
        b.divider = mix(b.text, b.surface, 0.08);
        b.scroll = mix(b.text, b.surface, 0.20);
        b.scrollHover = mix(b.text, b.surface, 0.35);
    }
    if (glass()) { // vidrio ahumado: siempre estos neutros; de un tema personalizado solo toma el acento
        b.window = "#151515"; b.surface = "#262626"; b.header = "#303030"; b.alt = "#2b2b2b"; b.border = "#4a4a4a";
        b.fieldBorder = "#6a6a6a"; b.divider = "#3a3a3a"; b.scroll = "#707070"; b.scrollHover = "#8a8a8a";
        b.text = "#ffffff"; b.muted = "#dcdcdc"; b.disabled = "#9a9a9a";
        if (remove == b.danger) remove = Light.danger; // el rojo de siempre: el claro del modo oscuro se pierde con texto blanco
        b.danger = tone(b.danger, 0.72);               // avisos escritos sobre la foto
        b.dark = true;
    }
    const QColor shade = b.dark ? b.surface.darker(200) : b.surface.darker(128);
    const QColor light = b.dark ? mix(Qt::white, b.surface, 0.16) : QColor(Qt::white);
    const QColor accent = b.dark ? tone(base, 0.20) : base;
    const QColor accentText = glass() ? tone(accent, 0.72) : b.dark ? tone(accent, 0.50) : accent.darker(130);
    // Barra superior: de color u oscura lleva texto blanco; clara, el texto del tema y el acento en lo elegido.
    const Bar kind = findDesign(Theme::design()).bar;
    const bool whiteText = kind == Bar::Accent || kind == Bar::Dark;
    const QColor bar = kind == Bar::Accent ? accent
                     : kind == Bar::Dark   ? mix(accent, QColor("#14181b"), 0.18)
                     : kind == Bar::Soft   ? mix(accent, b.surface, b.dark ? 0.22 : 0.12)
                                           : b.surface;
    const QColor barText = whiteText ? QColor(Qt::white) : b.text;
    const QColor barTint = whiteText ? QColor(Qt::white) : accent;
    // Los tonos del acento salen del propio acento: un tema nuevo es una línea en Themes.
    // Hover y texto del acento se separan del fondo: más oscuros sobre claro, más claros sobre oscuro.
    return {{"accent", accent},
            {"accent-hover", b.dark ? tone(accent, 0.26) : accent.darker(112)},
            {"accent-pressed", b.dark ? tone(accent, 0.15) : accent.darker(125)},
            {"accent-text", accentText},
            {"glass", alpha(Qt::black, 0.50)},
            {"glass-strong", alpha(Qt::black, 0.60)},
            {"glass-light", alpha(Qt::white, 0.12)},
            {"glass-edge", alpha(Qt::white, 0.25)},
            {"glass-button", alpha(Qt::white, 0.14)},
            {"glass-button-hover", alpha(Qt::white, 0.26)},
            {"card", glass() ? alpha(Qt::black, 0.50) : b.surface},
            {"neu-shade", shade},
            {"neu-light", light},
            {"neu-in", mix(shade, b.surface, 0.55)},
            {"neu-out", mix(light, b.surface, 0.70)},
            {"bar", bar},
            {"bar-text", barText},
            {"bar-muted", mix(barText, bar, 0.82)},
            {"bar-mark", whiteText ? QColor(Qt::white) : accentText},
            {"bar-hover", mix(barTint, bar, 0.12)},
            {"bar-selected", mix(barTint, bar, 0.18)},
            {"bar-border", mix(barTint, bar, 0.35)},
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
        const bool bar = m_kind == "bar"; // sobre la barra superior
        const bool token = m_kind.startsWith('@');
        const bool colored = !bar && !token && !m_kind.isEmpty() && mode != QIcon::Disabled && tinted(m_kind); // como el texto de su botón
        const QColor ink = colored && m_kind != "warning" ? QColor(Qt::white)
                                                          : Theme::color(bar ? "bar-text" : token ? m_kind.mid(1) : mode == QIcon::Disabled ? "disabled" : colored ? "warning-text" : "text");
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
        QPixmap pm = QPixmap::fromImage(reader.read());
        if (bar && !pm.isNull()) { // tiñe todo el dibujo: sirve igual con el ícono gris que con el "-w"
            QPainter tinter(&pm);
            tinter.setCompositionMode(QPainter::CompositionMode_SourceIn);
            tinter.fillRect(pm.rect(), ink);
        }
        return m_cache[key] = pm;
    }
private:
    QString m_name, m_kind; // m_kind: el del botón (ver tint); "@danger" = ese color del tema; vacío = un ícono suelto
    QHash<QString, QPixmap> m_cache;
};
} // namespace

namespace {
enum class Relief { Raised, Sunken, Flat };
// Un botón de 32 px con su sombra, al doble de tamaño; la hoja de estilo lo estira por el centro (border-image).
// 4 px alrededor para la sombra y esquinas de 8, o sea 8 y 16 aquí: van con los 12 y 24 de neumorfismo.qss.
QImage reliefImage(const QHash<QString, QColor> &t, const QColor &fill, const QColor &edge, int width, Relief relief) {
    QImage image(64, 64, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    const QRectF face(8, 8, 48, 48);
    const auto soft = [&t](const char *token) { QColor c = t[token]; c.setAlphaF(0.16f); return c; };
    const std::pair<QColor, int> sides[] = {{soft("neu-light"), -1}, {soft("neu-shade"), 1}}; // la luz viene de arriba a la izquierda
    if (relief == Relief::Raised) // capas cada vez más chicas: juntas se ven difuminadas
        for (const auto &[color, side] : sides)
            for (int s = 5; s >= 0; --s) {
                p.setBrush(color);
                p.drawRoundedRect(face.adjusted(-s, -s, s, s).translated(3 * side, 3 * side), 16 + s, 16 + s);
            }
    p.setBrush(edge);
    p.drawRoundedRect(face, 16, 16);
    QPainterPath inside;
    inside.addRoundedRect(face.adjusted(width, width, -width, -width), 16 - width, 16 - width);
    p.fillPath(inside, fill);
    if (relief == Relief::Sunken)
        for (const auto &[color, side] : sides)
            for (int s = 1; s <= 6; ++s) p.fillPath(inside.subtracted(inside.translated(s * side, s * side)), color);
    p.end(); // antes de devolver la imagen que está pintando
    return image;
}

// Las imágenes de neumorfismo.qss, con los colores del tema. Cada tema en su carpeta: Qt recuerda las que ya leyó.
void writeReliefImages(const QHash<QString, QColor> &t) {
    QByteArray colors;
    for (const char *k : {"surface", "text", "accent", "delete", "success", "warning", "customer", "order"}) colors += t[k].name().toUtf8();
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/relieve/"
                        + QCryptographicHash::hash(colors, QCryptographicHash::Sha1).toHex().left(12);
    QDir().mkpath(dir);
    const auto save = [&](const QString &name, const QColor &fill, const QColor &edge, int width, Relief relief) {
        if (!reliefImage(t, fill, edge, width, relief).save(dir + "/" + name + ".png")) qWarning() << "No se pudo guardar" << name << "en" << dir;
    };
    save("raised", t["surface"], t["border"], 2, Relief::Raised);
    save("raised-hover", t["surface"], t["accent"], 2, Relief::Raised);
    save("raised-focus", t["surface"], t["accent"], 4, Relief::Raised);
    save("pressed", t["header"], t["border"], 2, Relief::Sunken);
    save("disabled", t["surface"], t["divider"], 2, Relief::Flat);
    for (const QString kind : {"accent", "delete", "success", "warning", "customer", "order"}) {
        if (!t[kind].isValid()) continue; // solo los trae el tema personalizado
        save(kind, t[kind], t[kind], 2, Relief::Raised);
        save(kind + "-hover", t[kind + "-hover"], t[kind + "-hover"], 2, Relief::Raised);
        save(kind + "-focus", t[kind], t["text"], 4, Relief::Raised);
        save(kind + "-pressed", t[kind + "-pressed"], t[kind + "-pressed"], 2, Relief::Flat);
    }
    QDir::setSearchPaths("neu", {dir});
}
// La foto que eligió el dueño, copiada al cargarla: la original se puede borrar o mover.
QString glassPhoto() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/OpenPOS/fondo.png"; }

// Lo que cristal.qss lee de "glass:": los interruptores con el acento del tema y el fondo, ya oscurecido y al tamaño de la pantalla.
void writeGlassFiles(const QHash<QString, QColor> &t) {
    const QSize screen = QGuiApplication::primaryScreen() ? QGuiApplication::primaryScreen()->size() : QSize(1920, 1080);
    // Sin foto propia, la de fábrica (ya viene fuera de foco: sus letreros y precios no se confunden con los de la tienda).
    const QFileInfo own(glassPhoto()), photo(own.exists() ? own : QFileInfo(":/designs/cristal/fondo.jpg"));
    // Una carpeta por combinación: Qt recuerda las imágenes que ya leyó, y así tampoco se rehacen.
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QString("/cristal/%1-%2x%3-%4")
                            .arg(t["accent"].name().mid(1)).arg(screen.width()).arg(screen.height())
                            .arg(own.exists() ? photo.lastModified().toMSecsSinceEpoch() : photo.size());
    QDir::setSearchPaths("glass", {dir});
    if (QFile::exists(dir + "/fondo.png")) return;
    QDir().mkpath(dir);
    for (const QString name : {"on", "off"}) {
        QFile in(":/designs/cristal/" + name + ".svg");
        if (!in.open(QFile::ReadOnly)) continue;
        QFile out(dir + "/" + name + ".svg");
        if (out.open(QFile::WriteOnly)) out.write(in.readAll().replace("@accent@", t["accent"].name().toUtf8()));
    }
    QImage source(photo.filePath());
    if (source.isNull()) return void(qWarning() << "Sin fondo para Glassmorfismo");
    source = source.scaled(screen, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    QImage image = source.copy(QRect(QPoint((source.width() - screen.width()) / 2, (source.height() - screen.height()) / 2), screen))
                       .convertToFormat(QImage::Format_RGB32);
    QPainter p(&image);
    p.fillRect(image.rect(), alpha(Qt::black, 0.62)); // aun una foto blanca deja leer el texto (CustomerDisplayTest)
    p.end();
    if (!image.save(dir + "/fondo.png")) qWarning() << "No se pudo guardar el fondo en" << dir;
}
} // namespace

bool Theme::hasGlassPhoto() { return QFile::exists(glassPhoto()); }

bool Theme::setGlassPhoto(const QString &path) {
    if (path.isEmpty()) {
        QFile::remove(glassPhoto());
    } else {
        QImageReader reader(path);
        reader.setAutoTransform(true); // fotos del teléfono
        // Una foto de 50 megapixeles no se queda completa en memoria.
        if (const QSize size = reader.size(); size.width() > 3840 || size.height() > 3840) reader.setScaledSize(size.scaled(3840, 3840, Qt::KeepAspectRatio));
        const QImage photo = reader.read();
        QDir().mkpath(QFileInfo(glassPhoto()).path());
        if (photo.isNull() || !photo.save(glassPhoto())) return false;
    }
    apply(current());
    return true;
}

bool Theme::drawRelief(QPainter *painter, const QRect &rect, bool hot) {
    if (!relief()) return false;
    const QPixmap pm(hot ? "neu:raised-hover.png" : "neu:raised.png");
    if (pm.isNull()) return false;
    painter->setRenderHint(QPainter::SmoothPixmapTransform);
    qDrawBorderPixmap(painter, rect, QMargins(12, 12, 12, 12), pm, pm.rect(), QMargins(24, 24, 24, 24));
    return true;
}

namespace {
// Lo que la hoja de estilo no alcanza de Qt: los íconos de avisos, el ✕ de los buscadores, las flechas sueltas y el marco punteado del teclado.
class AppStyle : public QProxyStyle {
public:
    AppStyle() : QProxyStyle("Fusion") {}
    QIcon standardIcon(StandardPixmap which, const QStyleOption *option, const QWidget *widget) const override {
        switch (which) {
        case SP_MessageBoxInformation: return QIcon(new ThemedIconEngine("info", "@accent-text"));
        case SP_MessageBoxQuestion: return QIcon(new ThemedIconEngine("help-circle", "@accent-text"));
        case SP_MessageBoxWarning:
        case SP_MessageBoxCritical: return QIcon(new ThemedIconEngine("exclamation-circle", "@danger"));
        case SP_LineEditClearButton: return Theme::icon("x");
        default: return QProxyStyle::standardIcon(which, option, widget);
        }
    }
    int styleHint(StyleHint hint, const QStyleOption *option, const QWidget *widget, QStyleHintReturn *data) const override {
        if (hint == SH_DialogButtonBox_ButtonsHaveIcons) return 0; // en Linux saldrían los del escritorio
        return QProxyStyle::styleHint(hint, option, widget, data);
    }
    void drawPrimitive(PrimitiveElement element, const QStyleOption *option, QPainter *painter, const QWidget *widget) const override {
        // Los días del calendario: Qt cambia su fondo transparente por negro.
        if (const auto *day = qstyleoption_cast<const QStyleOptionViewItem *>(option);
            day && element == PE_PanelItemViewItem && widget && qobject_cast<QCalendarWidget *>(widget->parentWidget()) && glass()) {
            QStyleOptionViewItem clear(*day);
            clear.backgroundBrush = Qt::NoBrush;
            return QProxyStyle::drawPrimitive(element, &clear, painter, widget);
        }
        const int turn = element == PE_IndicatorArrowDown ? 0 : element == PE_IndicatorArrowLeft ? 90 : element == PE_IndicatorArrowUp ? 180 : element == PE_IndicatorArrowRight ? 270 : -1;
        if (element != PE_FrameFocusRect && turn < 0) return QProxyStyle::drawPrimitive(element, option, painter, widget);
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        if (turn >= 0) { // la misma flecha delgada de las listas desplegables
            painter->translate(QRectF(option->rect).center());
            painter->rotate(turn);
            painter->setPen(QPen(option->palette.color(QPalette::ButtonText), 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter->drawPolyline(QPolygonF({{-4, -2}, {0, 2}, {4, -2}}));
            painter->restore();
            return;
        }
        painter->setPen(QPen(Theme::color("accent"), 1));
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(QRectF(option->rect).adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
        painter->restore();
    }
};
} // namespace

QStyle *Theme::createStyle() { return new AppStyle; }

QIcon Theme::icon(const QString &name) { return QIcon(new ThemedIconEngine(name)); }
QIcon Theme::barIcon(const QString &name) { return QIcon(new ThemedIconEngine(name, "bar")); }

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

void Theme::stylePopup(QCompleter *completer) {
    completer->popup()->setObjectName("popupList");
    completer->popup()->setItemDelegate(new QStyledItemDelegate(completer)); // el de fábrica no hace caso a ::item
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

QStringList Theme::designs() {
    QStringList out;
    for (const Design &d : Designs) out << d.name;
    return out;
}

QString Theme::designLabel(const QString &name) { return QObject::tr(findDesign(name).label); }

QString Theme::design() { return findDesign(QSettings().value("ui/design").toString()).name; }

void Theme::setDesign(const QString &name) {
    QSettings().setValue("ui/design", QString(findDesign(name).name)); // por computadora, como el tema
    apply(current());
}

void Theme::frost(QWidget *window) {
    window->setProperty("frost", QVariant());
    if (!glass()) return;
    const bool popup = window->windowType() == Qt::Popup;
    QWidget *behind = window->parentWidget() ? window->parentWidget()->window() : QApplication::activeWindow();
    while (behind && behind->windowType() == Qt::Popup) behind = behind->parentWidget() ? behind->parentWidget()->window() : nullptr; // submenús
    if (!behind || behind == window || !behind->isVisible()) return;
    // Un diálogo sale centrado, y en Wayland no se sabe dónde quedó: se toma el centro. Uno mayor que su ventana la toma completa.
    QRect area(popup ? behind->mapFromGlobal(window->mapToGlobal(QPoint())) : behind->rect().center() - window->rect().center(), window->size());
    if (!popup && !behind->rect().contains(area)) area = behind->rect();
    QImage shot(area.size(), QImage::Format_RGB32);
    shot.fill(color("window"));
    const QRect visible = area & behind->rect();
    if (!visible.isEmpty()) {
        const QPixmap seen = behind->grab(visible);
        QPainter(&shot).drawPixmap(QRect(visible.topLeft() - area.topLeft(), visible.size()), seen);
    }
    // Achicar y volver a agrandar desenfoca, y es inmediato.
    QImage small = shot.scaled((shot.size() / 14).expandedTo({2, 2}), Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
    for (int y = 0; y < small.height(); ++y)
        for (QRgb *p = reinterpret_cast<QRgb *>(small.scanLine(y)), *end = p + small.width(); p < end; ++p)
            if (const int top = qMax(qRed(*p), qMax(qGreen(*p), qBlue(*p))); top > 97) // tope de la foto de fondo: el texto blanco se lee siempre
                *p = qRgb(qRed(*p) * 97 / top, qGreen(*p) * 97 / top, qBlue(*p) * 97 / top);
    const QImage smooth = small.scaled(small.size() * 4, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).scaled(window->size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    window->setProperty("frost", QPixmap::fromImage(smooth));
}

void Theme::paintFrost(QWidget *window) {
    const QPixmap frost = window->property("frost").value<QPixmap>();
    if (frost.isNull()) return;
    QPainter p(window);
    p.drawPixmap(window->rect(), frost);
    p.fillRect(window->rect(), alpha(Qt::white, 0.03)); // apenas más claro que lo de atrás, y su canto: se nota que está encima
    p.setPen(color("glass-edge"));
    p.drawRect(window->rect().adjusted(0, 0, -1, -1));
}

int Theme::cardRadius() { return findDesign(design()).cardRadius; }

QColor Theme::color(const QString &token, const QString &theme) { return tokens(theme).value(token); }

void Theme::apply(const QString &requested) {
    const QString name = requested == Custom && customFile() ? QString(Custom) : QString(find(requested).name);
    QSettings().setValue("ui/theme", name); // por computadora: cada caja puede tener el suyo
    auto t = tokens(name);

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
    if (relief()) writeReliefImages(t);
    if (glass()) writeGlassFiles(t);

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
    if (QFile shape(":/designs/" + design() + ".qss"); shape.open(QFile::ReadOnly)) // al final: sus reglas ganan a las de style.qss
        css += QString::fromUtf8(shape.readAll());
    for (const QString kind : {"success", "warning", "customer", "order"}) // sin color propio, su regla no aplica: botón normal
        if (!tinted(kind)) css.replace("[kind=\"" + kind + "\"]", "[kind=\"" + kind + "-off\"]");
    if (glass()) // los colores también son vidrio: teñido. Los de "warning" no: su texto es oscuro y sobre la foto no se leería
        for (const auto &[kind, opacity] : {std::pair{"accent", 0.55}, {"accent-hover", 0.75}, {"accent-pressed", 0.40}, {"delete", 0.60}, {"delete-hover", 0.80}, {"delete-pressed", 0.45},
                                            {"success", 0.60}, {"success-hover", 0.80}, {"success-pressed", 0.45}, {"customer", 0.60}, {"customer-hover", 0.80}, {"customer-pressed", 0.45},
                                            {"order", 0.60}, {"order-hover", 0.80}, {"order-pressed", 0.45}})
            t[kind] = alpha(t[kind], opacity);
    for (auto it = t.begin(); it != t.end(); ++it) css.replace('@' + it.key() + '@', it.value().name(it.value().alpha() < 255 ? QColor::HexArgb : QColor::HexRgb));
    Q_ASSERT_X(!css.contains(QRegularExpression("@[a-z-]+@")), "Theme::apply", "ficha sin color en style.qss");
    qApp->setStyleSheet(css);
    for (QWidget *w : QApplication::allWidgets()) w->update(); // los íconos se repintan con el tema nuevo
}
