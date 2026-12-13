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

// Deshace lo que toCsv agrega para Excel.
static QString clean(QString v) {
    v = v.trimmed();
    if (v.size() >= 3 && v.startsWith("=\"") && v.endsWith('"')) return v.mid(2, v.size() - 3);
    if (v.size() > 1 && v[0] == '\'' && FormulaStart.contains(v[1])) v.remove(0, 1);
    return v;
}

static QString yesNo(bool b) { return b ? QStringLiteral("Sí") : QStringLiteral("No"); }

static bool parseBool(const QString &v) {
    static const QStringList yes = {"sí", "si", "s", "yes", "y", "true", "verdadero", "1", "x"};
    return yes.contains(v, Qt::CaseInsensitive);
}

QStringList fields(const Product &p) {
    return {p.barcode, p.title, p.description, p.category,
            QString::number(p.soldByWeight ? p.price * 1000 : p.price, 'f', 2),
            yesNo(p.soldByWeight), QString::number(p.stock, 'g', 15), yesNo(p.trackStock), yesNo(p.active)};
}

double parseNumber(QString v, bool *ok) {
    v.remove('$').remove(' ');
    // shortcut: "1,5" -> 1.5 y "1,234.50" -> 1234.5, pero "1,234" sin punto queda 1.234; pedir formato si llegan miles con coma.
    if (v.contains('.')) v.remove(',');
    else v.replace(',', '.');
    return v.toDouble(ok);
}

QString applyRow(Product &p, const QStringList &row, const QVector<QVariant> &targets) {
    static const QRegularExpression scientific("^\\d+([.,]\\d+)?E\\+?\\d+$", QRegularExpression::CaseInsensitiveOption);
    std::optional<double> price;
    for (int c = 0; c < targets.size(); ++c) {
        const QVariant &t = targets[c];
        if (!t.isValid()) continue;
        const QString v = clean(row.value(c));
        if (t.typeId() == QMetaType::QString) {
            p.custom[t.toString()] = v;
            continue;
        }
        if (v.isEmpty()) continue;
        bool ok = true;
        switch (t.toInt()) {
        case Barcode:
            if (scientific.match(v).hasMatch())
                return QString("Excel convirtió el código de barras a notación científica (%1)").arg(v);
            p.barcode = v;
            break;
        case Title: p.title = v; break;
        case Description: p.description = v; break;
        case Category: p.category = v; break;
        case Price: price = parseNumber(v, &ok); break;
        case SoldByWeight: p.soldByWeight = parseBool(v); break;
        case Stock: p.stock = parseNumber(v, &ok); break;
        case TrackStock: p.trackStock = parseBool(v); break;
        case Active: p.active = parseBool(v); break;
        }
        if (!ok) return QString("\"%1\" no es un número").arg(v);
    }
    if (price) p.price = p.soldByWeight ? *price / 1000 : *price; // la BD guarda precio por gramo
    if (p.title.isEmpty()) return "falta el título";
    if (p.price <= 0) return "el precio debe ser mayor a cero";
    return QString();
}

}
