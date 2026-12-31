#include "include/LabelDialog.h"
#include "../services/include/LabelPrinter.h"
#include "../services/include/TicketPrinter.h"
#include "include/PrintDialog.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QImageReader>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QLabel>
#include <QPrinter>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QTableWidget>

static constexpr double MinWidth = 15, MinHeight = 10; // mm de la etiqueta más chica
static constexpr int MaxLabels = 2000; // shortcut: la vista previa dibuja todas; si hace falta más, que muestre solo las primeras hojas

namespace {
// Vista previa de la etiqueta. Cada parte se arrastra para moverla y se jala de su esquina para cambiarle el tamaño;
// con el teclado: Tab o clic la elige, flechas la mueven y Mayús + flechas cambian el tamaño.
class LabelEditor : public QWidget {
public:
    LabelEditor(LabelOptions &options, const QString &storeName) : m_o(options), m_store(storeName) {
        setMinimumHeight(230);
        setFocusPolicy(Qt::StrongFocus);
        setMouseTracking(true);
        setAccessibleName(QObject::tr("labels_design"));
    }
    std::function<void()> onMoved;
    void show(const Product &p) {
        m_product = p;
        refresh();
    }
    void refresh() {
        m_parts = LabelPrinter::parts(m_product, m_o, m_store);
        if (!selected()) m_selected.clear();
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override {
        // Se dibuja como la imprime una térmica (8 puntos por mm) y se achica: así las barras salen como en el papel.
        const double mm = qMin(8.0, 2000 / qMax(m_o.label.width(), m_o.label.height()));
        QImage label((m_o.label * mm).toSize(), QImage::Format_RGB32);
        label.fill(Qt::white);
        {
            QPainter p(&label);
            LabelPrinter::draw(p, QRectF(label.rect()), mm, m_parts, m_product.barcode, m_o.background ? m_o.backgroundImage : QImage());
        }
        QPainter p(this);
        p.setRenderHints(QPainter::SmoothPixmapTransform | QPainter::Antialiasing);
        p.drawImage(area(), label);
        p.setPen(QPen(palette().color(QPalette::Mid), 1));
        p.drawRect(area());
        if (const LabelPart *part = selected()) {
            const QColor color = palette().color(QPalette::Highlight);
            p.setPen(QPen(color, 2, hasFocus() ? Qt::SolidLine : Qt::DashLine));
            p.drawRect(toScreen(part->place));
            p.fillRect(handle(*part), color);
        }
    }
    void mousePressEvent(QMouseEvent *e) override {
        if (e->button() != Qt::LeftButton) return;
        const LabelPart *part = selected();
        m_resizing = part && handle(*part).contains(e->position());
        if (!m_resizing) {
            part = at(e->position());
            m_selected = part ? part->key : QString();
        }
        m_dragging = part;
        if (part) m_start = part->place;
        m_from = e->position();
        update();
    }
    void mouseMoveEvent(QMouseEvent *e) override {
        if (!m_dragging) {
            const LabelPart *part = selected();
            return setCursor(part && handle(*part).contains(e->position()) ? Qt::SizeFDiagCursor : at(e->position()) ? Qt::SizeAllCursor : Qt::ArrowCursor);
        }
        const QPointF moved = e->position() - m_from;
        if (m_start == selected()->place && moved.manhattanLength() < 3) return; // un clic solo elige
        change(m_start, moved.x() / box().width(), moved.y() / box().height(), m_resizing);
    }
    void mouseReleaseEvent(QMouseEvent *) override { m_dragging = false; }
    void keyPressEvent(QKeyEvent *e) override {
        const LabelPart *part = selected();
        const int dx = (e->key() == Qt::Key_Right) - (e->key() == Qt::Key_Left), dy = (e->key() == Qt::Key_Down) - (e->key() == Qt::Key_Up);
        if (!part || (!dx && !dy)) return QWidget::keyPressEvent(e);
        change(part->place, dx * 0.02, dy * 0.02, e->modifiers() & Qt::ShiftModifier);
    }
    // Tab recorre las partes y después sigue con lo demás de la ventana.
    bool focusNextPrevChild(bool next) override {
        int i = -1;
        for (int k = 0; k < m_parts.size(); ++k) if (m_parts[k].key == m_selected) i = k;
        i = next ? i + 1 : i - 1;
        if (i < 0 || i >= m_parts.size()) {
            m_selected.clear();
            update();
            return QWidget::focusNextPrevChild(next);
        }
        m_selected = m_parts[i].key;
        update();
        return true;
    }

private:
    QRectF area() const { // la etiqueta, centrada
        const QSizeF size = m_o.label.scaled(QSizeF(width() - 12, height() - 12), Qt::KeepAspectRatio);
        return {QPointF((width() - size.width()) / 2, (height() - size.height()) / 2), size};
    }
    QRectF box() const { return LabelPrinter::usable(area(), area().width() / m_o.label.width()); }
    QRectF toScreen(const QRectF &place) const {
        const QRectF b = box();
        return {b.left() + place.left() * b.width(), b.top() + place.top() * b.height(), place.width() * b.width(), place.height() * b.height()};
    }
    QRectF handle(const LabelPart &part) const { return QRectF(toScreen(part.place).bottomRight() - QPointF(10, 10), QSizeF(14, 14)); }
    const LabelPart *selected() const {
        for (const LabelPart &part : m_parts) if (part.key == m_selected) return &part;
        return nullptr;
    }
    const LabelPart *at(const QPointF &pos) const { // la de más arriba si se enciman
        for (int i = int(m_parts.size()) - 1; i >= 0; --i) if (toScreen(m_parts[i].place).contains(pos)) return &m_parts[i];
        return nullptr;
    }
    void change(QRectF place, double dx, double dy, bool resize) { // sin salirse de la etiqueta
        if (resize) {
            place.setWidth(qBound(0.08, place.width() + dx, 1 - place.left()));
            place.setHeight(qBound(0.08, place.height() + dy, 1 - place.top()));
        } else {
            // De fábrica cada parte ocupa todo el ancho: al llevarla a un lado su espacio se angosta, y el contenido sigue al cursor.
            double narrowest = 0.3;
            if (const LabelPart *part = selected(); !part->image.isNull()) // una imagen, sin achicarse
                narrowest = place.height() * box().height() * part->image.width() / part->image.height() / box().width();
            narrowest = qMin(narrowest, place.width());
            const double center = qBound(narrowest / 2, place.center().x() + dx, 1 - narrowest / 2);
            const double width = qMin(place.width(), 2 * qMin(center, 1 - center));
            const double top = qBound(0.0, place.top() + dy, 1 - place.height());
            place = QRectF(center - width / 2, top, width, place.height());
        }
        m_o.places[m_selected] = place;
        refresh();
        onMoved();
    }

    LabelOptions &m_o;
    QString m_store;
    Product m_product;
    QVector<LabelPart> m_parts;
    QString m_selected;
    QRectF m_start;
    QPointF m_from;
    bool m_dragging = false, m_resizing = false;
};

// Una plantilla: {"parts": [qué datos], "places": {parte: [x, y, ancho, alto]}, "width", "height"}. Las ya hechas no traen
// medidas: se adaptan a la etiqueta que se esté usando. Sin "places", el acomodo automático.
struct Template { const char *name; const char *json; };
const Template Ready[] = {
    {QT_TRANSLATE_NOOP("QObject", "labels_template_barcode"), R"({"parts":["title","price","bars","number"],"places":{}})"},
    {QT_TRANSLATE_NOOP("QObject", "labels_template_photo_top"), R"({"parts":["image","title","price"],"places":{}})"},
    {QT_TRANSLATE_NOOP("QObject", "labels_template_photo_side"),
     R"({"parts":["image","title","price"],"places":{"image":[0,0,0.36,1],"title":[0.39,0.16,0.61,0.26],"price":[0.39,0.42,0.61,0.42]}})"},
    {QT_TRANSLATE_NOOP("QObject", "labels_template_big_price"), R"({"parts":["title","price"],"places":{"title":[0,0,1,0.3],"price":[0,0.3,1,0.7]}})"},
    {QT_TRANSLATE_NOOP("QObject", "labels_template_photo_barcode"),
     R"({"parts":["image","title","price","bars"],"places":{"image":[0,0,0.35,0.6],"title":[0.38,0,0.62,0.26],"price":[0.38,0.27,0.62,0.33],"bars":[0,0.64,1,0.36]}})"}};

QImage readPicture(const QString &path) {
    QImageReader reader(path);
    reader.setAutoTransform(true); // fotos del teléfono
    constexpr int Side = 2500; // alcanza para una hoja carta a 230 ppp; una de 50 megapixeles no se queda completa en memoria
    if (const QSize size = reader.size(); size.width() > Side || size.height() > Side) reader.setScaledSize(size.scaled(Side, Side, Qt::KeepAspectRatio));
    return reader.read();
}

bool insideLabel(const QRectF &place) { return place.isValid() && QRectF(-0.001, -0.001, 1.002, 1.002).contains(place); }
} // namespace

void showLabelDialog(const QVector<Product> &products, const QString &storeName, QWidget *parent, const QVector<int> &initial) {
    QDialog dlg(parent);
    dlg.setWindowTitle(QObject::tr("common_print_labels"));
    QSettings settings;
    settings.beginGroup("labels");

    // Cuántas de cada producto: − X +
    auto *table = new QTableWidget(int(products.size()), 2);
    table->setHorizontalHeaderLabels({QObject::tr("common_product"), QObject::tr("printers_labels")});
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    table->verticalHeader()->hide();
    table->verticalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection); // resaltado: el que se ve en el diseño
    table->setFocusPolicy(Qt::NoFocus);
    QVector<QSpinBox *> counts;
    for (int row = 0; row < products.size(); ++row) {
        const QString title = products[row].title;
        auto *item = new QTableWidgetItem(title);
        item->setToolTip(title + "\n" + products[row].barcode);
        table->setItem(row, 0, item);
        auto *count = new QSpinBox();
        count->setRange(0, 999);
        count->setValue(initial.value(row, 1));
        count->setButtonSymbols(QAbstractSpinBox::NoButtons);
        count->setAlignment(Qt::AlignCenter);
        count->setMinimumWidth(56);
        count->setAccessibleName(QObject::tr("labels_labels_value").arg(title));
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
            b->setAccessibleName(delta < 0 ? QObject::tr("labels_remove_one_label").arg(title) : QObject::tr("labels_add_one_label").arg(title));
            QObject::connect(b, &QPushButton::clicked, count, [count, delta] { count->stepBy(delta); });
            cellLayout->addWidget(b);
            if (delta < 0) cellLayout->addWidget(count);
        }
        table->setCellWidget(row, 1, cell);
        counts.append(count);
    }

    // Qué datos llevan
    LabelOptions o;
    auto *dataBox = new QGroupBox(QObject::tr("labels_label_contents"));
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
    addCheck(dataLayout, "image", QObject::tr("labels_photo"), &o.image);
    addCheck(dataLayout, "title", QObject::tr("labels_product_name"), &o.title);
    addCheck(dataLayout, "price", QObject::tr("common_price"), &o.price);
    addCheck(dataLayout, "bars", QObject::tr("common_barcode"), &o.bars);
    addCheck(dataLayout, "number", QObject::tr("labels_barcode_number"), &o.number);
    addCheck(dataLayout, "category", QObject::tr("common_category"), &o.category);
    addCheck(dataLayout, "store", QObject::tr("labels_store_name"), &o.store);
    // Las que son iguales en todas: un logo o anuncio, y el fondo. Se guarda dónde está el archivo.
    QMap<QString, QString> files;
    const auto addPicture = [&](const char *key, const QString &text, bool *value, QImage *image) {
        auto *row = new QHBoxLayout();
        auto *check = addCheck(nullptr, key, text, value);
        auto *choose = new QPushButton(QObject::tr("settings_choose_image"));
        choose->setObjectName(QString(key) + "Choose");
        choose->setAutoDefault(false);
        choose->setCursor(Qt::PointingHandCursor);
        choose->setAccessibleName(text + ": " + choose->text());
        row->addWidget(check, 1);
        row->addWidget(choose);
        dataLayout->addLayout(row);
        files[key] = settings.value(QString(key) + "File").toString();
        if (!files[key].isEmpty()) *image = readPicture(files[key]);
        choose->setToolTip(files[key]);
        if (image->isNull()) check->setChecked(false); // sin elegir, o el archivo ya no está
        const auto pick = [&dlg, &files, key, check, choose, image] {
            const QString path = QFileDialog::getOpenFileName(&dlg, QObject::tr("settings_choose_image"), files[key], QObject::tr("common_images_png_jpg_jpeg_bmp"));
            if (path.isEmpty()) return;
            const QImage chosen = readPicture(path);
            if (chosen.isNull()) return void(QMessageBox::warning(&dlg, QObject::tr("products_invalid_image"), QObject::tr("products_could_not_read_image")));
            *image = chosen;
            files[key] = path;
            choose->setToolTip(QDir::toNativeSeparators(path));
            check->setChecked(false); // que el cambio se vea aunque ya estuviera marcada
            check->setChecked(true);
        };
        QObject::connect(choose, &QPushButton::clicked, &dlg, pick);
        QObject::connect(check, &QCheckBox::clicked, &dlg, [check, image, pick](bool on) { // marcarla sin haber elegido: se elige
            if (!on || !image->isNull()) return;
            pick();
            if (image->isNull()) check->setChecked(false);
        });
    };
    addPicture("picture", QObject::tr("labels_picture"), &o.picture, &o.pictureImage);
    addPicture("background", QObject::tr("labels_background"), &o.background, &o.backgroundImage);

    // Diseño: lo que se movió a mano
    settings.beginGroup("places");
    for (const QString &key : settings.childKeys()) {
        const QRectF place = settings.value(key).toRectF();
        if (insideLabel(place)) o.places.insert(key, place);
    }
    settings.endGroup();
    auto *editor = new LabelEditor(o, storeName);
    editor->setObjectName("labelEditor");
    auto *designBox = new QGroupBox(QObject::tr("labels_design"));
    auto *designLayout = new QVBoxLayout(designBox);
    auto *designHint = new QLabel(QObject::tr("labels_design_hint"));
    designHint->setObjectName("hint");
    designHint->setWordWrap(true);
    auto *reset = new QPushButton(QObject::tr("labels_design_reset"));
    reset->setObjectName("resetDesign");
    reset->setAutoDefault(false);
    reset->setCursor(Qt::PointingHandCursor);
    auto *templates = new QComboBox();
    templates->setObjectName("templates");
    templates->setPlaceholderText(QObject::tr("labels_template_none"));
    templates->setAccessibleName(QObject::tr("labels_template"));
    auto *saveTemplate = new QPushButton(QObject::tr("labels_template_save"));
    saveTemplate->setObjectName("saveTemplate");
    auto *deleteTemplate = new QPushButton(QObject::tr("common_delete"));
    deleteTemplate->setObjectName("deleteTemplate");
    auto *templateRow = new QHBoxLayout();
    templateRow->addWidget(templates, 1);
    for (QPushButton *b : {saveTemplate, deleteTemplate}) {
        b->setAutoDefault(false);
        b->setCursor(Qt::PointingHandCursor);
        templateRow->addWidget(b);
    }
    designLayout->addLayout(templateRow);
    designLayout->addWidget(editor, 1);
    designLayout->addWidget(designHint);
    designLayout->addWidget(reset, 0, Qt::AlignLeft);

    // Hoja y tamaño
    const auto mmSpin = [&](const char *key, double min, double max, double value) {
        auto *spin = new QDoubleSpinBox();
        spin->setObjectName(key);
        spin->setDecimals(1);
        spin->setRange(min, max);
        spin->setSuffix(QObject::tr("common_mm"));
        spin->setValue(settings.value(key, value).toDouble());
        return spin;
    };
    auto *sheet = new QComboBox();
    sheet->setObjectName("sheet");
    sheet->addItem(QObject::tr("labels_label_roll_one_one"), QSizeF());
    sheet->addItem(QObject::tr("labels_letter_216_x_279_mm"), QSizeF(215.9, 279.4));
    sheet->addItem(QObject::tr("labels_mexican_legal_216_x_340"), QSizeF(215.9, 340));
    sheet->addItem(QObject::tr("labels_a4_210_x_297_mm"), QSizeF(210, 297));
    sheet->addItem(QObject::tr("common_other_more"));
    sheet->setCurrentIndex(qBound(0, settings.value("sheet", 1).toInt(), sheet->count() - 1));
    auto *sheetW = mmSpin("sheetWidth", 50, 1000, 100), *sheetH = mmSpin("sheetHeight", 50, 1000, 150);
    auto *margin = mmSpin("margin", 3, 50, 10), *gap = mmSpin("gap", 0, 20, 2);
    auto *width = mmSpin("width", MinWidth, 1000, 50), *height = mmSpin("height", MinHeight, 1000, 30);
    auto *sizeBox = new QGroupBox(QObject::tr("labels_sheet_size"));
    auto *form = new QFormLayout(sizeBox);
    form->addRow(QObject::tr("labels_sheet_size_label"), sheet);
    form->addRow(QObject::tr("labels_sheet_width"), sheetW);
    form->addRow(QObject::tr("labels_sheet_height"), sheetH);
    form->addRow(QObject::tr("labels_sheet_margin"), margin);
    form->addRow(QObject::tr("labels_label_width"), width);
    form->addRow(QObject::tr("labels_label_height"), height);
    form->addRow(QObject::tr("labels_spacing"), gap);
    auto *cut = addCheck(nullptr, "cutLines", QObject::tr("labels_cutting_lines"), &o.cutLines);
    form->addRow(cut);
    auto *limit = new QLabel();
    limit->setObjectName("hint");
    form->addRow(limit);

    auto *summary = new QLabel();
    summary->setObjectName("labelSummary");
    summary->setWordWrap(true);
    auto *cancel = new QPushButton(QObject::tr("common_cancel"));
    cancel->setAutoDefault(false);
    auto *next = new QPushButton(QObject::tr("labels_continue"));
    next->setObjectName("primary");
    next->setDefault(true);

    auto *side = new QVBoxLayout();
    side->addWidget(dataBox);
    side->addWidget(sizeBox);
    side->addStretch();
    auto *top = new QHBoxLayout();
    auto *left = new QVBoxLayout();
    left->addWidget(table, 1);
    left->addWidget(designBox, 2);
    top->addLayout(left, 1);
    top->addLayout(side);
    auto *bottom = new QHBoxLayout();
    bottom->addWidget(summary, 1);
    bottom->addWidget(cancel);
    bottom->addWidget(next);
    auto *layout = new QVBoxLayout(&dlg);
    layout->addLayout(top, 1);
    layout->addLayout(bottom);

    // Las propias, por nombre, después de las ya hechas.
    QJsonObject own = QJsonDocument::fromJson(settings.value("templates").toByteArray()).object();
    const auto fillTemplates = [&] {
        templates->clear();
        for (const Template &t : Ready) templates->addItem(QObject::tr(t.name), QJsonDocument::fromJson(t.json).object());
        for (auto it = own.constBegin(); it != own.constEnd(); ++it) {
            templates->addItem(it.key(), it.value().toObject());
            templates->setItemData(templates->count() - 1, true, Qt::UserRole + 1); // se puede borrar
        }
    };
    fillTemplates();
    const auto saveOwn = [&] {
        settings.setValue("templates", QJsonDocument(own).toJson(QJsonDocument::Compact));
        fillTemplates();
    };
    const auto currentDesign = [&] {
        QJsonArray parts;
        QJsonObject places;
        for (const auto &c : std::as_const(checks))
            if (c.first != cut && c.first->isChecked()) parts.append(c.first->objectName());
        for (auto it = o.places.cbegin(); it != o.places.cend(); ++it)
            places[it.key()] = QJsonArray{it->x(), it->y(), it->width(), it->height()};
        return QJsonObject{{"parts", parts}, {"places", places}, {"width", width->value()}, {"height", height->value()}};
    };
    int shown = -1; // producto de la vista previa: el elegido en la tabla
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
        limit->setText(QObject::tr("labels_maximum_sheet_x_mm").arg(width->maximum(), 0, 'f', 1).arg(height->maximum(), 0, 'f', 1));
        o.margin = margin->value();
        o.gap = gap->value();
        o.label = {width->value(), height->value()};
        for (const auto &[check, value] : std::as_const(checks)) *value = check->isChecked();

        int total = 0, noPhoto = 0;
        QString tooNarrow;
        const double barsWidth = 3 + o.places.value("bars", QRectF(0, 0, 1, 1)).width() * (o.label.width() - 3); // 3: su borde en blanco
        for (int i = 0; i < products.size(); ++i) {
            total += counts[i]->value();
            if (o.image && counts[i]->value() > 0 && products[i].image.isEmpty()) ++noPhoto;
            if (o.bars && counts[i]->value() > 0 && tooNarrow.isEmpty() && !LabelPrinter::barcodeFits(products[i].barcode, barsWidth))
                tooNarrow = products[i].title;
        }
        const QSize g = LabelPrinter::grid(o);
        const int per = g.width() * g.height();
        QString problem;
        if (total == 0) problem = QObject::tr("labels_add_least_one_label");
        else if (total > MaxLabels) problem = QObject::tr("labels_labels_maximum_per_print").arg(total).arg(MaxLabels);
        else if (!o.image && !o.title && !o.price && !o.bars && !o.number && !o.category && !o.store && !(o.picture && !o.pictureImage.isNull())) problem = QObject::tr("labels_choose_least_one_item_label");
        else if (!tooNarrow.isEmpty()) problem = QObject::tr("labels_barcode_not_fit_width_scanner").arg(tooNarrow);
        next->setEnabled(problem.isEmpty() && per > 0);
        summary->setText(!problem.isEmpty() ? problem
                         : onSheet          ? QObject::tr("labels_labels_per_sheet_sheets").arg(total).arg(per).arg((total + per - 1) / qMax(1, per))
                                            : QObject::tr("labels_labels").arg(total));
        if (problem.isEmpty() && noPhoto > 0) summary->setText(summary->text() + "\n" + QObject::tr("labels_without_photo").arg(noPhoto));
        int first = 0;
        while (first < products.size() - 1 && counts[first]->value() == 0) ++first;
        const int current = shown >= 0 ? shown : first;
        editor->show(products[current]);
        if (!table->selectionModel()->isRowSelected(current)) {
            const QSignalBlocker block(table); // no es un clic del usuario
            table->selectRow(current);
        }
        // La lista dice qué plantilla está puesta; al cambiarle algo, ninguna.
        const QJsonObject design = currentDesign();
        int match = -1;
        for (int i = 0; i < templates->count(); ++i) {
            const QJsonObject t = templates->itemData(i).toJsonObject();
            const bool size = !t.contains("width") || (t["width"] == design["width"] && t["height"] == design["height"]);
            if (size && t["parts"] == design["parts"] && t["places"] == design["places"]) match = i;
        }
        templates->setCurrentIndex(match);
        deleteTemplate->setEnabled(match >= 0 && templates->itemData(match, Qt::UserRole + 1).toBool());
        updating = false;
    };
    for (QSpinBox *c : std::as_const(counts)) QObject::connect(c, &QSpinBox::valueChanged, &dlg, update);
    for (const auto &c : std::as_const(checks)) QObject::connect(c.first, &QCheckBox::toggled, &dlg, update);
    for (QDoubleSpinBox *s : {sheetW, sheetH, margin, gap, width, height}) QObject::connect(s, &QDoubleSpinBox::valueChanged, &dlg, update);
    QObject::connect(sheet, &QComboBox::currentIndexChanged, &dlg, update);
    QObject::connect(table, &QTableWidget::itemSelectionChanged, &dlg, [&] {
        shown = table->currentRow();
        update();
    });
    editor->onMoved = update;
    QObject::connect(templates, &QComboBox::activated, &dlg, [&](int index) {
        const QJsonObject t = templates->itemData(index).toJsonObject();
        updating = true; // un solo repintado, al final
        const QJsonArray parts = t["parts"].toArray();
        for (const auto &c : std::as_const(checks))
            if (c.first != cut) c.first->setChecked(parts.contains(c.first->objectName()));
        o.places.clear();
        const QJsonObject places = t["places"].toObject();
        for (auto it = places.constBegin(); it != places.constEnd(); ++it) {
            const QJsonArray r = it.value().toArray();
            const QRectF place(r[0].toDouble(), r[1].toDouble(), r[2].toDouble(), r[3].toDouble());
            if (insideLabel(place)) o.places.insert(it.key(), place);
        }
        if (t.contains("width")) {
            width->setValue(t["width"].toDouble());
            height->setValue(t["height"].toDouble());
        }
        updating = false;
        update();
    });
    QObject::connect(saveTemplate, &QPushButton::clicked, &dlg, [&] {
        const QString name = QInputDialog::getText(&dlg, QObject::tr("labels_template_save"), QObject::tr("labels_template_name")).trimmed().left(40);
        if (name.isEmpty()) return;
        if (own.contains(name)
            && QMessageBox::question(&dlg, QObject::tr("labels_template_save"), QObject::tr("labels_template_replace").arg(name)) != QMessageBox::Yes) return;
        own[name] = currentDesign();
        saveOwn();
        update();
    });
    QObject::connect(deleteTemplate, &QPushButton::clicked, &dlg, [&] {
        const QString name = templates->currentText();
        if (QMessageBox::question(&dlg, QObject::tr("labels_template"), QObject::tr("labels_template_delete").arg(name), QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
            != QMessageBox::Yes) return;
        own.remove(name);
        saveOwn();
        update();
    });
    QObject::connect(reset, &QPushButton::clicked, &dlg, [&] {
        o.places.clear();
        update();
    });
    update();

    QObject::connect(cancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    QObject::connect(next, &QPushButton::clicked, &dlg, [&] {
        QVector<LabelJob> jobs;
        for (int i = 0; i < products.size(); ++i)
            if (counts[i]->value() > 0) jobs.append({products[i], counts[i]->value()});
        for (const auto &c : std::as_const(checks)) settings.setValue(c.first->objectName(), c.first->isChecked());
        for (QDoubleSpinBox *s : {sheetW, sheetH, margin, gap, width, height}) settings.setValue(s->objectName(), s->value());
        for (auto it = files.cbegin(); it != files.cend(); ++it) settings.setValue(it.key() + "File", it.value());
        settings.setValue("sheet", sheet->currentIndex());
        settings.remove("places");
        for (auto it = o.places.cbegin(); it != o.places.cend(); ++it) settings.setValue("places/" + it.key(), it.value());
        const auto printer = TicketPrinter::createPrinter("etiqueta");
        if (showPrintDialog(*printer, QObject::tr("common_print_labels"), "etiqueta", nullptr,
                            [&](QPrinter &p) { return LabelPrinter::paint(p, jobs, o, storeName); }, &dlg, true))
            dlg.accept(); // si cancela la vista previa, vuelve aquí a corregir
    });
    dlg.resize(900, 680);
    dlg.exec();
}
