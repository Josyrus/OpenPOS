#include <QObject>
#include <QDate>
#include "include/ProductCsv.h"
#include <QStringDecoder>
#include <QRegularExpression>
#include <optional>

namespace ProductCsv {

static QChar at(const QString &s, int i) { return i < s.size() ? s[i] : QChar(); }

static const QString FormulaStart = QStringLiteral("=+-@");

QString decode(const QByteArray &bytes) {
    QStringDecoder utf8(QStringDecoder::Utf8); // quita el BOM
    QString text = utf8(bytes);
    // shortcut: el CSV "normal" de Excel viene en ANSI y se lee como Latin-1 (falla en € y comillas tipográficas); usar Windows-1252 si molesta.
    return utf8.hasError() ? QString::fromLatin1(bytes) : text;
}

QVector<QStringList> parse(QString text) {
    QChar sep = ',';
    if (text.startsWith("sep=")) { // línea que algunos Excel agregan para fijar el separador
        sep = at(text, 4);
        text = text.mid(text.indexOf('\n') + 1);
    } else {
        const QString header = text.left(text.indexOf('\n'));
        for (QChar c : {QChar(';'), QChar('\t')})
            if (header.count(c) > header.count(sep)) sep = c;
    }

    QVector<QStringList> rows;
    QStringList row;
    QString cell;
    bool quoted = false;
    for (int i = 0; i < text.size(); ++i) {
        const QChar c = text[i];
        if (quoted) {
            if (c != '"') cell += c;
            else if (at(text, i + 1) == '"') { cell += c; ++i; }
            else quoted = false;
        } else if (c == '"') {
            quoted = true;
        } else if (c == sep) {
            row << cell;
            cell.clear();
        } else if (c == '\n' || c == '\r') {
            if (c == '\r' && at(text, i + 1) == '\n') ++i;
            row << cell;
            rows << row;
            cell.clear();
            row.clear();
        } else {
            cell += c;
        }
    }
    if (!cell.isEmpty() || !row.isEmpty()) rows << (row << cell);
    return rows;
}

QString toCsv(const QVector<QStringList> &rows) {
    static const QRegularExpression longNumber("^\\d{12,}$");
    QString out;
    for (const QStringList &row : rows) {
        QStringList cells;
        for (QString v : row) {
            bool isNumber;
            v.toDouble(&isNumber);
            if (longNumber.match(v).hasMatch())
                v = "=\"" + v + "\""; // si no, Excel lo muestra y lo vuelve a guardar como 7.5E+12
            else if (!v.isEmpty() && FormulaStart.contains(v[0]) && !isNumber)
                v.prepend('\''); // que Excel no lo ejecute como fórmula
            if (v.contains('"') || v.contains(',') || v.contains('\n') || v.contains('\r'))
                v = "\"" + v.replace("\"", "\"\"") + "\"";
            cells << v;
        }
        out += cells.join(',') + "\r\n";
    }
    return out;
}

QString clean(QString v) {
    v = v.trimmed();
    if (v.size() >= 3 && v.startsWith("=\"") && v.endsWith('"')) return v.mid(2, v.size() - 3);
    if (v.size() > 1 && v[0] == '\'' && FormulaStart.contains(v[1])) v.remove(0, 1);
    return v;
}

static QString yesNo(bool b) { return b ? QStringLiteral("Sí") : QStringLiteral("No"); }

static bool parseBool(const QString &v) {
    static const QStringList yes = {"sí", "si", "s", "yes", "y", "true", "verdadero", "1", "x", "oui", "sim", "是"};
    return yes.contains(v, Qt::CaseInsensitive);
}

QStringList fields(const Product &p) {
    // Con "=": "12:9.50" Excel lo volvería una hora.
    QStringList wholesale;
    const double scale = p.soldByWeight ? 1000 : 1; // por peso: en kg y por kg, como el precio
    for (auto it = p.wholesale.cbegin(); it != p.wholesale.cend(); ++it)
        wholesale << QString::number(it.key() / scale, 'g', 15) + "=" + QString::number(it.value() * scale, 'f', 2);
    return {p.barcode, p.title, p.description, p.category,
            QString::number(p.soldByWeight ? p.price * 1000 : p.price, 'f', 2),
            p.cost > 0 ? QString::number(p.cost * scale, 'f', 2) : QString(), // vacío = sin capturar
            yesNo(p.soldByWeight), QString::number(p.stock, 'g', 15), yesNo(p.trackStock),
            QString::number(p.minStock, 'g', 15), yesNo(p.active), wholesale.join("; ")};
}

double parseNumber(QString v, bool *ok) {
    v.remove('$').remove(' ');
    // shortcut: "1,5" -> 1.5 y "1,234.50" -> 1234.5, pero "1,234" sin punto queda 1.234; pedir formato si llegan miles con coma.
    if (v.contains('.')) v.remove(',');
    else v.replace(',', '.');
    return v.toDouble(ok);
}

QString normalizeCustom(const QString &type, const QString &value, QString *error) {
    const QString v = value.trimmed();
    if (v.isEmpty() || type == "texto" || !CustomTypes.contains(type)) return v;
    if (type == "numero") {
        bool ok = false;
        const double d = parseNumber(v, &ok);
        if (ok) return QString::number(d, 'g', 15);
        *error = QObject::tr("products_csv_not_a_number").arg(v);
        return QString();
    }
    if (type == "fecha") {
        const QString day = v.section(' ', 0, 0); // Excel a veces agrega la hora: "31/12/2026 00:00"
        for (const char *f : {"yyyy-MM-dd", "dd/MM/yyyy", "d/M/yyyy", "dd-MM-yyyy", "d-M-yyyy", "d/M/yy"})
            if (const QDate d = QDate::fromString(day, QString::fromLatin1(f)); d.isValid())
                return d.toString("yyyy-MM-dd");
        *error = QObject::tr("products_csv_not_a_date").arg(v);
        return QString();
    }
    static const QStringList no = {"no", "n", "false", "falso", "0", "non", "não", "nao", "否"};
    if (parseBool(v)) return QStringLiteral("Sí");
    if (no.contains(v, Qt::CaseInsensitive)) return QStringLiteral("No");
    *error = QObject::tr("products_csv_not_yes_or_no").arg(v);
    return QString();
}

QString guessType(const QStringList &values) {
    bool any = false;
    for (const QString &v : values) any = any || !v.trimmed().isEmpty();
    if (!any) return "texto";
    for (const QString &type : {QString("numero"), QString("fecha"), QString("sino")}) {
        bool all = true;
        for (const QString &v : values) {
            QString error;
            normalizeCustom(type, v, &error);
            if (!error.isEmpty()) { all = false; break; }
        }
        if (all) return type;
    }
    return "texto";
}

QString applyRow(Product &p, const QStringList &row, const QVector<QVariant> &targets, const QMap<QString, QString> &types,
                 QStringList *warnings) {
    static const QRegularExpression scientific("^\\d+([.,]\\d+)?E\\+?\\d+$", QRegularExpression::CaseInsensitiveOption);
    std::optional<double> price, cost;
    QString wholesale;
    for (int c = 0; c < targets.size(); ++c) {
        const QVariant &t = targets[c];
        if (!t.isValid()) continue;
        const QString v = clean(row.value(c));
        if (t.typeId() == QMetaType::QString) {
            QString error;
            const QString value = normalizeCustom(types.value(t.toString(), "texto"), v, &error);
            if (!error.isEmpty()) {
                if (warnings) warnings->append(t.toString() + ": " + error);
                continue;
            }
            p.custom[t.toString()] = value;
            continue;
        }
        if (v.isEmpty()) continue;
        bool ok = true;
        switch (t.toInt()) {
        case Barcode:
            if (scientific.match(v).hasMatch())
                return QObject::tr("products_csv_scientific_barcode").arg(v);
            p.barcode = v;
            break;
        case Title: p.title = v; break;
        case Description: p.description = v; break;
        case Category: p.category = v; break;
        case Price: price = parseNumber(v, &ok); break;
        case Cost: cost = parseNumber(v, &ok); break;
        case SoldByWeight: p.soldByWeight = parseBool(v); break;
        case Stock: p.stock = parseNumber(v, &ok); break;
        case TrackStock: p.trackStock = parseBool(v); break;
        case MinStock: p.minStock = parseNumber(v, &ok); break;
        case Active: p.active = parseBool(v); break;
        case Wholesale: wholesale = v; break; // al final: depende del precio y de si es por peso
        }
        if (!ok) return QObject::tr("products_csv_not_a_number").arg(v);
    }
    if (price) p.price = p.soldByWeight ? *price / 1000 : *price; // la BD guarda precio por gramo
    if (cost) p.cost = p.soldByWeight ? *cost / 1000 : *cost;
    if (p.cost < 0) return QObject::tr("products_csv_cost_negative");
    if (p.title.isEmpty()) return QObject::tr("products_csv_missing_title");
    if (p.price <= 0) return QObject::tr("products_csv_price_above_zero");
    if (!wholesale.isEmpty()) {
        QMap<double, double> tiers;
        for (const QString &tier : wholesale.split(';', Qt::SkipEmptyParts)) {
            if (tier.trimmed().isEmpty()) continue;
            bool okFrom = false, okPrice = false;
            double from = parseNumber(tier.section('=', 0, 0), &okFrom), each = parseNumber(tier.section('=', 1), &okPrice);
            if (p.soldByWeight) {
                from = qRound(from * 1000);
                each /= 1000;
            }
            // Lo mismo que pide el formulario: desde 1 g o 2 piezas enteras, sin repetir, y más barato que el de venta.
            if (!okFrom || !okPrice || from < (p.soldByWeight ? 1 : 2) || from != qRound(from) || tiers.contains(from)
                || each <= 0 || each >= p.price)
                return QObject::tr("products_csv_wholesale_invalid").arg(tier.trimmed());
            tiers.insert(from, each);
        }
        p.wholesale = tiers;
    }
    return QString();
}

}
