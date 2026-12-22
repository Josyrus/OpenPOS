#include <QTest>
#include <QFile>
#include "../src/services/include/ThemeFile.h"

// Tema personalizado (.opostema): solo colores de la lista, y legible.
class ThemeFileTest : public QObject {
    Q_OBJECT
    const ThemeColors light{"#43a047", "#f4f6f5", "#ffffff", "#1f2a24", "#5b6a62", "#e3e8e5"};
    const ThemeColors dark{"#43a047", "#0f1311", "#181d1b", "#f1f5f2", "#b4c2ba", "#36403b"};
    QString error;
    // JSON con comillas simples: moc no entiende cadenas "..." dentro de macros.
    bool ok(QByteArray json) { error.clear(); return ThemeFile::parse(json.replace('\'', '"'), light, dark, &error).has_value(); }

private slots:
    void exampleIsValid() {
        QFile f(OPENPOS_SOURCE_DIR "/resources/temas/ejemplo.opostema");
        QVERIFY(f.open(QFile::ReadOnly));
        const auto t = ThemeFile::parse(f.readAll(), light, dark, &error);
        QVERIFY2(t, qPrintable(error));
        QCOMPARE(t->name, QString("Terracota"));
        QCOMPARE(t->dark.accent, QColor("#ff7043"));
        QCOMPARE(t->light.accent, QColor("#bf360c"));
    }

    void onlyColors() {
        QVERIFY(ok("{'openpos_tema': 1, 'acento': '#1e5aa8'}"));
        QVERIFY(!ok("{'openpos_tema': 1}"));                                     // sin acento
        QVERIFY(!ok("{'acento': '#1e5aa8'}"));                                   // no dice que es tema
        QVERIFY(!ok("{'openpos_tema': 1, 'acento': '#1e5aa8', 'qss': 'QWidget{}'}")); // nada fuera de la lista
        QVERIFY(!ok("{'openpos_tema': 1, 'acento': 'url(http://x)'}"));
        QVERIFY(!ok("{'openpos_tema': 1, 'acento': 'red'}"));
        QVERIFY(!ok("{'openpos_tema': 1, 'acento': '#1e5aa8', 'claro': {'fuente': '#000000'}}"));
        QVERIFY(!ok("no es json"));
        QVERIFY(!ok(QByteArray(ThemeFile::MaxBytes + 1, ' ')));
    }

    void buttonColors() {
        error.clear();
        const auto t = ThemeFile::parse(QByteArray("{'openpos_tema': 1, 'acento': '#1e5aa8', 'cantidad': '#00695c', 'oscuro': {'descuento': '#ffd54f'}}").replace('\'', '"'), light, dark, &error);
        QVERIFY2(t, qPrintable(error));
        QCOMPARE(t->light.success, QColor("#00695c")); // la raíz vale para los dos modos
        QCOMPARE(t->dark.success, QColor("#00695c"));
        QCOMPARE(t->dark.warning, QColor("#ffd54f"));
        QVERIFY(!t->light.warning.isValid());           // no lo trae: el de fábrica
        const auto s = ThemeFile::parse(QByteArray("{'openpos_tema': 1, 'acento': '#1e5aa8', 'cliente': '#00695c', 'oscuro': {'pedido': '#6a1b9a'}}").replace('\'', '"'), light, dark, &error);
        QVERIFY2(s, qPrintable(error));
        QCOMPARE(s->light.customer, QColor("#00695c"));
        QCOMPARE(s->dark.customer, QColor("#00695c"));
        QCOMPARE(s->dark.order, QColor("#6a1b9a"));
        QVERIFY(!s->light.order.isValid());
        QVERIFY(!ok("{'openpos_tema': 1, 'acento': '#1e5aa8', 'cliente': '#bbdefb'}")); // blanco sobre celeste
        QVERIFY(!ok("{'openpos_tema': 1, 'acento': '#1e5aa8', 'pedido': '#e1bee7'}"));
        QVERIFY(!ok("{'openpos_tema': 1, 'acento': '#1e5aa8', 'cantidad': '#a5d6a7'}"));  // blanco sobre verde claro
        QVERIFY(!ok("{'openpos_tema': 1, 'acento': '#1e5aa8', 'descuento': '#5d4037'}")); // texto oscuro sobre café
        QVERIFY(!ok("{'openpos_tema': 1, 'acento': '#1e5aa8', 'eliminar': 'red'}"));
    }

    void mustBeReadable() {
        QVERIFY(!ok("{'openpos_tema': 1, 'acento': '#1e5aa8', 'claro': {'texto': '#f0f0f0'}}")); // texto claro sobre blanco
        QVERIFY(!ok("{'openpos_tema': 1, 'acento': '#ffeb3b'}"));                               // blanco sobre amarillo
        QVERIFY(!ok("{'openpos_tema': 1, 'acento': '#1e5aa8', 'oscuro': {'fondo': '#ffffff'}}")); // texto claro de oscuro sobre blanco
        QVERIFY(ok("{'openpos_tema': 1, 'acento': '#1e5aa8', 'oscuro': {'fondo': '#000000'}}"));
    }
};

QTEST_GUILESS_MAIN(ThemeFileTest)
#include "ThemeFileTest.moc"
