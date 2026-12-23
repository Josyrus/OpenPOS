#include "include/LabelDialog.h"
#include "../services/include/LabelPrinter.h"
#include "include/PrintDialog.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPrinter>
#include <QPushButton>
#include <QSettings>
#include <QTableWidget>

static constexpr double MinWidth = 15, MinHeight = 10; // mm de la etiqueta más chica
static constexpr int MaxLabels = 2000; // shortcut: la vista previa dibuja todas; si hace falta más, que muestre solo las primeras hojas

void showLabelDialog(const QVector<Product> &products, const QString &storeName, QWidget *parent) {
    QDialog dlg(parent);
    dlg.setWindowTitle(QObject::tr("Imprimir etiquetas"));
    QSettings settings;
    settings.beginGroup("labels");

    // Cuántas de cada producto: − X +
    auto *table = new QTableWidget(int(products.size()), 2);
    table->setHorizontalHeaderLabels({QObject::tr("Producto"), QObject::tr("Etiquetas")});
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    table->verticalHeader()->hide();
    table->verticalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionMode(QAbstractItemView::NoSelection);
    table->setFocusPolicy(Qt::NoFocus);
    QVector<QSpinBox *> counts;
    for (int row = 0; row < products.size(); ++row) {
        const QString title = products[row].title;
        auto *item = new QTableWidgetItem(title);
        item->setToolTip(title + "\n" + products[row].barcode);
        table->setItem(row, 0, item);
        auto *count = new QSpinBox();
        count->setRange(0, 999);
        count->setValue(1);
        count->setButtonSymbols(QAbstractSpinBox::NoButtons);
        count->setAlignment(Qt::AlignCenter);
        count->setMinimumWidth(56);
        count->setAccessibleName(QObject::tr("Etiquetas de %1").arg(title));
        auto *cell = new QWidget();
        auto *cellLayout = new QHBoxLayout(cell);
        cellLayout->setContentsMargins(6, 4, 6, 4);
        for (int delta : {-1, 1}) {
            auto *b = new QPushButton(delta < 0 ? "−" : "+");
            b->setObjectName("small");
            b->setFixedWidth(34);
            b->setAutoDefault(false);
            b->setAutoRepeat(true); // mantenerlo presionado sigue contando
            b->setCursor(Qt::PointingHandCursor);
            b->setAccessibleName(delta < 0 ? QObject::tr("Quitar una etiqueta de %1").arg(title) : QObject::tr("Agregar una etiqueta de %1").arg(title));
            QObject::connect(b, &QPushButton::clicked, count, [count, delta] { count->stepBy(delta); });
            cellLayout->addWidget(b);
            if (delta < 0) cellLayout->addWidget(count);
        }
        table->setCellWidget(row, 1, cell);
        counts.append(count);
    }

    // Qué datos llevan
    LabelOptions o;
    auto *dataBox = new QGroupBox(QObject::tr("Datos de la etiqueta"));
    auto *dataLayout = new QVBoxLayout(dataBox);
    QVector<QPair<QCheckBox *, bool *>> checks;
    const auto addCheck = [&](QVBoxLayout *to, const char *key, const QString &text, bool *value) {
        auto *check = new QCheckBox(text);
        check->setObjectName(key);
        check->setChecked(settings.value(key, *value).toBool());
        if (to) to->addWidget(check);
        checks.append({check, value});
        return check;
    };
    addCheck(dataLayout, "title", QObject::tr("Nombre del producto"), &o.title);
    addCheck(dataLayout, "price", QObject::tr("Precio"), &o.price);
    addCheck(dataLayout, "bars", QObject::tr("Código de barras"), &o.bars);
    addCheck(dataLayout, "number", QObject::tr("Número del código"), &o.number);
    addCheck(dataLayout, "category", QObject::tr("Categoría"), &o.category);
    addCheck(dataLayout, "store", QObject::tr("Nombre de la tienda"), &o.store);

    // Hoja y tamaño
    const auto mmSpin = [&](const char *key, double min, double max, double value) {
        auto *spin = new QDoubleSpinBox();
        spin->setObjectName(key);
        spin->setDecimals(1);
        spin->setRange(min, max);
        spin->setSuffix(QObject::tr(" mm"));
        spin->setValue(settings.value(key, value).toDouble());
        return spin;
    };
    auto *sheet = new QComboBox();
    sheet->setObjectName("sheet");
    sheet->addItem(QObject::tr("Rollo de etiquetas (una por una)"), QSizeF());
    sheet->addItem(QObject::tr("Carta (216 x 279 mm)"), QSizeF(215.9, 279.4));
    sheet->addItem(QObject::tr("Oficio (216 x 340 mm)"), QSizeF(215.9, 340));
    sheet->addItem(QObject::tr("A4 (210 x 297 mm)"), QSizeF(210, 297));
    sheet->addItem(QObject::tr("Otro…"));
    sheet->setCurrentIndex(qBound(0, settings.value("sheet", 1).toInt(), sheet->count() - 1));
    auto *sheetW = mmSpin("sheetWidth", 50, 1000, 100), *sheetH = mmSpin("sheetHeight", 50, 1000, 150);
    auto *margin = mmSpin("margin", 3, 50, 10), *gap = mmSpin("gap", 0, 20, 2);
    auto *width = mmSpin("width", MinWidth, 1000, 50), *height = mmSpin("height", MinHeight, 1000, 30);
    auto *sizeBox = new QGroupBox(QObject::tr("Hoja y tamaño"));
    auto *form = new QFormLayout(sizeBox);
    form->addRow(QObject::tr("Tamaño de la hoja:"), sheet);
    form->addRow(QObject::tr("Ancho de la hoja:"), sheetW);
    form->addRow(QObject::tr("Alto de la hoja:"), sheetH);
    form->addRow(QObject::tr("Margen de la hoja:"), margin);
    form->addRow(QObject::tr("Ancho de la etiqueta:"), width);
    form->addRow(QObject::tr("Alto de la etiqueta:"), height);
    form->addRow(QObject::tr("Separación:"), gap);
    auto *cut = addCheck(nullptr, "cutLines", QObject::tr("Líneas para recortar"), &o.cutLines);
    form->addRow(cut);
    auto *limit = new QLabel();
    limit->setObjectName("hint");
    form->addRow(limit);

    auto *summary = new QLabel();
    summary->setObjectName("labelSummary");
    summary->setWordWrap(true);
    auto *cancel = new QPushButton(QObject::tr("Cancelar"));
    cancel->setAutoDefault(false);
    auto *next = new QPushButton(QObject::tr("Continuar"));
    next->setObjectName("primary");
    next->setDefault(true);

    auto *side = new QVBoxLayout();
    side->addWidget(dataBox);
    side->addWidget(sizeBox);
    side->addStretch();
    auto *top = new QHBoxLayout();
    top->addWidget(table, 1);
    top->addLayout(side);
    auto *bottom = new QHBoxLayout();
    bottom->addWidget(summary, 1);
    bottom->addWidget(cancel);
    bottom->addWidget(next);
    auto *layout = new QVBoxLayout(&dlg);
    layout->addLayout(top, 1);
    layout->addLayout(bottom);

    bool updating = false;
    const auto update = [&] {
        if (updating) return; // los límites de abajo pueden cambiar valores y volver a llamar
        updating = true;
        const bool custom = !sheet->currentData().isValid();
        o.sheet = custom ? QSizeF(sheetW->value(), sheetH->value()) : sheet->currentData().toSizeF();
        const bool onSheet = !o.sheet.isEmpty();
        form->setRowVisible(sheetW, custom);
        form->setRowVisible(sheetH, custom);
        for (QWidget *w : {static_cast<QWidget *>(margin), static_cast<QWidget *>(gap), static_cast<QWidget *>(cut), static_cast<QWidget *>(limit)})
            form->setRowVisible(w, onSheet);
        // La etiqueta nunca pasa de lo que queda de la hoja sin sus márgenes: los campos no dejan poner más.
        if (onSheet) margin->setMaximum(qMin(50.0, (qMin(o.sheet.width() - MinWidth, o.sheet.height() - MinHeight)) / 2));
        const double maxW = onSheet ? o.sheet.width() - 2 * margin->value() : 300, maxH = onSheet ? o.sheet.height() - 2 * margin->value() : 300;
        width->setMaximum(std::floor(maxW * 10 + 1e-6) / 10);
        height->setMaximum(std::floor(maxH * 10 + 1e-6) / 10);
        limit->setText(QObject::tr("Máximo con esta hoja: %1 x %2 mm").arg(width->maximum(), 0, 'f', 1).arg(height->maximum(), 0, 'f', 1));
        o.margin = margin->value();
        o.gap = gap->value();
        o.label = {width->value(), height->value()};
        for (const auto &[check, value] : std::as_const(checks)) *value = check->isChecked();

        int total = 0;
        QString tooNarrow;
        for (int i = 0; i < products.size(); ++i) {
            total += counts[i]->value();
            if (o.bars && counts[i]->value() > 0 && tooNarrow.isEmpty() && !LabelPrinter::barcodeFits(products[i].barcode, o.label.width()))
                tooNarrow = products[i].title;
        }
        const QSize g = LabelPrinter::grid(o);
        const int per = g.width() * g.height();
        QString problem;
        if (total == 0) problem = QObject::tr("Pon al menos una etiqueta.");
        else if (total > MaxLabels) problem = QObject::tr("Son %1 etiquetas; el máximo por impresión es %2.").arg(total).arg(MaxLabels);
        else if (!o.title && !o.price && !o.bars && !o.number && !o.category && !o.store) problem = QObject::tr("Elige al menos un dato para la etiqueta.");
        else if (!tooNarrow.isEmpty()) problem = QObject::tr("El código de barras de \"%1\" no cabe a este ancho y el lector no lo leería. Haz la etiqueta más ancha o quita el código de barras.").arg(tooNarrow);
        next->setEnabled(problem.isEmpty() && per > 0);
        summary->setText(!problem.isEmpty() ? problem
                         : onSheet          ? QObject::tr("Etiquetas: %1 · Por hoja: %2 · Hojas: %3").arg(total).arg(per).arg((total + per - 1) / qMax(1, per))
                                            : QObject::tr("Etiquetas: %1").arg(total));
        updating = false;
    };
    for (QSpinBox *c : std::as_const(counts)) QObject::connect(c, &QSpinBox::valueChanged, &dlg, update);
    for (const auto &c : std::as_const(checks)) QObject::connect(c.first, &QCheckBox::toggled, &dlg, update);
    for (QDoubleSpinBox *s : {sheetW, sheetH, margin, gap, width, height}) QObject::connect(s, &QDoubleSpinBox::valueChanged, &dlg, update);
    QObject::connect(sheet, &QComboBox::currentIndexChanged, &dlg, update);
    update();

    QObject::connect(cancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    QObject::connect(next, &QPushButton::clicked, &dlg, [&] {
        QVector<LabelJob> jobs;
        for (int i = 0; i < products.size(); ++i)
            if (counts[i]->value() > 0) jobs.append({products[i], counts[i]->value()});
        for (const auto &c : std::as_const(checks)) settings.setValue(c.first->objectName(), c.first->isChecked());
        for (QDoubleSpinBox *s : {sheetW, sheetH, margin, gap, width, height}) settings.setValue(s->objectName(), s->value());
        settings.setValue("sheet", sheet->currentIndex());
        QPrinter printer(QPrinter::HighResolution);
        if (showPrintDialog(printer, QObject::tr("Imprimir etiquetas"), "etiqueta", nullptr,
                            [&](QPrinter &p) { return LabelPrinter::paint(p, jobs, o, storeName); }, &dlg, true))
            dlg.accept(); // si cancela la vista previa, vuelve aquí a corregir
    });
    dlg.resize(820, 600);
    dlg.exec();
}
