#include "include/LabelPrinter.h"
#include "include/BarcodeGenerator.h"
#include <QObject>
#include <QPageSize>
#include <QPainter>
#include <QPainterPath>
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
    return modules(code, 2).width() * 25.4 / 203 <= labelWidth - 2 * Pad + 1e-6;
}

QRectF LabelPrinter::usable(const QRectF &area, double mm) { return area.adjusted(Pad * mm, Pad * mm, -Pad * mm, -Pad * mm); }

QVector<LabelPart> LabelPrinter::parts(const Product &p, const LabelOptions &o, const QString &storeName) {
    QVector<LabelPart> parts;
    QVector<double> weights; // alto de cada renglón
    const auto add = [&](double weight, const LabelPart &part) {
        parts.append(part);
        weights.append(weight);
    };
    if (o.picture && !o.pictureImage.isNull()) add(30, {"picture", {}, {}, false, o.pictureImage});
    if (o.image && !p.image.isEmpty())
        if (const QImage photo = QImage::fromData(p.image); !photo.isNull()) add(45, {"image", {}, {}, false, photo});
    if (o.store && !storeName.isEmpty()) add(12, {"store", {}, storeName});
    if (o.title) add(17, {"title", {}, p.title, true});
    if (o.category && !p.category.isEmpty()) add(12, {"category", {}, p.category});
    if (o.price) add(22, {"price", {}, QString("$ %1%2").arg(p.soldByWeight ? p.price * 1000 : p.price, 0, 'f', 2).arg(p.soldByWeight ? QObject::tr("common_per_kg") : ""), true});
    if (o.bars) add(40, {"bars", {}, {}});
    if (o.number) add(12, {"number", {}, p.barcode});
    double total = 0, y = 0;
    for (double w : std::as_const(weights)) total += w;
    for (int i = 0; i < parts.size(); ++i) {
        parts[i].place = o.places.value(parts[i].key, QRectF(0, y, 1, weights[i] / total));
        y += weights[i] / total; // mover una parte no recorre las demás
    }
    return parts;
}

void LabelPrinter::draw(QPainter &painter, const QRectF &area, double mm, const Product &p, const LabelOptions &o, const QString &storeName) {
    draw(painter, area, mm, parts(p, o, storeName), p.barcode, o.background ? o.backgroundImage : QImage());
}

void LabelPrinter::draw(QPainter &painter, const QRectF &area, double mm, const QVector<LabelPart> &parts, const QString &barcode, const QImage &background) {
    const QRectF box = usable(area, mm);
    painter.save();
    painter.setClipRect(area);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    if (!background.isNull()) {
        const QSizeF size = QSizeF(background.size()).scaled(area.size(), Qt::KeepAspectRatioByExpanding);
        painter.drawImage(QRectF(area.center() - QPointF(size.width() / 2, size.height() / 2), size), background);
    }
    for (const LabelPart &r : parts) {
        const QRectF line(box.left() + r.place.left() * box.width(), box.top() + r.place.top() * box.height(),
                          r.place.width() * box.width(), r.place.height() * box.height());
        if (!r.image.isNull()) {
            const QSizeF size = QSizeF(r.image.size()).scaled(line.size() * 0.96, Qt::KeepAspectRatio);
            painter.drawImage(QRectF(line.center() - QPointF(size.width() / 2, size.height() / 2), size), r.image);
            continue;
        }
        if (r.key == "bars") {
            QImage code = modules(barcode, 3);
            if (code.width() > line.width()) code = modules(barcode, 2);
            // Grosor entero en puntos: si una barra saliera más ancha que otra igual, el lector fallaría.
            const int bar = qMax(1, int(line.width() / code.width()));
            const int left = qRound(line.center().x() - code.width() * bar / 2.0), top = qRound(line.top());
            if (!background.isNull()) // el lector necesita blanco detrás y 10 módulos a cada lado
                painter.fillRect(QRect(left - 10 * bar, top, (code.width() + 20) * bar, qRound(line.height() * 0.95)), Qt::white);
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
        if (wide > line.width()) textWidth(full * qMax(r.key == "price" ? 0.05 : 0.6, line.width() / wide * 0.98)); // se encoge un poco; si no, se corta con "…" (un precio nunca)
        const QFontMetricsF metrics(font, painter.device());
        const QString text = metrics.elidedText(r.text, Qt::ElideRight, line.width());
        if (!background.isNull()) { // con orilla blanca: se lee sobre cualquier foto
            QPainterPath path;
            path.addText(line.center().x() - metrics.horizontalAdvance(text) / 2, line.center().y() + (metrics.ascent() - metrics.descent()) / 2, font, text);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.strokePath(path, QPen(Qt::white, font.pixelSize() * 0.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.fillPath(path, Qt::black);
            painter.setRenderHint(QPainter::Antialiasing, false); // las barras, sin suavizar
            continue;
        }
        painter.setFont(font);
        painter.setPen(Qt::black);
        painter.drawText(line, Qt::AlignCenter | Qt::TextSingleLine, text);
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
    for (const LabelJob &job : jobs) {
        const QVector<LabelPart> label = parts(job.product, o, storeName); // la foto se lee una vez por producto
        for (int i = 0; i < job.count; ++i, ++n) {
            const int at = n % (g.width() * g.height());
            if (n > 0 && at == 0) printer.newPage();
            const QRectF area((margin + at % g.width() * (o.label.width() + o.gap)) * mm, (margin + at / g.width() * (o.label.height() + o.gap)) * mm,
                              o.label.width() * mm, o.label.height() * mm);
            if (sheet && o.cutLines) {
                painter.setPen(QPen(Qt::gray, 0.1 * mm, Qt::DashLine));
                painter.drawRect(area);
            }
            draw(painter, area, mm, label, job.product.barcode, o.background ? o.backgroundImage : QImage());
        }
    }
    return painter.end();
}
