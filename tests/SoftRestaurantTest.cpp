#include <QTest>
#include <QTemporaryDir>
#include <QtEndian>
#include <zlib.h>
#include "SpanishTexts.h"
#include "../src/services/include/SoftRestaurant.h"

// Los datos son inventados; los nombres de tablas y columnas son los de la base de Soft Restaurant.
class SoftRestaurantTest : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;

    // ZIP comprimido, como lo arma cualquier programa.
    QString zip(const QList<std::pair<QString, QByteArray>> &files, int flags = 0) {
        QByteArray out, central;
        const auto put = [](QByteArray &to, quint32 v, int bytes) {
            const quint32 le = qToLittleEndian(v);
            to.append(reinterpret_cast<const char *>(&le), bytes);
        };
        for (const auto &[name, data] : files) {
            const QByteArray packed = qCompress(data).mid(6).chopped(4); // sin el tamaño de Qt ni la cabecera y suma de zlib
            QByteArray info;
            put(info, flags, 2);
            put(info, 8, 2);
            put(info, 0, 4);
            put(info, crc32(0, reinterpret_cast<const Bytef *>(data.constData()), data.size()), 4);
            put(info, packed.size(), 4);
            put(info, data.size(), 4);
            put(info, name.size(), 2);
            put(info, 0, 2);
            central += "PK\x01\x02" + QByteArray("\x14\0\x14\0", 4) + info + QByteArray(10, '\0');
            put(central, out.size(), 4);
            central += name.toLatin1();
            out += "PK\x03\x04" + QByteArray("\x14\0", 2) + info + name.toLatin1() + packed;
        }
        const int start = out.size();
        out += central + "PK\x05\x06" + QByteArray(4, '\0');
        put(out, files.size(), 2);
        put(out, files.size(), 2);
        put(out, central.size(), 4);
        put(out, start, 4);
        put(out, 0, 2);
        QFile f(m_dir.filePath("prueba.zip"));
        if (!f.open(QIODevice::WriteOnly) || f.write(out) != out.size()) qFatal("No se pudo escribir el ZIP");
        return f.fileName();
    }

    // Como CURSORTOXML de FoxPro: Windows-1252, el esquema y luego las filas.
    static QByteArray xml(const QByteArray &rows, const QByteArray &columns = {}) {
        QByteArray schema;
        for (const QByteArray &c : columns.split(' ')) schema += "<xsd:element name=\"" + c + "\"/>";
        return "<?xml version=\"1.0\" encoding=\"Windows-1252\" standalone=\"yes\"?>\r\n<VFPData>"
               "<xsd:schema id=\"VFPData\" xmlns:xsd=\"http://www.w3.org/2001/XMLSchema\">" + schema + "</xsd:schema>" + rows + "</VFPData>";
    }

    static QByteArray cheque(const QByteArray &folio, const QByteArray &total, const QByteArray &more, const QByteArray &paid = "true",
                             const QByteArray &cancelled = "false") {
        return "<cheques><folio>" + folio + "</folio><numcheque>9" + folio + "</numcheque><fecha>2026-12-30T20:00:00</fecha>"
               "<cierre>2026-12-30T21:30:00</cierre><pagado>" + paid + "</pagado><cancelado>" + cancelled + "</cancelado><total>" + total
               + "</total>" + more + "</cheques>";
    }
    static QByteArray line(const QByteArray &folio, const QByteArray &code, const QByteArray &quantity, const QByteArray &price, const QByteArray &discount = "0") {
        return "<cheqdet><foliodet>" + folio + "</foliodet><idproducto>" + code + "  </idproducto><cantidad>" + quantity + "</cantidad><precio>"
               + price + "</precio><descuento>" + discount + "</descuento><modificador>false</modificador></cheqdet>";
    }

private slots:
    void initTestCase() { installSpanishTexts(); }

    void readsProducts() {
        SoftRestaurant::Tables t;
        const QString path = zip({{"PRODUCTOS.XML", xml("<productos><idproducto>01005     </idproducto><descripcion>Caf\xE9 &amp; pan</descripcion><idgrupo>01</idgrupo></productos>"
                                                        "<productos><idproducto>02</idproducto><descripcion>T\xE9</descripcion></productos>")},
                                  {"productosdetalle.xml", xml("<productosdetalle><idproducto>01005</idproducto><precio>45.5000</precio><bloqueado>false</bloqueado></productosdetalle>"
                                                               "<productosdetalle><idproducto>02</idproducto><precio>20</precio><bloqueado>true</bloqueado></productosdetalle>")},
                                  {"grupos.xml", xml("<grupos><idgrupo>01</idgrupo><descripcion>Bebidas</descripcion></grupos>")}});
        QCOMPARE(SoftRestaurant::read(path, t), QString());
        QVERIFY(!SoftRestaurant::hasSales(t));
        const auto rows = SoftRestaurant::products(t);
        QCOMPARE(rows.size(), 3);
        QCOMPARE(rows[0], QStringList({"Código de barras", "Título", "Categoría", "Precio", "Activo"}));
        QCOMPARE(rows[1], QStringList({"01005", "Café & pan", "Bebidas", "45.5000", "Sí"}));
        QCOMPARE(rows[2], QStringList({"02", "Té", "", "20", "No"}));
    }

    void readsSales() {
        SoftRestaurant::Tables t;
        const QByteArray cash = "<tarjeta>0</tarjeta><vales>0</vales><otros>0</otros>";
        const QString path = zip({{"cheques.xml", xml(cheque("1", "90", cash)                                  // 10 % en la cuenta
                                                      + cheque("2", "100", "<tarjeta>60</tarjeta><vales>0</vales><otros>0</otros>")
                                                      + cheque("3", "50", cash, "true", "true")               // cancelada
                                                      + cheque("4", "50", cash, "false")                      // sin pagar
                                                      + cheque("5", "116", "<tarjeta>130</tarjeta>")          // precio sin IVA, y la propina en la tarjeta
                                                      + cheque("6", "75", "<otros>75</otros>")                // sin renglones
                                                      + cheque("7", "10", cash)                               // no se reparte exacto
                                                      + cheque("8", "0", cash))},                             // cortesía
                                  {"cheqdet.xml", xml(line("1", "01", "2", "50") + line("2", "01", "1", "60", "50") + line("2", "99", "1", "70")
                                                      + line("5", "01", "1", "100") + line("7", "01", "1", "5") + line("7", "01", "1", "5") + line("7", "01", "1", "5")
                                                      + line("8", "KG", "0.250", "200"))}});
        QCOMPARE(SoftRestaurant::read(path, t), QString());
        QVERIFY(SoftRestaurant::hasSales(t));
        Product coffee, cheese;
        coffee.id = 7;
        coffee.title = "Café";
        cheese.id = 8;
        cheese.title = "Queso";
        cheese.soldByWeight = ByWeight;
        int skipped = 0;
        QSet<QString> unknown;
        const QVector<Sale> s = SoftRestaurant::sales(t, {{"01", coffee}, {"KG", cheese}}, &skipped, &unknown);
        QCOMPARE(skipped, 2);
        QCOMPARE(unknown, QSet<QString>{"99"});
        QCOMPARE(s.size(), 6);
        const double totals[] = {90, 100, 116, 75, 10, 0};
        for (int i = 0; i < s.size(); ++i) QCOMPARE(s[i].total(), totals[i]);

        QCOMPARE(s[0].timestamp, QDateTime(QDate(2026, 12, 30), QTime(21, 30)));
        QCOMPARE(s[0].items[0].productId, 7);
        QCOMPARE(s[0].items[0].title, QString("Café"));
        QCOMPARE(s[0].totalDiscount, 10.0);
        QCOMPARE(s[0].paymentMethod, QString("efectivo"));
        QCOMPARE(s[1].paymentMethod, QString("mixto"));
        QCOMPARE(s[1].cardAmount, 60.0);
        QCOMPARE(s[1].items[0].subtotal(), 30.0);
        QCOMPARE(s[1].items[1].title, QString("99"));
        QCOMPARE(s[1].items[1].productId, -1);
        QCOMPARE(s[2].paymentMethod, QString("tarjeta"));
        QCOMPARE(s[2].cardAmount, 116.0);
        QCOMPARE(s[2].totalDiscount, 0.0);
        QCOMPARE(s[3].paymentMethod, QString("transferencia"));
        QCOMPARE(s[3].items[0].title, QString("Soft Restaurant #96"));
        QCOMPARE(s[5].items[0].quantity, 250.0); // gramos
        QVERIFY(s[0].uuid != s[1].uuid);
    }

    void rejectsWhatItCannotRead() {
        SoftRestaurant::Tables t;
        QVERIFY(SoftRestaurant::read(zip({{"otro.xml", xml("")}}), t).contains("otro.xml"));
        t.clear(); // otra versión, con otros nombres: dice cuáles faltan y cuáles trae
        const QString error = SoftRestaurant::read(zip({{"cheques.xml", xml("<cheques><folio>1</folio><importe>5</importe></cheques>")}, {"cheqdet.xml", xml("")}}), t);
        QVERIFY2(error.contains("total") && error.contains("importe"), qPrintable(error));
        t.clear(); // un valor nulo no aparece en la fila, pero la columna sí está en el esquema
        QCOMPARE(SoftRestaurant::read(zip({{"cheques.xml", xml(cheque("1", "5", ""), "folio tarjeta")}, {"cheqdet.xml", xml("")}}), t), QString());
        t.clear();
        const QString path = zip({{"productos.xml", xml("<productos/>")}});
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadWrite));
        const QByteArray whole = f.readAll();
        for (int size = 0; size < whole.size(); ++size) { // cortado en cualquier punto: error, no cierre
            QVERIFY(f.resize(0) && f.seek(0) && f.write(whole.left(size)) == size && f.flush());
            QVERIFY(!SoftRestaurant::read(path, t).isEmpty());
        }
        QVERIFY(!SoftRestaurant::read(zip({{"productos.xml", xml("")}}, 1), t).isEmpty()); // con contraseña
    }
};

QTEST_GUILESS_MAIN(SoftRestaurantTest)
#include "SoftRestaurantTest.moc"
