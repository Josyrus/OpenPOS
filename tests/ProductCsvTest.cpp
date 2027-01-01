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
        p.soldByWeight = ByWeight;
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

    void supplierPriceList() {
        // Cotizador real de un proveedor: títulos arriba, nombres propios de columna y una columna sin nombre.
        auto rows = parse("PRECIOS MAYOREO ,,,,,,,,\nV06042026,,,,,,,,\n"
                          "codigo,Linea ,descripcion,Tipo de Vta,cantidad,Precio Publico,total precio publico,, total mayorista \n"
                          "407,Cuerpo,GEL PEACH,A granel ,,1145,0,\"1,007.60\",0.00\n"
                          "104,Linea Cosme,Desodorante,Pieza,,155,0,136.40,0.00\n");
        QCOMPARE(headerRow(rows), 2);
        QCOMPARE(headerRow({{"Título", "Precio"}, {"Pan", "5"}}), 0);
        QCOMPARE(headerRow({{"Título"}, {"Pan"}}), 0);

        QVector<QStringList> names;
        for (const QString &name : FieldNames) names << QStringList{name};
        const QVector<int> guessed = guessFields(rows[2], rows.mid(3), names);
        QCOMPARE(guessed, QVector<int>({Barcode, Category, Title, SoldByWeight, -1, Price, -1, -1, -1}));
        // Con los nombres propios, los alias no estorban y la descripción sigue siendo descripción.
        QCOMPARE(guessFields({"Línea", "Categoría", "Título", "Descripción"}, {}, names), QVector<int>({-1, Category, Title, Description}));

        QVector<QVariant> targets;
        for (int f : guessed) targets << (f < 0 ? QVariant() : QVariant(f));
        targets[7] = int(Wholesale);
        rows[3][7].prepend("5="); // la cantidad la pregunta el diálogo de importar
        Product bulk, piece;
        QCOMPARE(applyRow(bulk, rows[3], targets), QString());
        QVERIFY(bulk.soldByWeight);
        QCOMPARE(bulk.barcode, QString("407"));
        QCOMPARE(bulk.title, QString("GEL PEACH"));
        QCOMPARE(bulk.price, 1.145); // por gramo
        QCOMPARE(bulk.wholesale.value(5000), 1.0076);
        targets[7] = int(Cost);
        QCOMPARE(applyRow(piece, rows[4], targets), QString());
        QVERIFY(!piece.soldByWeight);
        QCOMPARE(piece.category, QString("Linea Cosme"));
        QCOMPARE(piece.price, 155.0);
        QCOMPARE(piece.cost, 136.4);
    }

    void otherPrograms() {
        QVector<QStringList> names;
        for (const QString &name : FieldNames) names << QStringList{name};
        // Cabecera de la plantilla de eleventa, la misma con la que exporta su catálogo.
        auto rows = parse("Codigo,Descripcion,Precio Costo,Precio Venta,Precio Mayoreo,Departamento,Existencia,Inv. Minimo,Inv. Máximo,Tipo de Venta\n"
                          "01,Pan,10,15,12.5,Prueba,10,3,10,UNIDAD\n"
                          "02,Queso,85,\"$1,200.00\",1200,Prueba,5.5,4,10,GRANEL\n"
                          "03,Sal,1,2,0,Prueba,1,1,1,UNIDAD\n");
        const QStringList headers = rows.takeFirst();
        const QVector<int> guessed = guessFields(headers, rows, names);
        QCOMPARE(guessed, QVector<int>({Barcode, Title, Cost, Price, Wholesale, Category, Stock, MinStock, -1, SoldByWeight}));
        adaptEleventa(headers, guessed, rows);
        QCOMPARE(rows[0][4], QString("12.5"));
        QCOMPARE(rows[1][4], QString()); // igual al de venta: no hay mayoreo
        QCOMPARE(rows[2][4], QString());
        QVector<QVariant> targets;
        for (int f : guessed) targets << (f < 0 ? QVariant() : QVariant(f));
        rows[0][4].prepend("12=");
        Product piece, bulk;
        QCOMPARE(applyRow(piece, rows[0], targets), QString());
        QCOMPARE(piece.stock, 10.0);
        QCOMPARE(piece.minStock, 3.0);
        QCOMPARE(piece.cost, 10.0);
        QCOMPARE(applyRow(bulk, rows[1], targets), QString());
        QCOMPARE(bulk.price, 1.2); // por gramo
        QCOMPARE(bulk.stock, 5500.0); // gramos
        QCOMPARE(bulk.minStock, 4000.0);
        // Un CSV propio ya trae gramos: no se toca.
        QVector<QStringList> own{{"Queso", "Sí", "5500"}};
        adaptEleventa({"Título", "Por peso", "Existencias"}, {Title, SoldByWeight, Stock}, own);
        QCOMPARE(own[0][2], QString("5500"));
        // Soft Restaurant
        QCOMPARE(guessFields({"Clave", "Descripción", "Grupo", "Precio sin impuesto", "Precio con impuesto"}, {}, names),
                 QVector<int>({Barcode, Title, Category, -1, Price}));
    }

    void interpretsSaleType() {
        for (const char *v : {"A granel ", "PESO", "por peso", "Kg.", "Venta por kilo", "Weight"}) QVERIFY2(saleByWeight(v) == ByWeight, v);
        for (const char *v : {"Litros", "ML", "por litro", "Volumen", "Litres", "升"}) QVERIFY2(saleByWeight(v) == ByVolume, v);
        for (const char *v : {"Pieza", "unidad", "Por unidad", "PZA.", "Unité"}) QVERIFY2(saleByWeight(v) == ByPiece, v);
        for (const char *v : {"", "Lala", "unidad/peso", "bolsa 1 kg", "no granel", "L", "kg/litro"}) QVERIFY2(!saleByWeight(v), v);

        // Por el contenido, con cualquier cabecera; una columna con otros textos no cuenta.
        const QVector<QStringList> names(FieldNames.size());
        const QVector<QStringList> rows{{"Unidad", "Pieza"}, {"Peso", "Bolsa 1 kg"}, {"", "Pieza"}};
        QCOMPARE(guessFields({"Modo", "Presentación"}, rows, names), QVector<int>({SoldByWeight, -1}));

        const QVector<QVariant> targets{int(Title), int(Price), int(SoldByWeight)};
        Product p;
        QCOMPARE(applyRow(p, {"Pan", "5", "Peso"}, targets), QString());
        QVERIFY(p.soldByWeight);
        QCOMPARE(applyRow(p, {"Pan", "5", "Unidad"}, targets), QString());
        QVERIFY(!p.soldByWeight);
        QCOMPARE(applyRow(p, {"Pan", "5", "Sí"}, targets), QString());
        QVERIFY(p.soldByWeight);
        QVERIFY(!applyRow(p, {"Pan", "5", "galón"}, targets).isEmpty());
        // Por volumen: el precio del archivo es por litro, y al exportar e importar sigue siendo por volumen.
        QCOMPARE(applyRow(p, {"Cloro", "18", "litro"}, targets), QString());
        QCOMPARE(p.soldByWeight, ByVolume);
        QCOMPARE(p.price, 0.018);
        Product again;
        QCOMPARE(applyRow(again, {"Cloro", "18", fields(p)[SoldByWeight]}, targets), QString());
        QCOMPARE(again.soldByWeight, ByVolume);
        // Existencias sin decir si se controlan: se cuentan. Si el archivo lo dice, se respeta.
        Product counted;
        QCOMPARE(applyRow(counted, {"Pan", "5", "8"}, {int(Title), int(Price), int(Stock)}), QString());
        QVERIFY(counted.trackStock);
        Product service;
        QCOMPARE(applyRow(service, {"Corte", "5", "8", "No"}, {int(Title), int(Price), int(Stock), int(TrackStock)}), QString());
        QVERIFY(!service.trackStock);
        QCOMPARE(Product::quantityText(1250, ByVolume), QString("1.250 L"));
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

    void wholesaleDiscount() {
        Product p;
        p.price = 155;
        applyWholesaleDiscount(p, 12, 12);
        QCOMPARE(p.wholesale.size(), 1);
        QCOMPARE(p.wholesale.value(12), 136.4);
        p.soldByWeight = ByWeight;
        p.price = 1.145; // 1145 por kg
        applyWholesaleDiscount(p, 5, 12);
        QCOMPARE(p.wholesale.size(), 1); // reemplaza
        QCOMPARE(p.wholesale.value(5000), 1.0076);
        Product cheap;
        cheap.price = 0.01;
        applyWholesaleDiscount(cheap, 12, 10); // redondeado quedaría igual al de venta
        QVERIFY(cheap.wholesale.isEmpty());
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
