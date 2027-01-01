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

int headerRow(const QVector<QStringList> &rows) {
    auto filled = [](const QStringList &row) {
        int n = 0;
        for (const QString &v : row) n += !v.trimmed().isEmpty();
        return n;
    };
    int most = 0;
    for (const QStringList &row : rows) most = qMax(most, filled(row));
    for (int r = 0; r < rows.size(); ++r)
        if (filled(rows[r]) * 2 >= most) return r; // un título llena una o dos celdas; la cabecera, casi todas
    return 0;
}

// Sin acentos, mayúsculas ni espacios de más: "Código " = "codigo".
static QString fold(const QString &s) {
    static const QRegularExpression marks("\\p{Mn}");
    return s.normalized(QString::NormalizationForm_D).remove(marks).simplified().toLower();
}

std::optional<SaleUnit> saleByWeight(const QString &text) {
    static const QStringList weight = {"granel", "peso", "pesado", "kg", "kgs", "kilo", "kilos", "kilogramo", "kilogramos", "g", "gr", "grs",
                                       "gramo", "gramos", "weight", "bulk", "gram", "grams", "poids", "vrac", "quilo", "quilos"};
    static const QStringList piece = {"pieza", "piezas", "pza", "pzas", "pz", "unidad", "unidades", "unitario", "ud", "uds", "und", "caja", "paquete",
                                      "piece", "pieces", "pc", "pcs", "unit", "units", "each", "unite", "peca", "pecas", "unidade"};
    // Sin "l" sola: en una columna de tallas (S, M, L) se cobraría por litro. Si es la unidad, se pregunta al importar.
    static const QStringList volume = {"litro", "litros", "lt", "lts", "ltr", "ml", "mililitro", "mililitros", "volumen", "liter", "liters", "litre",
                                       "litres", "milliliter", "milliliters", "millilitre", "millilitres", "volume"};
    if (text.trimmed() == QStringLiteral("升")) return ByVolume; // products_liters en chino: abajo solo quedan letras latinas
    static const QRegularExpression separators("[^a-z0-9]+"), digit("\\d");
    const QStringList words = fold(text).split(separators, Qt::SkipEmptyParts);
    if (words.size() > 4) return std::nullopt; // una frase larga es una descripción, no un tipo de venta
    bool byWeight = false, byPiece = false, byVolume = false;
    for (const QString &w : words) {
        if (w == "no" || w == "sin" || w.contains(digit)) return std::nullopt; // "bolsa 1 kg" es una presentación
        byWeight = byWeight || weight.contains(w);
        byPiece = byPiece || piece.contains(w);
        byVolume = byVolume || volume.contains(w);
    }
    if (byWeight + byPiece + byVolume != 1) return std::nullopt; // ninguna, o varias
    return byVolume ? ByVolume : byWeight ? ByWeight : ByPiece;
}

QVector<int> guessFields(const QStringList &headers, const QVector<QStringList> &rows, const QVector<QStringList> &names) {
    static const QMap<int, QStringList> aliases = {
        {Barcode, {"codigo", "clave", "sku"}},
        {Title, {"nombre", "producto", "articulo"}},
        {Category, {"linea", "departamento", "grupo"}},
        {Price, {"precio publico", "precio al publico", "precio de venta", "precio venta", "precio con impuesto"}},
        {Cost, {"precio costo", "precio de costo"}},
        {Stock, {"existencia", "inventario"}},
        {MinStock, {"inv. minimo", "inventario minimo"}},
        {Wholesale, {"precio mayoreo", "precio de mayoreo"}}};
    QVector<int> found(headers.size(), -1);
    for (int c = 0; c < headers.size(); ++c)
        for (int f = 0; f < names.size(); ++f)
            for (const QString &name : names[f])
                if (!name.isEmpty() && fold(name) == fold(headers[c])) found[c] = f;
    // El nombre propio del campo manda: un alias solo cuenta si ninguna otra columna ya es de ese campo.
    for (int c = 0; c < headers.size(); ++c)
        for (auto it = aliases.cbegin(); it != aliases.cend(); ++it)
            if (found[c] < 0 && !found.contains(it.key()) && it.value().contains(fold(headers[c]))) found[c] = it.key();
    for (int c = 0; c < headers.size() && !found.contains(int(SoldByWeight)); ++c) {
        if (found[c] >= 0) continue;
        bool any = false, all = true;
        for (const QStringList &row : rows) {
            const QString v = clean(row.value(c));
            if (v.isEmpty()) continue;
            any = true;
            if (!saleByWeight(v)) { all = false; break; }
        }
        if (any && all) found[c] = SoldByWeight;
    }
    // Las listas de proveedores llaman "descripción" al nombre del producto.
    if (const int c = found.indexOf(int(Description)); c >= 0 && !found.contains(int(Title))) found[c] = Title;
    return found;
}

void adaptEleventa(const QStringList &headers, const QVector<int> &fields, QVector<QStringList> &rows) {
    QStringList names;
    for (const QString &h : headers) names << fold(h);
    if (!names.contains("precio venta") || !names.contains("tipo de venta")) return;
    const int price = fields.indexOf(int(Price)), type = names.indexOf("tipo de venta");
    for (QStringList &row : rows) {
        const bool bulk = saleByWeight(clean(row.value(type))).value_or(ByPiece) != ByPiece;
        for (int c = 0; c < qMin(row.size(), fields.size()); ++c) {
            bool ok = false;
            const double value = parseNumber(clean(row[c]), &ok);
            if (!ok) continue;
            if (bulk && (fields[c] == Stock || fields[c] == MinStock)) row[c] = QString::number(value * 1000, 'g', 15);
            if (fields[c] == Wholesale && (value == 0 || value == parseNumber(clean(row.value(price)), &ok))) row[c].clear();
        }
    }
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
            p.soldByWeight == ByVolume ? QStringLiteral("Litros") : yesNo(p.soldByWeight), QString::number(p.stock, 'g', 15), yesNo(p.trackStock),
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
        case SoldByWeight: { // "A granel" / "Litros" / "Pieza", o Sí / No. Si no se entiende, error: suponer cobraría mal
            QString error;
            const auto byWeight = saleByWeight(v);
            p.soldByWeight = byWeight ? *byWeight : normalizeCustom("sino", v, &error) == QStringLiteral("Sí") ? ByWeight : ByPiece;
            if (!error.isEmpty()) return error;
            break;
        }
        case Stock: p.stock = parseNumber(v, &ok); break;
        case TrackStock: p.trackStock = parseBool(v); break;
        case MinStock: p.minStock = parseNumber(v, &ok); break;
        case Active: p.active = parseBool(v); break;
        case Wholesale: wholesale = v; break; // al final: depende del precio y de si es por peso
        }
        if (!ok) return QObject::tr("products_csv_not_a_number").arg(v);
    }
    // El archivo trae existencias pero no dice si se controlan: sin encenderlo, no se contarían.
    if (p.stock > 0 && targets.contains(int(Stock)) && !targets.contains(int(TrackStock))) p.trackStock = true;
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

void applyWholesaleDiscount(Product &p, int from, double percent) {
    const double scale = p.soldByWeight ? 1000 : 1; // el precio por kg es el que se redondea, no el del gramo
    const double each = qRound64(p.price * scale * (100 - percent)) / 100.0 / scale;
    if (each > 0 && each < p.price) p.wholesale = {{from * scale, each}};
}

}
