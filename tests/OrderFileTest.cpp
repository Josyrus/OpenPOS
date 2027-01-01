#include <QTest>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QXmlStreamReader>
#include "../src/services/include/OrderFile.h"

class OrderFileTest : public QObject {
    Q_OBJECT
private slots:
    void savesEachFormat_data() {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("part");   // donde va la tabla
        QTest::addColumn<QString>("number"); // cómo queda la cantidad
        QTest::newRow("odt") << "pedido.odt" << "content.xml" << "1.5";
        QTest::newRow("ods") << "pedido.ods" << "content.xml" << "office:value-type=\"float\" office:value=\"1.5\"";
        QTest::newRow("xlsx") << "pedido.XLSX" << "xl/worksheets/sheet1.xml" << "<v>1.5</v>";
    }

    void savesEachFormat() {
        QFETCH(QString, name);
        QFETCH(QString, part);
        QFETCH(QString, number);
        QTemporaryDir dir;
        // OPENPOS_KEEP_ORDERS=carpeta: los deja ahí, para abrirlos con otro programa.
        const QString keep = qEnvironmentVariable("OPENPOS_KEEP_ORDERS"), path = (keep.isEmpty() ? dir.path() : keep) + "/" + name;
        const QVector<QStringList> rows{{"Código", "Producto", "Pedir", "Unidad"}, {"0750123", "Piña <b> & café\x01", "3", "Pieza"}, {"02", "Queso", "1.5", "kg"}};
        QVERIFY(saveOrderFile(path, {"Pedido de Mi Tienda", "Para: Ana"}, rows, 2));
        QVERIFY(!saveOrderFile(dir.filePath("no/existe/" + name), {"x"}, rows, 2));

        const QString unzip = QStandardPaths::findExecutable("unzip");
        if (unzip.isEmpty()) QSKIP("Sin unzip no se revisa el contenido");
        QProcess p;
        p.start(unzip, {"-t", path}); // revisa la suma de cada archivo
        QVERIFY(p.waitForFinished());
        QVERIFY2(p.exitCode() == 0, p.readAll().constData());
        p.start(unzip, {"-p", path, part});
        QVERIFY(p.waitForFinished() && p.exitCode() == 0);
        const QByteArray bytes = p.readAllStandardOutput();
        QXmlStreamReader xml(bytes);
        while (!xml.atEnd()) xml.readNext();
        QVERIFY2(!xml.hasError(), qPrintable(xml.errorString()));
        const QString text = QString::fromUtf8(bytes);
        QVERIFY(text.contains("Pedido de Mi Tienda") && text.contains("Piña &lt;b&gt; &amp; café") && text.contains("0750123"));
        QVERIFY(text.contains(number));
        QVERIFY(!text.contains("office:value=\"0750123\"") && !text.contains("<v>0750123</v>")); // perdería el cero
    }

    void savesCsv() {
        QTemporaryDir dir;
        QFile f(dir.filePath("pedido.csv"));
        QVERIFY(saveOrderFile(f.fileName(), {"Pedido"}, {{"Producto", "Pedir"}, {"Piña, fresca", "3"}}, 1));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QByteArray("\xEF\xBB\xBF" "Producto,Pedir\r\n\"Piña, fresca\",3\r\n"));
    }
};

QTEST_MAIN(OrderFileTest)
#include "OrderFileTest.moc"
