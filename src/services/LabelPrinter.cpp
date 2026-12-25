#include "include/LabelPrinter.h"
#include "include/BarcodeGenerator.h"
#include <QObject>
#include <QPageSize>
#include <QPainter>
#include <QPrinter>
#include <cmath>

static constexpr double Pad = 1.5; // mm en blanco dentro de la etiqueta; también es la zona de silencio del código

// Un píxel por módulo, sin márgenes ni texto.
static QImage modules(const QString &code, int wideRatio) {
    const QImage img = BarcodeGenerator::generateCode39(code, 1, 1, wideRatio);
    return img.copy(10, 10, img.width() - 21, 1); // márgenes de 10, y el espacio tras el último carácter
}

QSize LabelPrinter::grid(const LabelOptions &o) {
    if (o.sheet.isEmpty()) return {1, 1};
    const auto fit = [&](double paper, double label) { // la última no lleva separación; 1e-6: 0.1 + 0.2 no es 0.3
        return qMax(0, int(std::floor((paper - 2 * o.margin + o.gap) / (label + o.gap) + 1e-6)));
    };
    const QSize g(fit(o.sheet.width(), o.label.width()), fit(o.sheet.height(), o.label.height()));
    return g.isEmpty() ? QSize(0, 0) : g;
}

bool LabelPrinter::barcodeFits(const QString &code, double labelWidth) {
    return modules(code, 2).width() * 25.4 / 203 <= labelWidth - 2 * Pad;
}

void LabelPrinter::draw(QPainter &painter, const QRectF &area, double mm, const Product &p, const LabelOptions &o, const QString &storeName) {
    const QRectF box = area.adjusted(Pad * mm, Pad * mm, -Pad * mm, -Pad * mm);
    struct Row { double weight; QString text; bool bold; }; // sin texto: las barras
    QVector<Row> rows;
    if (o.store && !storeName.isEmpty()) rows.append({12, storeName, false});
    if (o.title) rows.append({17, p.title, true});
    if (o.category && !p.category.isEmpty()) rows.append({12, p.category, false});
    if (o.price) rows.append({22, QString("$ %1%2").arg(p.soldByWeight ? p.price * 1000 : p.price, 0, 'f', 2).arg(p.soldByWeight ? QObject::tr("common_per_kg") : ""), true});
    if (o.bars) rows.append({40, QString(), false});
    if (o.number) rows.append({12, p.barcode, false});
    double total = 0;
    for (const Row &r : rows) total += r.weight;

    painter.save();
    painter.setClipRect(area);
    double y = box.top();
    for (const Row &r : rows) {
        const QRectF line(box.left(), y, box.width(), box.height() * r.weight / total);
        y = line.bottom();
        if (r.text.isEmpty()) {
            QImage code = modules(p.barcode, 3);
            if (code.width() > line.width()) code = modules(p.barcode, 2);
            // Grosor entero en puntos: si una barra saliera más ancha que otra igual, el lector fallaría.
            const int bar = qMax(1, int(line.width() / code.width()));
            const int left = qRound(line.center().x() - code.width() * bar / 2.0), top = qRound(line.top());
            for (int x = 0; x < code.width(); ++x)
                if (qGray(code.pixel(x, 0)) < 128) painter.fillRect(QRect(left + x * bar, top, bar, qRound(line.height() * 0.95)), Qt::black);
            continue;
        }
        QFont font("Sans");
        font.setBold(r.bold);
        const auto textWidth = [&](double px) {
            font.setPixelSize(qMax(1, int(px)));
            return QFontMetricsF(font, painter.device()).horizontalAdvance(r.text);
        };
        const double full = line.height() * 0.78, wide = textWidth(full);
        if (wide > line.width()) textWidth(full * qMax(0.6, line.width() / wide * 0.98)); // se encoge un poco; si no, se corta con "…"
        painter.setFont(font);
        painter.setPen(Qt::black);
        painter.drawText(line, Qt::AlignCenter | Qt::TextSingleLine,
                         QFontMetricsF(font, painter.device()).elidedText(r.text, Qt::ElideRight, line.width()));
    }
    painter.restore();
}

bool LabelPrinter::paint(QPrinter &printer, const QVector<LabelJob> &jobs, const LabelOptions &o, const QString &storeName) {
    const QSize g = grid(o);
    if (g.isEmpty()) return false;
    const bool sheet = !o.sheet.isEmpty();
    printer.setPageSize(QPageSize(sheet ? o.sheet : o.label, QPageSize::Millimeter));
    printer.setPageOrientation(QPageLayout::Portrait);
    printer.setFullPage(true); // los márgenes ya van en la cuadrícula
    QPainter painter;
    if (!painter.begin(&printer)) return false;
    const double mm = printer.resolution() / 25.4, margin = sheet ? o.margin : 0;
    int n = 0;
    for (const LabelJob &job : jobs)
        for (int i = 0; i < job.count; ++i, ++n) {
            const int at = n % (g.width() * g.height());
            if (n > 0 && at == 0) printer.newPage();
            const QRectF area((margin + at % g.width() * (o.label.width() + o.gap)) * mm, (margin + at / g.width() * (o.label.height() + o.gap)) * mm,
                              o.label.width() * mm, o.label.height() * mm);
            if (sheet && o.cutLines) {
                painter.setPen(QPen(Qt::gray, 0.1 * mm, Qt::DashLine));
                painter.drawRect(area);
            }
            draw(painter, area, mm, job.product, o, storeName);
        }
    return painter.end();
}
