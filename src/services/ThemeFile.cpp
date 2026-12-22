#include "include/ThemeFile.h"
#include <QObject>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <cmath>

static double luminance(const QColor &c) {
    auto f = [](double x) { return x <= 0.03928 ? x / 12.92 : std::pow((x + 0.055) / 1.055, 2.4); };
    return 0.2126 * f(c.redF()) + 0.7152 * f(c.greenF()) + 0.0722 * f(c.blueF());
}

double ThemeFile::contrast(const QColor &a, const QColor &b) {
    const double la = luminance(a), lb = luminance(b);
    return (qMax(la, lb) + 0.05) / (qMin(la, lb) + 0.05);
}

ThemeColors ThemeFile::resolve(const ThemeColors &given, const ThemeColors &base) {
    auto pick = [](const QColor &g, const QColor &b) { return g.isValid() ? g : b; };
    return {pick(given.accent, base.accent), pick(given.window, base.window), pick(given.surface, base.surface),
            pick(given.text, base.text), pick(given.muted, base.muted), pick(given.border, base.border),
            pick(given.success, base.success), pick(given.warning, base.warning), pick(given.danger, base.danger),
            pick(given.customer, base.customer), pick(given.order, base.order)};
}

// Un color "#rrggbb"; cualquier otra cosa (nombres, rgba(), url(...)) se rechaza.
static bool readColor(const QJsonObject &o, const QString &key, QColor *out, QString *error) {
    if (!o.contains(key)) return true;
    static const QRegularExpression hex("^#[0-9A-Fa-f]{6}$");
    const QString v = o.value(key).toString();
    if (!o.value(key).isString() || !hex.match(v).hasMatch()) {
        *error = QObject::tr("«%1» debe ser un color como #1e5aa8.").arg(key);
        return false;
    }
    *out = QColor(v);
    return true;
}

static bool readMode(const QJsonObject &root, const QString &key, ThemeColors *out, QString *error) {
    if (!root.contains(key)) return true;
    if (!root.value(key).isObject()) return (*error = QObject::tr("«%1» debe llevar colores entre llaves { }.").arg(key)), false;
    const QJsonObject o = root.value(key).toObject();
    static const QStringList allowed{"acento", "fondo", "superficie", "texto", "texto_secundario", "borde", "cantidad", "descuento", "cliente", "pedido", "eliminar"};
    for (const QString &k : o.keys())
        if (!allowed.contains(k)) return (*error = QObject::tr("«%1» no es un color de tema. Se permiten: %2.").arg(k, allowed.join(", "))), false;
    return readColor(o, "acento", &out->accent, error) && readColor(o, "fondo", &out->window, error) &&
           readColor(o, "superficie", &out->surface, error) && readColor(o, "texto", &out->text, error) &&
           readColor(o, "texto_secundario", &out->muted, error) && readColor(o, "borde", &out->border, error) &&
           readColor(o, "cantidad", &out->success, error) && readColor(o, "descuento", &out->warning, error) &&
           readColor(o, "cliente", &out->customer, error) && readColor(o, "pedido", &out->order, error) &&
           readColor(o, "eliminar", &out->danger, error);
}

// Que el tema no deje la caja ilegible: texto sobre fondo y tarjetas, y texto blanco sobre los botones.
static QString unreadable(const ThemeColors &c, bool darkMode) {
    const QString mode = darkMode ? QObject::tr("oscuro") : QObject::tr("claro");
    if (ThemeFile::contrast(c.text, c.window) < 4.5 || ThemeFile::contrast(c.text, c.surface) < 4.5)
        return QObject::tr("En modo %1 el texto casi no se distingue del fondo.").arg(mode);
    if (ThemeFile::contrast(c.muted, c.surface) < 3)
        return QObject::tr("En modo %1 el texto secundario casi no se distingue del fondo.").arg(mode);
    if (!darkMode && ThemeFile::contrast(Qt::white, c.accent) < 3) // en oscuro el acento se ajusta solo
        return QObject::tr("En modo %1 el texto blanco no se lee sobre el color de acento.").arg(mode);
    return QString();
}

std::optional<ThemeFile> ThemeFile::parse(const QByteArray &json, const ThemeColors &lightBase, const ThemeColors &darkBase, QString *error) {
    if (json.size() > MaxBytes) return (*error = QObject::tr("El archivo es muy grande para ser un tema.")), std::nullopt;
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) return (*error = QObject::tr("No es un archivo de tema de OpenPOS.")), std::nullopt;
    const QJsonObject root = doc.object();
    if (root.value("openpos_tema").toInt() != 1) return (*error = QObject::tr("No es un archivo de tema de OpenPOS (falta \"openpos_tema\": 1).")), std::nullopt;
    static const QStringList allowed{"openpos_tema", "nombre", "acento", "claro", "oscuro", "cantidad", "descuento", "cliente", "pedido", "eliminar"};
    for (const QString &k : root.keys())
        if (!allowed.contains(k)) return (*error = QObject::tr("«%1» no se permite en un tema: solo cambia colores.").arg(k)), std::nullopt;

    ThemeFile f;
    f.name = root.value("nombre").toString().simplified().left(40);
    if (f.name.isEmpty()) f.name = QObject::tr("Personalizado");
    QColor accent;
    ThemeColors both; // los botones en la raíz valen para claro y oscuro
    if (!readColor(root, "acento", &accent, error) || !readMode(root, "claro", &f.light, error) || !readMode(root, "oscuro", &f.dark, error)
        || !readColor(root, "cantidad", &both.success, error) || !readColor(root, "descuento", &both.warning, error)
        || !readColor(root, "cliente", &both.customer, error) || !readColor(root, "pedido", &both.order, error)
        || !readColor(root, "eliminar", &both.danger, error))
        return std::nullopt;
    for (ThemeColors *m : {&f.light, &f.dark}) {
        if (!m->success.isValid()) m->success = both.success;
        if (!m->warning.isValid()) m->warning = both.warning;
        if (!m->danger.isValid()) m->danger = both.danger;
        if (!m->customer.isValid()) m->customer = both.customer;
        if (!m->order.isValid()) m->order = both.order;
        // Solo los que trae el archivo: los de fábrica ya están probados (en oscuro, el rojo es más claro a propósito).
        const QString mode = m == &f.dark ? QObject::tr("oscuro") : QObject::tr("claro");
        if (m->success.isValid() && ThemeFile::contrast(Qt::white, m->success) < 3)
            return (*error = QObject::tr("En modo %1 el texto blanco no se lee sobre el color de cantidad.").arg(mode)), std::nullopt;
        if (m->customer.isValid() && ThemeFile::contrast(Qt::white, m->customer) < 3)
            return (*error = QObject::tr("En modo %1 el texto blanco no se lee sobre el color de cliente.").arg(mode)), std::nullopt;
        if (m->order.isValid() && ThemeFile::contrast(Qt::white, m->order) < 3)
            return (*error = QObject::tr("En modo %1 el texto blanco no se lee sobre el color de pedido.").arg(mode)), std::nullopt;
        if (m->danger.isValid() && ThemeFile::contrast(Qt::white, m->danger) < 3)
            return (*error = QObject::tr("En modo %1 el texto blanco no se lee sobre el color de eliminar.").arg(mode)), std::nullopt;
        if (m->warning.isValid() && ThemeFile::contrast(QColor(WarningText), m->warning) < 3)
            return (*error = QObject::tr("En modo %1 el texto oscuro no se lee sobre el color de descuento.").arg(mode)), std::nullopt;
    }
    if (!f.light.accent.isValid()) f.light.accent = accent;
    if (!f.dark.accent.isValid()) f.dark.accent = accent.isValid() ? accent : f.light.accent;
    if (!f.light.accent.isValid()) return (*error = QObject::tr("Falta el color de acento (\"acento\").")), std::nullopt;

    for (const QString &e : {unreadable(resolve(f.light, lightBase), false), unreadable(resolve(f.dark, darkBase), true)})
        if (!e.isEmpty()) return (*error = e), std::nullopt;
    return f;
}
