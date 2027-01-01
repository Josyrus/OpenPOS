#include "include/OrderFile.h"
#include "include/ProductCsv.h"
#include <QBuffer>
#include <QSaveFile>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextDocumentWriter>
#include <QTextTable>
#include <QtEndian>
#include <zlib.h>

namespace {
// ZIP sin comprimir: un pedido pesa unos KB. Los nombres son solo ASCII.
QByteArray zip(const QVector<std::pair<QByteArray, QByteArray>> &files) {
    const auto put = [](QByteArray &to, quint32 value, int bytes) {
        const quint32 le = qToLittleEndian(value);
        to.append(reinterpret_cast<const char *>(&le), bytes);
    };
    QByteArray out, central;
    for (const auto &[name, data] : files) {
        QByteArray info;
        put(info, 20, 2); // versión para abrirlo: 2.0
        put(info, 0, 4);  // sin opciones, sin comprimir
        put(info, 0x00210000, 4); // 1 de enero de 1980: no se usa, pero debe ser válida
        put(info, crc32(0, reinterpret_cast<const Bytef *>(data.constData()), uInt(data.size())), 4);
        put(info, data.size(), 4);
        put(info, data.size(), 4);
        put(info, name.size(), 2);
        put(info, 0, 2);
        central += "PK\x01\x02";
        put(central, 20, 2);
        central += info + QByteArray(10, '\0');
        put(central, out.size(), 4);
        central += name;
        out += "PK\x03\x04" + info + name + data;
    }
    const auto start = out.size();
    out += central + "PK\x05\x06" + QByteArray(4, '\0');
    put(out, files.size(), 2);
    put(out, files.size(), 2);
    put(out, central.size(), 4);
    put(out, start, 4);
    put(out, 0, 2);
    return out;
}

const QByteArray Xml = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n";

QByteArray escaped(QString text) {
    text.removeIf([](QChar c) { return c < ' ' || c.unicode() >= 0xFFFE; }); // no se permiten en un XML
    return text.toHtmlEscaped().toUtf8();
}

// Las columnas caben a lo ancho de una hoja carta. Encabezado, un renglón en blanco y la tabla. cell(texto, negritas, número) arma cada celda.
template <typename Cell>
QByteArray sheetRows(const QStringList &heading, const QVector<QStringList> &rows, int numbers, const QByteArray &open, const QByteArray &close, Cell cell) {
    QByteArray out;
    for (int i = 0; i < heading.size(); ++i) out += open + cell(escaped(heading[i]), i == 0, false) + close;
    out += open + cell({}, false, false) + close;
    for (int r = 0; r < rows.size(); ++r) {
        out += open;
        for (int c = 0; c < rows[r].size(); ++c) out += cell(escaped(rows[r][c]), r == 0, r > 0 && c == numbers);
        out += close;
    }
    return out;
}

QByteArray ods(const QStringList &heading, const QVector<QStringList> &rows, int numbers) {
    const QByteArray type = "application/vnd.oasis.opendocument.spreadsheet";
    const auto cell = [](const QByteArray &text, bool bold, bool number) {
        return "<table:table-cell" + QByteArray(bold ? " table:style-name=\"bold\"" : "")
               + (number ? " office:value-type=\"float\" office:value=\"" + text + "\"" : QByteArray(" office:value-type=\"string\"")) + "><text:p>" + text + "</text:p></table:table-cell>";
    };
    const QByteArray content = Xml + "<office:document-content xmlns:office=\"urn:oasis:names:tc:opendocument:xmlns:office:1.0\""
        " xmlns:table=\"urn:oasis:names:tc:opendocument:xmlns:table:1.0\" xmlns:text=\"urn:oasis:names:tc:opendocument:xmlns:text:1.0\""
        " xmlns:style=\"urn:oasis:names:tc:opendocument:xmlns:style:1.0\" xmlns:fo=\"urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0\""
        " office:version=\"1.2\"><office:automatic-styles>"
        "<style:style style:name=\"narrow\" style:family=\"table-column\"><style:table-column-properties style:column-width=\"3.5cm\"/></style:style>"
        "<style:style style:name=\"small\" style:family=\"table-column\"><style:table-column-properties style:column-width=\"2.3cm\"/></style:style>"
        "<style:style style:name=\"wide\" style:family=\"table-column\"><style:table-column-properties style:column-width=\"7.5cm\"/></style:style>"
        "<style:style style:name=\"bold\" style:family=\"table-cell\"><style:text-properties fo:font-weight=\"bold\"/></style:style>"
        "</office:automatic-styles><office:body><office:spreadsheet><table:table table:name=\"1\">"
        "<table:table-column table:style-name=\"narrow\"/><table:table-column table:style-name=\"wide\"/>"
        "<table:table-column table:style-name=\"small\" table:number-columns-repeated=\"2\"/>"
        + sheetRows(heading, rows, numbers, "<table:table-row>", "</table:table-row>", cell)
        + "</table:table></office:spreadsheet></office:body></office:document-content>";
    const QByteArray manifest = Xml + "<manifest:manifest xmlns:manifest=\"urn:oasis:names:tc:opendocument:xmlns:manifest:1.0\" manifest:version=\"1.2\">"
        "<manifest:file-entry manifest:full-path=\"/\" manifest:version=\"1.2\" manifest:media-type=\"" + type + "\"/>"
        "<manifest:file-entry manifest:full-path=\"content.xml\" manifest:media-type=\"text/xml\"/></manifest:manifest>";
    return zip({{"mimetype", type}, {"content.xml", content}, {"META-INF/manifest.xml", manifest}}); // mimetype va primero
}

QByteArray xlsx(const QStringList &heading, const QVector<QStringList> &rows, int numbers) {
    const QByteArray main = "http://schemas.openxmlformats.org/spreadsheetml/2006/main", types = "application/vnd.openxmlformats-officedocument.spreadsheetml.",
                     relations = "http://schemas.openxmlformats.org/officeDocument/2006/relationships",
                     package = "http://schemas.openxmlformats.org/package/2006/";
    const auto cell = [](const QByteArray &text, bool bold, bool number) {
        const QByteArray style = bold ? " s=\"1\"" : "";
        return number ? "<c" + style + "><v>" + text + "</v></c>"
                      : "<c" + style + " t=\"inlineStr\"><is><t xml:space=\"preserve\">" + text + "</t></is></c>";
    };
    const auto relation = [&](const QByteArray &id, const QByteArray &kind, const QByteArray &target) {
        return "<Relationship Id=\"" + id + "\" Type=\"" + relations + "/" + kind + "\" Target=\"" + target + "\"/>";
    };
    const auto related = [&](const QByteArray &list) { return Xml + "<Relationships xmlns=\"" + package + "relationships\">" + list + "</Relationships>"; };
    return zip({
        {"[Content_Types].xml", Xml + "<Types xmlns=\"" + package + "content-types\">"
            "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
            "<Override PartName=\"/xl/workbook.xml\" ContentType=\"" + types + "sheet.main+xml\"/>"
            "<Override PartName=\"/xl/worksheets/sheet1.xml\" ContentType=\"" + types + "worksheet+xml\"/>"
            "<Override PartName=\"/xl/styles.xml\" ContentType=\"" + types + "styles+xml\"/></Types>"},
        {"_rels/.rels", related(relation("r1", "officeDocument", "xl/workbook.xml"))},
        {"xl/workbook.xml", Xml + "<workbook xmlns=\"" + main + "\" xmlns:r=\"" + relations + "\"><sheets><sheet name=\"1\" sheetId=\"1\" r:id=\"r1\"/></sheets></workbook>"},
        {"xl/_rels/workbook.xml.rels", related(relation("r1", "worksheet", "worksheets/sheet1.xml") + relation("r2", "styles", "styles.xml"))},
        {"xl/styles.xml", Xml + "<styleSheet xmlns=\"" + main + "\"><fonts count=\"2\"><font><sz val=\"11\"/><name val=\"Calibri\"/></font>"
            "<font><b/><sz val=\"11\"/><name val=\"Calibri\"/></font></fonts>"
            "<fills count=\"2\"><fill><patternFill patternType=\"none\"/></fill><fill><patternFill patternType=\"gray125\"/></fill></fills>"
            "<borders count=\"1\"><border><left/><right/><top/><bottom/><diagonal/></border></borders>"
            "<cellStyleXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\"/></cellStyleXfs>"
            "<cellXfs count=\"2\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\"/>"
            "<xf numFmtId=\"0\" fontId=\"1\" fillId=\"0\" borderId=\"0\" xfId=\"0\" applyFont=\"1\"/></cellXfs></styleSheet>"},
        {"xl/worksheets/sheet1.xml", Xml + "<worksheet xmlns=\"" + main + "\"><cols><col min=\"1\" max=\"1\" width=\"17\" customWidth=\"1\"/>"
            "<col min=\"2\" max=\"2\" width=\"36\" customWidth=\"1\"/><col min=\"3\" max=\"4\" width=\"10\" customWidth=\"1\"/></cols><sheetData>"
            + sheetRows(heading, rows, numbers, "<row>", "</row>", cell) + "</sheetData></worksheet>"}});
}

QByteArray odt(const QStringList &heading, const QVector<QStringList> &rows) {
    QTextDocument doc;
    QTextCursor at(&doc);
    QTextCharFormat plain, bold, title;
    bold.setFontWeight(QFont::Bold);
    title.setFontWeight(QFont::Bold);
    title.setFontPointSize(16);
    for (int i = 0; i < heading.size(); ++i) {
        at.insertText(heading[i], i == 0 ? title : plain);
        at.insertBlock();
    }
    QTextTableFormat format;
    format.setBorder(1);
    format.setBorderCollapse(true);
    format.setCellPadding(4);
    format.setWidth(QTextLength(QTextLength::PercentageLength, 100));
    format.setHeaderRowCount(1);
    QTextTable *table = at.insertTable(rows.size(), rows.first().size(), format);
    for (int r = 0; r < rows.size(); ++r)
        for (int c = 0; c < rows[r].size(); ++c) table->cellAt(r, c).firstCursorPosition().insertText(rows[r][c], r == 0 ? bold : plain);
    QBuffer odf; // en memoria: al terminar, Qt cierra el dispositivo, y QSaveFile aborta el programa si lo cierran
    return odf.open(QIODevice::WriteOnly) && QTextDocumentWriter(&odf, "ODF").write(&doc) ? odf.data() : QByteArray();
}
} // namespace

bool saveOrderFile(const QString &path, const QStringList &heading, const QVector<QStringList> &rows, int numbers) {
    const QByteArray data = path.endsWith(".ods", Qt::CaseInsensitive)    ? ods(heading, rows, numbers)
                            : path.endsWith(".xlsx", Qt::CaseInsensitive) ? xlsx(heading, rows, numbers)
                            : path.endsWith(".csv", Qt::CaseInsensitive)  ? "\xEF\xBB\xBF" + ProductCsv::toCsv(rows).toUtf8() // BOM: Excel lee bien los acentos
                                                                          : odt(heading, rows);
    QSaveFile file(path);
    return !data.isEmpty() && file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
}
