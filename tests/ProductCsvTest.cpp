#include <QTest>
#include "SpanishTexts.h"
#include "../src/services/include/ProductCsv.h"

using namespace ProductCsv;

class ProductCsvTest : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { installSpanishTexts(); }

    void parsesExcelStyles() {
        // Excel en español: punto y coma, comillas con salto de línea y "" escapadas, CRLF.
        const auto rows = parse("Título;Precio\r\n\"Leche \"\"Lala\"\"\nentera\";1,5\r\n");
        QCOMPARE(rows.size(), 2);
        QCOMPARE(rows[1], QStringList({"Leche \"Lala\"\nentera", "1,5"}));
        QCOMPARE(parse("sep=;\na;b\n").first(), QStringList({"a", "b"}));
        QCOMPARE(decode("\xEF\xBB\xBF" "a\xC3\xB1o"), QString("año"));
        QCOMPARE(decode("a\xF1o"), QString("año")); // ANSI
    }

    void roundTrip() {
        Product p;
        p.barcode = "7501234567890"; // 13 dígitos: Excel lo volvería 7.5E+12
        p.title = "=HYPERLINK(\"x\")"; // no debe ejecutarse como fórmula
        p.description = "a, b";
        p.category = "Lácteos";
        p.price = 0.0125; // por gramo = 12.50 /kg
        p.cost = 0.008;
        p.soldByWeight = true;
        p.stock = -3;
        p.minStock = 4;
        p.custom["Marca"] = "Lala";
        p.wholesale = {{5000, 0.011}, {12500, 0.0095}};
        const QString csv = toCsv({FieldNames + QStringList{"Marca"}, fields(p) + QStringList{"Lala"}});
        QVERIFY(csv.contains("\"=\"\"7501234567890\"\"\""));
        QVERIFY(csv.contains("'=HYPERLINK"));
        QVERIFY(csv.contains("5=11.00; 12.5=9.50")); // en kg y por kg
        QVERIFY(csv.contains(",-3,")); // negativo sigue siendo número

        const auto rows = parse(csv);
        QCOMPARE(clean(rows[1][Barcode]), p.barcode); // con este se busca el producto al importar
        QVector<QVariant> targets;
        for (int i = 0; i < FieldNames.size(); ++i) targets << i;
        targets << QString("Marca");
        Product q;
        QCOMPARE(applyRow(q, rows[1], targets), QString());
        QCOMPARE(q.barcode, p.barcode);
        QCOMPARE(q.title, p.title);
        QCOMPARE(q.description, p.description);
        QCOMPARE(q.category, p.category);
        QCOMPARE(q.price, p.price);
        QCOMPARE(q.cost, p.cost);
        QCOMPARE(q.stock, p.stock);
        QCOMPARE(q.minStock, p.minStock);
        QCOMPARE(fields(q), fields(p));
        QCOMPARE(q.wholesale.keys(), p.wholesale.keys());
        QVERIFY(q.soldByWeight && q.active && !q.trackStock);
        QCOMPARE(q.custom.value("Marca").toString(), QString("Lala"));
    }

    void customTypes() {
        QString e;
        QCOMPARE(normalizeCustom("numero", "1,5", &e), QString("1.5"));
        QCOMPARE(normalizeCustom("fecha", "31/12/2026 00:00", &e), QString("2026-12-31"));
        QCOMPARE(normalizeCustom("sino", "si", &e), QString("Sí"));
        for (const char *yes : {"Yes", "Oui", "Sim", "是"}) QCOMPARE(normalizeCustom("sino", yes, &e), QString("Sí")); // exportado en otro idioma
        for (const char *no : {"No", "Non", "Não", "否"}) QCOMPARE(normalizeCustom("sino", no, &e), QString("No"));
        QCOMPARE(normalizeCustom("sino", "0", &e), QString("No"));
        QCOMPARE(normalizeCustom("numero", "", &e), QString()); // vacío es válido
        QVERIFY(e.isEmpty());
        normalizeCustom("numero", "abc", &e);
        QVERIFY(e.contains("no es un número"));

        QCOMPARE(guessType({"1", "2,5", ""}), QString("numero"));
        QCOMPARE(guessType({"01/02/2026", "2026-03-04"}), QString("fecha"));
        QCOMPARE(guessType({"Sí", "no"}), QString("sino"));
        QCOMPARE(guessType({"Lala", "1"}), QString("texto"));
        QCOMPARE(guessType({"", ""}), QString("texto"));

        const QVector<QVariant> targets{int(Title), int(Price), QString("Peso")};
        Product p;
        QCOMPARE(applyRow(p, {"Pan", "5", "1,25"}, targets, {{"Peso", "numero"}}), QString());
        QCOMPARE(p.custom.value("Peso").toString(), QString("1.25"));
        // valor que no es del tipo: la fila sí entra, el valor no se toca y queda el aviso
        QStringList warnings;
        QCOMPARE(applyRow(p, {"Pan", "5", "mucho"}, targets, {{"Peso", "numero"}}, &warnings), QString());
        QCOMPARE(p.custom.value("Peso").toString(), QString("1.25"));
        QCOMPARE(warnings.size(), 1);
        QVERIFY(warnings.first().startsWith("Peso: "));
        Product fresh;
        QCOMPARE(applyRow(fresh, {"Pan", "5", "mucho"}, targets, {{"Peso", "numero"}}), QString());
        QVERIFY(!fresh.custom.contains("Peso"));
    }

    void wholesale() {
        const QVector<QVariant> targets{int(Wholesale), int(Title), int(Price)}; // antes que el precio: el orden no importa
        Product p;
        QCOMPARE(applyRow(p, {"12=9,50; 50 = $8;", "Pan", "10"}, targets), QString());
        const QMap<double, double> tiers{{12, 9.5}, {50, 8}};
        QCOMPARE(p.wholesale, tiers);
        QCOMPARE(applyRow(p, {"", "Pan", "10"}, targets), QString());
        QCOMPARE(p.wholesale, tiers); // vacía conserva
        for (const char *bad : {"12", "abc=9", "12=10", "12=0", "1=9", "2.5=9", "12=9; 12=8"})
            QVERIFY2(applyRow(p, {bad, "Pan", "10"}, targets).contains("mayoreo"), bad);
        QCOMPARE(p.wholesale, tiers);
    }

    void cost() {
        const QVector<QVariant> targets{int(Cost), int(Title), int(Price)};
        Product p;
        QCOMPARE(applyRow(p, {"$6,50", "Pan", "10"}, targets), QString());
        QCOMPARE(p.cost, 6.5);
        QCOMPARE(applyRow(p, {"", "Pan", "10"}, targets), QString());
        QCOMPARE(p.cost, 6.5); // vacía conserva
        QVERIFY(applyRow(p, {"-1", "Pan", "10"}, targets).contains("costo"));
    }

    void rowErrorsAndEmptyCells() {
        const QVector<QVariant> targets{int(Barcode), int(Title), int(Price), QVariant()};
        Product existing;
        existing.title = "Pan";
        existing.price = 5;
        QCOMPARE(applyRow(existing, {"123", "", "$7.50", "ignorada"}, targets), QString());
        QCOMPARE(existing.title, QString("Pan")); // vacía conserva
        QCOMPARE(existing.price, 7.5);
        Product p;
        QVERIFY(applyRow(p, {"7.50123E+12", "X", "1"}, targets).contains("notación científica"));
        QVERIFY(applyRow(p, {"", "X", "abc"}, targets).contains("no es un número"));
        Product untitled;
        QVERIFY(applyRow(untitled, {"", "", "3"}, targets).contains("título"));
        bool ok;
        QCOMPARE(parseNumber("1,234.50", &ok), 1234.5);
    }
};

QTEST_GUILESS_MAIN(ProductCsvTest)
#include "ProductCsvTest.moc"
