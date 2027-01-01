#include "include/SoftRestaurant.h"
#include "include/ProductCsv.h"
#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QXmlStreamReader>
#include <QtEndian>
#include <zlib.h>

namespace SoftRestaurant {

// Las demás columnas (cheques trae más de 100) no se guardan en memoria.
static const QHash<QString, QSet<QString>> Wanted = {
    {"productos", {"idproducto", "descripcion", "idgrupo", "precio", "bloqueado"}},
    {"productosdetalle", {"idproducto", "precio", "bloqueado"}},
    {"grupos", {"idgrupo", "descripcion"}},
    {"cheques", {"folio", "numcheque", "fecha", "cierre", "pagado", "cancelado", "total", "tarjeta", "vales", "otros"}},
    {"cheqdet", {"foliodet", "idproducto", "cantidad", "precio", "descuento", "modificador"}}};

// shortcut: cada XML se abre completo en memoria, hasta 512 MB; si un historial no cabe, exportarlo por periodos.
static constexpr quint32 MaxXml = 512u * 1024 * 1024;

// Nombre -> contenido de los XML de Wanted; names: todos los archivos del ZIP. false = dañado, con contraseña o demasiado grande.
static bool unzip(const QByteArray &zip, QHash<QString, QByteArray> &files, QStringList &names) {
    const auto u16 = [&](qsizetype at) { return qFromLittleEndian<quint16>(zip.constData() + at); };
    const auto u32 = [&](qsizetype at) { return qFromLittleEndian<quint32>(zip.constData() + at); };
    const qsizetype end = zip.lastIndexOf("PK\x05\x06");
    if (end < 0 || end + 22 > zip.size()) return false;
    qsizetype at = u32(end + 16);
    for (int i = u16(end + 10); i > 0; --i) {
        if (at + 46 > zip.size() || u32(at) != 0x02014b50) return false;
        const int flags = u16(at + 8), method = u16(at + 10);
        const quint32 crc = u32(at + 16), packed = u32(at + 20), size = u32(at + 24);
        const qsizetype local = u32(at + 42), nameSize = u16(at + 28);
        if (at + 46 + nameSize > zip.size()) return false;
        const QFileInfo name(QString::fromLatin1(zip.constData() + at + 46, nameSize).replace('\\', '/'));
        at += 46 + nameSize + u16(at + 30) + u16(at + 32);
        names << name.fileName();
        const QString table = name.completeBaseName().toLower();
        if (name.suffix().toLower() != "xml" || !Wanted.contains(table)) continue;
        if ((flags & 1) || size > MaxXml || local + 30 > zip.size() || u32(local) != 0x04034b50) return false;
        const qsizetype data = local + 30 + u16(local + 26) + u16(local + 28);
        if (data + packed > zip.size()) return false;
        QByteArray out;
        if (method == 0) {
            out = zip.mid(data, packed);
        } else if (method == 8) {
            out.resize(size);
            z_stream z{};
            z.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(zip.constData() + data));
            z.avail_in = packed;
            z.next_out = reinterpret_cast<Bytef *>(out.data());
            z.avail_out = size;
            if (inflateInit2(&z, -MAX_WBITS) != Z_OK) return false; // negativo: en un ZIP va sin la cabecera de zlib
            const int result = inflate(&z, Z_FINISH);
            inflateEnd(&z);
            if (result != Z_STREAM_END) return false;
        } else {
            return false;
        }
        if (quint32(out.size()) != size || crc32(0, reinterpret_cast<const Bytef *>(out.constData()), uInt(out.size())) != crc) return false;
        files.insert(table, out);
    }
    return true;
}

// Cada hijo de la raíz es una fila, con sus campos como elementos o como atributos; el esquema (XSD) va antes que ellas.
static bool parse(const QByteArray &bytes, const QSet<QString> &wanted, Table &table) {
    QXmlStreamReader xml(ProductCsv::decode(bytes)); // como texto: Qt no siempre trae Windows-1252, la codificación de FoxPro
    bool root = true;
    while (!xml.atEnd()) {
        if (xml.readNext() != QXmlStreamReader::StartElement) continue;
        if (root) {
            root = false;
            continue;
        }
        if (xml.namespaceUri() == QLatin1String("http://www.w3.org/2001/XMLSchema")) {
            if (xml.name() == QLatin1String("element")) table.columns << xml.attributes().value("name").toString().toLower();
            continue;
        }
        QHash<QString, QString> row;
        const auto add = [&](const QString &name, const QString &value) {
            table.columns << name;
            if (wanted.contains(name)) row.insert(name, value.trimmed()); // FoxPro rellena los textos con espacios
        };
        for (const QXmlStreamAttribute &a : xml.attributes()) add(a.name().toString().toLower(), a.value().toString());
        while (xml.readNextStartElement()) {
            const QString name = xml.name().toString().toLower();
            add(name, xml.readElementText(QXmlStreamReader::SkipChildElements));
        }
        table.rows << row;
    }
    return !xml.hasError();
}

QString read(const QString &path, Tables &tables) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return QObject::tr("common_could_not_open_file");
    QHash<QString, QByteArray> files;
    QStringList names;
    if (!unzip(file.readAll(), files, names)) return QObject::tr("migrate_zip_damaged");
    for (const QString &name : files.keys())
        if (!parse(files.take(name), Wanted[name], tables[name])) return QObject::tr("migrate_zip_damaged");

    const bool sales = tables.contains("cheques") && tables.contains("cheqdet");
    if (!sales && (tables.contains("cheques") || !tables.contains("productos"))) return QObject::tr("migrate_zip_unknown").arg(names.join(", "));
    // Sin estas columnas se importaría mal: mejor no importar nada.
    const auto missing = [&](const QString &name, const QStringList &needed) {
        QStringList absent;
        for (const QString &column : needed)
            if (!tables[name].columns.contains(column)) absent << column;
        if (absent.isEmpty() || tables[name].rows.isEmpty()) return QString();
        QStringList found = tables[name].columns.values();
        found.sort();
        return QObject::tr("migrate_zip_columns").arg(name + ".xml", absent.join(", "), found.join(", "));
    };
    if (sales) {
        const QString error = missing("cheques", {"folio", "fecha", "total", "tarjeta", "cancelado", "pagado"});
        return error.isEmpty() ? missing("cheqdet", {"foliodet", "idproducto", "cantidad", "precio"}) : error;
    }
    const QString error = missing("productos", {"idproducto", "descripcion"});
    if (!error.isEmpty() || tables.value("productosdetalle").columns.contains("precio")) return error;
    return missing("productos", {"precio"});
}

static bool yes(const QString &v) { return v == "1" || v.compare("true", Qt::CaseInsensitive) == 0; }
static double cents(double v) { return std::round(v * 100) / 100; }

QVector<QStringList> products(const Tables &tables) {
    QHash<QString, QString> groups;
    for (const auto &row : tables.value("grupos").rows) groups.insert(row["idgrupo"], row["descripcion"]);
    QHash<QString, QHash<QString, QString>> details; // el precio, por empresa: se toma la primera
    for (const auto &row : tables.value("productosdetalle").rows)
        if (!details.contains(row["idproducto"])) details.insert(row["idproducto"], row);
    using namespace ProductCsv;
    QVector<QStringList> out{{FieldNames[Barcode], FieldNames[Title], FieldNames[Category], FieldNames[Price], FieldNames[Active]}};
    for (const auto &row : tables.value("productos").rows) {
        const auto detail = details.value(row["idproducto"], row);
        out << QStringList{row["idproducto"], row["descripcion"], groups.value(row["idgrupo"]), detail["precio"],
                           yes(detail["bloqueado"]) ? QStringLiteral("No") : QStringLiteral("Sí")};
    }
    return out;
}

// Ajusta los renglones para que la venta sume exactamente total: ahí ya están los descuentos de la cuenta.
static void matchTotal(Sale &sale, double total, const QString &number) {
    double sum = 0;
    for (const SaleItem &it : sale.items) sum += it.quantity * it.unitPrice - it.discount;
    if (sum < 0.005 && total > 0) { // sin renglones con precio: que no se pierda el importe
        SaleItem rest;
        rest.title = "Soft Restaurant #" + number;
        rest.quantity = 1;
        rest.unitPrice = sum = total;
        sale.items << rest;
    }
    if (sum < 0.005) return;
    const double factor = total / sum;
    double left = total;
    int last = 0; // el último con importe lleva los centavos del redondeo
    for (int i = 0; i < sale.items.size(); ++i)
        if (sale.items[i].quantity * sale.items[i].unitPrice - sale.items[i].discount > 0.005) last = i;
    for (int i = 0; i < sale.items.size(); ++i) {
        SaleItem &it = sale.items[i];
        const double line = i == last ? 0 : cents((it.quantity * it.unitPrice - it.discount) * factor);
        if (factor > 1) it.unitPrice *= factor; // el total lleva algo que el precio no (impuesto)
        it.discount = it.quantity * it.unitPrice - line;
        left -= line;
    }
    sale.items[last].discount -= left;
    for (SaleItem &it : sale.items) {
        if (std::abs(it.discount) < 1e-6) it.discount = 0;
        sale.totalDiscount += it.discount;
    }
}

QVector<Sale> sales(const Tables &tables, const QHash<QString, Product> &products, int *skipped, QSet<QString> *unknown) {
    const Table details = tables.value("cheqdet");
    QHash<QString, QVector<int>> lines;
    for (int i = 0; i < details.rows.size(); ++i) lines[details.rows[i]["foliodet"]] << i;
    const auto date = [](const QString &v) { return QDateTime::fromString(v.left(19), Qt::ISODate); }; // hora local, aunque traiga zona
    QVector<Sale> out;
    for (const auto &row : tables.value("cheques").rows) {
        Sale sale;
        sale.timestamp = date(row["cierre"]);
        if (!sale.timestamp.isValid() || sale.timestamp.date().year() < 1990) sale.timestamp = date(row["fecha"]); // FoxPro: fecha vacía = 1899
        bool ok = false;
        const double total = cents(row["total"].toDouble(&ok));
        if (yes(row["cancelado"]) || !yes(row["pagado"]) || !sale.timestamp.isValid() || !ok || total < 0) {
            ++*skipped;
            continue;
        }
        sale.uuid = "softrestaurant-" + row["folio"] + "-" + row["fecha"]; // importarla otra vez no la duplica
        sale.sellerName = "Soft Restaurant";
        for (int i : lines.value(row["folio"])) {
            const auto &line = details.rows[i];
            SaleItem it;
            it.quantity = line["cantidad"].toDouble();
            it.unitPrice = line["precio"].toDouble();
            if (it.quantity <= 0 || (it.unitPrice <= 0 && yes(line["modificador"]))) continue; // "sin cebolla"
            const QString code = line["idproducto"];
            if (const auto p = products.constFind(code); p != products.cend()) {
                it.productId = p->id;
                it.title = p->title;
                if (p->soldByWeight) { // allá en kg o litros
                    it.quantity *= 1000;
                    it.unitPrice /= 1000;
                }
            } else {
                it.title = code;
                unknown->insert(code);
            }
            it.discount = it.quantity * it.unitPrice * line["descuento"].toDouble() / 100; // viene en porcentaje
            sale.items << it;
        }
        matchTotal(sale, total, row["numcheque"].isEmpty() ? row["folio"] : row["numcheque"]);

        double left = total; // la propina no es venta: ningún medio pasa del total
        const auto part = [&](const char *column) {
            const double v = qBound(0.0, cents(row[column].toDouble()), left);
            left = cents(left - v);
            return v;
        };
        sale.cardAmount = part("tarjeta");
        sale.valeAmount = part("vales");
        sale.transferAmount = part("otros"); // no fue efectivo, y es el medio más parecido
        const int kinds = (sale.cardAmount > 0) + (sale.valeAmount > 0) + (sale.transferAmount > 0) + (left > 0);
        if (kinds > 1) sale.paymentMethod = "mixto";
        else if (sale.cardAmount > 0) sale.paymentMethod = "tarjeta";
        else if (sale.valeAmount > 0) sale.paymentMethod = "vales";
        else if (sale.transferAmount > 0) sale.paymentMethod = "transferencia";
        out << sale;
    }
    return out;
}
}
