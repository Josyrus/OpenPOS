#include "include/Theme.h"
#include "include/Authorization.h"
#include "../services/include/SessionManager.h"
#include "include/ProductManagementWidget.h"
#include "include/LabelDialog.h"
#include <QFile>
#include "../database/include/StoreConfigRepository.h"
#include "../database/include/ProductRepository.h"
#include "../services/include/ProductCsv.h"
#include "../database/include/DatabaseManager.h"
#include <QApplication>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QGridLayout>
#include <QLineEdit>
#include <QTextEdit>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QCheckBox>
#include <QPushButton>
#include <QTableWidget>
#include <QHeaderView>
#include <QLabel>
#include <QFileDialog>
#include <QMessageBox>
#include <QPixmap>
#include <QBuffer>
#include <utility>
#include <QSignalBlocker>
#include <QPainter>
#include <QComboBox>
#include <QInputDialog>
#include <QDialog>
#include <QDialogButtonBox>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QListWidget>
#include <QScrollArea>
#include <QStandardItemModel>
#include <QCompleter>
#include <functional>
#include <QKeyEvent>
#include <QTimer>
#include <QDateEdit>
#include <QDate>
#include <QMenu>
#include <QRegularExpressionValidator>
#include <QScrollBar>
#include <qnamespace.h>

namespace {
QString typeLabel(const QString &type) {
    if (type == "numero") return QObject::tr("Número");
    if (type == "fecha") return QObject::tr("Fecha");
    if (type == "sino") return QObject::tr("Sí/No");
    return QObject::tr("Texto");
}

// Control de un campo personalizado según su tipo. Todos aceptan "vacío".
QWidget *makeCustomEditor(const QString &type) {
    if (type == "numero") {
        auto *e = new QLineEdit();
        e->setValidator(new QRegularExpressionValidator(QRegularExpression("^-?\\d*([.,]\\d*)?$"), e));
        e->setPlaceholderText(QObject::tr("Número"));
        return e;
    }
    if (type == "fecha") {
        auto *d = new QDateEdit();
        d->setCalendarPopup(true);
        d->setCursor(Qt::PointingHandCursor);
        d->setDisplayFormat("dd/MM/yyyy");
        d->setMinimumDate(QDate(1900, 1, 1));
        d->setSpecialValueText(QObject::tr("Sin fecha")); // la fecha mínima se muestra así y se guarda vacía
        d->setDate(d->minimumDate());
        return d;
    }
    if (type == "sino") {
        auto *c = new QComboBox();
        c->addItem(QObject::tr("—"), QString());
        c->addItem(QObject::tr("Sí"), QStringLiteral("Sí"));
        c->addItem(QObject::tr("No"), QStringLiteral("No"));
        c->setCursor(Qt::PointingHandCursor);
        return c;
    }
    return new QLineEdit();
}

void setCustomValue(QWidget *w, const QString &value) {
    if (auto *d = qobject_cast<QDateEdit *>(w)) {
        const QDate date = QDate::fromString(value, "yyyy-MM-dd");
        d->setDate(date.isValid() ? date : d->minimumDate());
    } else if (auto *c = qobject_cast<QComboBox *>(w)) {
        c->setCurrentIndex(qMax(0, c->findData(value)));
    } else if (auto *e = qobject_cast<QLineEdit *>(w)) {
        e->setText(value);
    }
}

QString customValue(const QWidget *w) {
    if (auto *d = qobject_cast<const QDateEdit *>(w)) return d->date() == d->minimumDate() ? QString() : d->date().toString("yyyy-MM-dd");
    if (auto *c = qobject_cast<const QComboBox *>(w)) return c->currentData().toString();
    if (auto *e = qobject_cast<const QLineEdit *>(w)) return e->text().trimmed();
    return QString();
}

// Etiqueta de un campo personalizado: doble clic la vuelve un campo de texto para renombrarlo ahí mismo.
// Solo Enter guarda; Esc o salir del campo cancela.
class EditableLabel : public QLabel {
public:
    EditableLabel(const QString &name, std::function<void(const QString &)> onRename)
        : QLabel(name + ":"), m_name(name), m_onRename(std::move(onRename)) {
        setToolTip(QObject::tr("Doble clic para renombrar el campo"));
        setCursor(Qt::IBeamCursor);
    }
    void startEditing() {
        if (m_editor) return;
        m_editor = new QLineEdit(m_name, this);
        m_editor->setAccessibleName(QObject::tr("Nuevo nombre de %1").arg(m_name));
        m_editor->resize(qMax(width(), 140), m_editor->sizeHint().height());
        m_editor->selectAll();
        m_editor->show();
        m_editor->setFocus();
        m_editor->installEventFilter(this);
        connect(m_editor, &QLineEdit::returnPressed, this, [this] { finish(true); });
    }

protected:
    void mouseDoubleClickEvent(QMouseEvent *) override { startEditing(); }
    bool eventFilter(QObject *watched, QEvent *event) override {
        if (watched == m_editor && event->type() == QEvent::KeyPress && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
            finish(false);
            return true;
        }
        if (watched == m_editor && event->type() == QEvent::FocusOut) finish(false);
        return QLabel::eventFilter(watched, event);
    }

private:
    void finish(bool save) {
        if (!m_editor) return;
        const QString to = m_editor->text().trimmed();
        std::exchange(m_editor, nullptr)->deleteLater();
        // Diferido: renombrar rehace el renglón y borra esta etiqueta; no se puede hacer dentro de su propio evento.
        if (save && !to.isEmpty() && to != m_name)
            QTimer::singleShot(0, parentWidget(), [cb = m_onRename, to] { cb(to); });
    }
    QString m_name;
    std::function<void(const QString &)> m_onRename;
    QLineEdit *m_editor = nullptr;
};

// Celda que ordena por su clave (número o fecha aaaa-mm-dd) en vez de por el texto: "9" antes que "10".
class SortItem : public QTableWidgetItem {
public:
    using QTableWidgetItem::QTableWidgetItem;
    bool operator<(const QTableWidgetItem &other) const override {
        if (text().isEmpty() != other.text().isEmpty()) {
            // Vacías al final en los dos sentidos, como Excel: al ordenar de Z a A, Qt invierte esta comparación.
            const bool descending = tableWidget() && tableWidget()->horizontalHeader()->sortIndicatorOrder() == Qt::DescendingOrder;
            return descending ? text().isEmpty() : other.text().isEmpty();
        }
        const QVariant a = data(Qt::UserRole), b = other.data(Qt::UserRole);
        if (a.isValid() && b.isValid()) return QVariant::compare(a, b) == QPartialOrdering::Less;
        if (a.isValid() != b.isValid()) return a.isValid(); // "10 días" en una columna de fechas: después de las fechas
        return QString::localeAwareCompare(text(), other.text()) < 0;
    }
};

// Casilla dibujada como interruptor (píldora con perilla) con los colores del tema.
class ToggleSwitch : public QCheckBox {
public:
    using QCheckBox::QCheckBox;
    QSize sizeHint() const override {
        return {TrackW + 10 + fontMetrics().horizontalAdvance(text()), qMax(TrackH, fontMetrics().height()) + 4};
    }

protected:
    bool hitButton(const QPoint &) const override { return true; } // clic en el texto también cambia
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF track(0, (height() - TrackH) / 2.0, TrackW, TrackH);
        p.setPen(Qt::NoPen);
        p.setBrush(isChecked() ? Theme::color("accent") : Theme::color("border"));
        p.drawRoundedRect(track, TrackH / 2.0, TrackH / 2.0);
        const qreal knob = TrackH - 6;
        p.setBrush(Qt::white);
        p.drawEllipse(QRectF(isChecked() ? track.right() - knob - 3 : track.left() + 3, track.top() + 3, knob, knob));
        p.setPen(palette().color(isEnabled() ? QPalette::WindowText : QPalette::PlaceholderText));
        p.drawText(rect().adjusted(TrackW + 10, 0, 0, 0), Qt::AlignVCenter | Qt::AlignLeft, text());
        if (hasFocus()) {
            p.setPen(QPen(Theme::color("accent"), 1, Qt::DotLine));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(track.adjusted(-2, -2, 2, 2), TrackH / 2.0 + 2, TrackH / 2.0 + 2);
        }
    }

private:
    static constexpr int TrackW = 40, TrackH = 22;
};

// Desplazable solo a lo alto: a lo ancho pide lo que el formulario necesita, para que sus campos no se angosten.
class VerticalScrollArea : public QScrollArea {
public:
    QSize minimumSizeHint() const override {
        return {widget()->minimumSizeHint().width() + verticalScrollBar()->sizeHint().width(), QScrollArea::minimumSizeHint().height()};
    }
};
} // namespace

ProductManagementWidget::ProductManagementWidget(QWidget *parent) : QWidget(parent) {
    auto *mainLayout = new QHBoxLayout(this);

    // --- Formulario (izquierda) ---
    auto *formWidget = new QWidget();
    auto *formLayout = new QVBoxLayout(formWidget);
    m_modeLabel = new QLabel();
    m_modeLabel->setObjectName("panelTitle");
    formLayout->addWidget(m_modeLabel);
    auto *form = new QFormLayout();
    form->setHorizontalSpacing(14);
    form->setVerticalSpacing(10);

    m_barcodeEdit = new QLineEdit();
    m_barcodeEdit->setPlaceholderText(QObject::tr("Vacío = se genera automáticamente"));
    // Solo al editar: en uno nuevo basta dejarlo vacío. Llena el campo; se guarda con "Guardar cambios".
    m_newBarcodeBtn = new QPushButton(Theme::icon("refresh"), QString());
    m_newBarcodeBtn->setToolTip(QObject::tr("Generar otro código de barras. Al guardar, las etiquetas con el código anterior dejan de servir."));
    m_newBarcodeBtn->setCursor(Qt::PointingHandCursor);
    m_newBarcodeBtn->setAccessibleName(QObject::tr("Generar otro código de barras"));
    connect(m_newBarcodeBtn, &QPushButton::clicked, this, [this] { m_barcodeEdit->setText(ProductRepository::generateUniqueBarcode()); });
    auto *barcodeRow = new QHBoxLayout();
    barcodeRow->addWidget(m_barcodeEdit, 1);
    barcodeRow->addWidget(m_newBarcodeBtn);
    m_titleEdit = new QLineEdit();
    m_descriptionEdit = new QTextEdit();
    m_descriptionEdit->setFixedHeight(60); // fijo: con muchos campos no se aplasta, aparece la barra
    // Categoría como enum: solo de la lista o creando una nueva con "+", nunca texto libre.
    m_categoryCombo = new QComboBox();
    m_categoryCombo->setCursor(Qt::PointingHandCursor);
    m_categoryCombo->addItem(QObject::tr("(Sin categoría)"), QString());
    auto *newCategoryBtn = new QPushButton(Theme::icon("plus"), QString());
    newCategoryBtn->setToolTip(QObject::tr("Nueva categoría"));
    newCategoryBtn->setCursor(Qt::PointingHandCursor);
    newCategoryBtn->setAccessibleName(QObject::tr("Nueva categoría"));
    auto *categoryRow = new QHBoxLayout();
    categoryRow->addWidget(m_categoryCombo, 1);
    categoryRow->addWidget(newCategoryBtn);
    auto *manageCategoriesBtn = new QPushButton(Theme::icon("settings"), QString());
    manageCategoriesBtn->setToolTip(QObject::tr("Renombrar o borrar categorías"));
    manageCategoriesBtn->setCursor(Qt::PointingHandCursor);
    manageCategoriesBtn->setAccessibleName(QObject::tr("Administrar categorías"));
    categoryRow->addWidget(manageCategoriesBtn);
    m_priceSpin = new QDoubleSpinBox();
    m_priceSpin->setCursor(Qt::PointingHandCursor);
    m_priceSpin->setRange(0, 999999);
    m_priceSpin->setDecimals(2);
    m_priceSpin->setPrefix("$ ");
    m_soldByWeightCheck = new QCheckBox(QObject::tr("Se vende por gramos (peso)"));
    m_soldByWeightCheck->setCursor(Qt::PointingHandCursor);
    m_trackStockCheck = new QCheckBox(QObject::tr("Controlar inventario"));
    m_trackStockCheck->setCursor(Qt::PointingHandCursor);
    m_trackStockCheck->setToolTip(QObject::tr("Avisa cuando una venta deja las existencias en el mínimo crítico o por debajo"));
    m_minStockSpin = new QDoubleSpinBox();
    m_minStockSpin->setCursor(Qt::PointingHandCursor);
    m_minStockSpin->setRange(0, 9999999);
    m_minStockSpin->setDecimals(3);
    m_minStockSpin->setAccessibleName(QObject::tr("Existencias mínimas"));
    m_minStockSpin->setToolTip(QObject::tr("Al llegar a esta cantidad se avisa al cajero y, si está activado, al administrador por Telegram"));
    m_stockSpin = new QDoubleSpinBox();
    m_stockSpin->setCursor(Qt::PointingHandCursor);
    m_stockSpin->setRange(0, 9999999);
    m_stockSpin->setDecimals(3);

    form->addRow(QObject::tr("Código de barras:"), barcodeRow);
    form->addRow(QObject::tr("Título:"), m_titleEdit);
    form->addRow(QObject::tr("Descripción (opcional):"), m_descriptionEdit);
    form->addRow(QObject::tr("Categoría:"), categoryRow);

    // Compuesto: primero se buscan los productos que lo forman; el precio es su suma más un extra opcional.
    m_compositeSwitch = new ToggleSwitch(QObject::tr("Producto compuesto"));
    m_compositeSwitch->setCursor(Qt::PointingHandCursor);
    m_compositeSwitch->setToolTip(QObject::tr("Hecho de otros productos: al venderlo descuenta las existencias de cada uno"));
    m_compositePanel = new QWidget();
    m_compositePanel->setToolTip(m_compositeSwitch->toolTip());
    auto *compositeLayout = new QVBoxLayout(m_compositePanel);
    compositeLayout->setContentsMargins(0, 0, 0, 0);
    m_componentSearch = new QLineEdit();
    m_componentSearch->setPlaceholderText(QObject::tr("Buscar producto por nombre o código de barras…  (Enter: agregar)"));
    m_componentSearch->addAction(Theme::icon("search"), QLineEdit::LeadingPosition);
    m_componentSearch->setClearButtonEnabled(true);
    m_componentSearch->setAccessibleName(QObject::tr("Buscar producto para agregar al compuesto"));
    auto *completer = new QCompleter(new QStandardItemModel(this), this);
    completer->setCaseSensitivity(Qt::CaseInsensitive);
    completer->setFilterMode(Qt::MatchContains); // "coca" encuentra "Refresco Coca-Cola"; también parte del código
    completer->setMaxVisibleItems(10);
    m_componentSearch->setCompleter(completer);
    m_componentTable = new QTableWidget(0, 5);
    m_componentTable->setHorizontalHeaderLabels({QObject::tr("Producto"), QObject::tr("Precio"), QObject::tr("Cantidad"),
                                                 QObject::tr("Subtotal"), QString()});
    m_componentTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_componentTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_componentTable->verticalHeader()->hide();
    m_componentTable->verticalHeader()->setDefaultSectionSize(40); // cabe el control de cantidad
    m_componentTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_componentTable->setSelectionMode(QAbstractItemView::NoSelection);
    m_componentTable->setFixedHeight(150);
    m_componentTable->setAccessibleName(QObject::tr("Productos que forman el compuesto"));
    m_componentSumLabel = new QLabel();
    m_extraSpin = new QDoubleSpinBox();
    m_extraSpin->setCursor(Qt::PointingHandCursor);
    m_extraSpin->setRange(0, 999999);
    m_extraSpin->setPrefix("$ ");
    m_extraSpin->setAccessibleName(QObject::tr("Extra sobre la suma"));
    m_extraSpin->setToolTip(QObject::tr("Opcional: lo que se cobra de más sobre la suma (preparación, empaque…)"));
    m_compositePriceLabel = new QLabel();
    m_compositePriceLabel->setObjectName("panelTitle");
    auto *sumRow = new QHBoxLayout();
    sumRow->addWidget(m_componentSumLabel);
    sumRow->addWidget(new QLabel(QObject::tr("+ Extra:")));
    sumRow->addWidget(m_extraSpin);
    sumRow->addStretch();
    compositeLayout->addWidget(m_componentSearch);
    compositeLayout->addWidget(m_componentTable);
    compositeLayout->addLayout(sumRow);
    compositeLayout->addWidget(m_compositePriceLabel, 0, Qt::AlignRight); // en su línea: junto a la suma no cabía
    // Ancho reservado para montos grandes: el formulario no se ensancha solo cuando el texto crece.
    m_componentSumLabel->setMinimumWidth(m_componentSumLabel->fontMetrics().horizontalAdvance(QObject::tr("Suma de productos: $%1").arg("99999.99")));
    m_compositePriceLabel->setText(QObject::tr("Precio de venta: $%1").arg("99999.99"));
    m_compositePriceLabel->setMinimumWidth(m_compositePriceLabel->sizeHint().width());
    m_compositePanel->hide();
    form->addRow(m_compositeSwitch);
    form->addRow(m_compositePanel);
    connect(completer, qOverload<const QModelIndex &>(&QCompleter::activated), this, [this](const QModelIndex &index) {
        addComponentRow(index.data(Qt::UserRole).toInt(), 0);
        QTimer::singleShot(0, m_componentSearch, &QLineEdit::clear); // después de que el completer escriba su texto
    });
    connect(m_componentSearch, &QLineEdit::returnPressed, this, &ProductManagementWidget::addSearchedComponent);
    connect(m_extraSpin, &QDoubleSpinBox::valueChanged, this, &ProductManagementWidget::updateCompositePrice);
    // Encendido, el precio de venta se arma abajo (suma + extra) y se vende por pieza: esos renglones se ocultan.
    connect(m_compositeSwitch, &QCheckBox::toggled, this, [this, form](bool on) {
        m_compositePanel->setVisible(on);
        form->setRowVisible(m_priceSpin, !on);
        form->setRowVisible(m_soldByWeightCheck, !on);
        if (on) {
            m_soldByWeightCheck->setChecked(false);
            m_componentSearch->setFocus();
        }
        updateCompositePrice();
    });

    form->addRow(QObject::tr("Precio de venta:"), m_priceSpin);
    connect(m_soldByWeightCheck, &QCheckBox::toggled, this, [this, form](bool byWeight) {
        static_cast<QLabel *>(form->labelForField(m_priceSpin))->setText(byWeight ? QObject::tr("Precio por kg:") : QObject::tr("Precio de venta:"));
    });
    form->addRow(m_soldByWeightCheck);
    form->addRow(m_trackStockCheck);
    form->addRow(QObject::tr("Existencias:"), m_stockSpin);
    form->addRow(QObject::tr("Existencias mínimas:"), m_minStockSpin);
    // El mínimo solo importa si se controla el inventario: sin la casilla, ni se ve.
    form->setRowVisible(m_minStockSpin, false);
    connect(m_trackStockCheck, &QCheckBox::toggled, this, [form, this](bool on) { form->setRowVisible(m_minStockSpin, on); });
    // Garantía: la casilla activa los días; por ley no menos de Product::MinWarrantyDays.
    m_warrantyCheck = new QCheckBox(QObject::tr("Tiene garantía"));
    m_warrantyCheck->setCursor(Qt::PointingHandCursor);
    m_warrantyCheck->setToolTip(QObject::tr("La devolución por falla se acepta hasta los días de la garantía"));
    m_warrantyDaysSpin = new QSpinBox();
    m_warrantyDaysSpin->setCursor(Qt::PointingHandCursor);
    m_warrantyDaysSpin->setRange(Product::MinWarrantyDays, 3650);
    m_warrantyDaysSpin->setAccessibleName(QObject::tr("Días de garantía"));
    m_warrantyDaysSpin->setToolTip(QObject::tr("Días naturales desde la venta; por ley, mínimo %1").arg(Product::MinWarrantyDays));
    form->addRow(m_warrantyCheck);
    form->addRow(QObject::tr("Días de garantía:"), m_warrantyDaysSpin);
    form->setRowVisible(m_warrantyDaysSpin, false);
    connect(m_warrantyCheck, &QCheckBox::toggled, this, [form, this](bool on) { form->setRowVisible(m_warrantyDaysSpin, on); });
    formLayout->addLayout(form);
    // Los campos personalizados van en el mismo formulario: en uno aparte sus etiquetas no se alineaban.
    m_customForm = form;
    auto *addFieldBtn = new QPushButton(Theme::icon("plus"), QObject::tr("Agregar campo personalizado"));
    auto *fieldRow = new QHBoxLayout();
    fieldRow->addWidget(addFieldBtn, 1);
    formLayout->addLayout(fieldRow);

    auto *imageRow = new QHBoxLayout();
    m_imagePreview = new QLabel(QObject::tr("Sin imagen"));
    m_imagePreview->setFixedSize(100, 100);
    m_imagePreview->setAlignment(Qt::AlignCenter);
    m_imagePreview->setObjectName("imagePreview");
    auto *chooseImageBtn = new QPushButton(Theme::icon("photo"), QObject::tr("Elegir imagen (opcional)"));
    imageRow->addWidget(m_imagePreview);
    imageRow->addWidget(chooseImageBtn);
    if (StoreConfigRepository::load().restaurant) { // el cliente gira el platillo en el menú web
        auto *modelBtn = new QPushButton(QObject::tr("Modelo 3D…"));
        imageRow->addWidget(modelBtn);
        connect(modelBtn, &QPushButton::clicked, this, &ProductManagementWidget::onModel3d);
    }
    formLayout->addLayout(imageRow);

    auto *btnRow = new QHBoxLayout();
    m_newBtn = new QPushButton(Theme::icon("plus"), QString());
    m_saveBtn = new QPushButton(Theme::icon("device-floppy-w"), QString());
    auto *printLabelBtn = new QPushButton(Theme::icon("tag"), QObject::tr("Imprimir etiqueta"));
    m_saveBtn->setObjectName("primary");
    // Con historial solo se desactiva: las ventas pasadas apuntan al producto. Eliminar es para el que nunca se usó.
    m_activeBtn = new QPushButton();
    m_deleteBtn = new QPushButton(QObject::tr("Eliminar"));
    Theme::makeDanger(m_deleteBtn); // aquí: si ya se le aplicó el estilo, el color no cambia
    btnRow->addWidget(m_newBtn);
    btnRow->addWidget(m_saveBtn);
    btnRow->addWidget(printLabelBtn);
    formLayout->addLayout(btnRow);
    auto *removeRow = new QHBoxLayout();
    removeRow->addWidget(m_activeBtn);
    removeRow->addWidget(m_deleteBtn);
    formLayout->addLayout(removeRow);
    formLayout->addStretch();

    // --- Tabla (derecha) ---
    // Como la hoja que se exporta: ID, las columnas fijas del CSV y una por cada campo personalizado.
    m_table = new QTableWidget();
    m_table->setObjectName("checkTable"); // casillas con borde: la vacía se ve también en oscuro
    m_table->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_table->setWordWrap(false);
    m_table->setSortingEnabled(true); // clic en el encabezado ordena; otro clic invierte
    m_table->horizontalHeader()->setSortIndicator(-1, Qt::AscendingOrder); // al abrir, en el orden de la base
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);

    // El formulario se desplaza solo, sin arrastrar la tabla: con muchos campos personalizados no se comprime.
    auto *formScroll = new VerticalScrollArea();
    formScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    formScroll->setWidget(formWidget);
    formScroll->setWidgetResizable(true);
    formScroll->setFrameShape(QFrame::NoFrame);
    formScroll->viewport()->setAutoFillBackground(false);
    formWidget->setAutoFillBackground(false);
    mainLayout->addWidget(formScroll, 1);
    auto *tableSide = new QVBoxLayout();
    auto *ioRow = new QHBoxLayout();
    auto *importBtn = new QPushButton(QObject::tr("Importar desde Excel (CSV)"));
    auto *exportBtn = new QPushButton(QObject::tr("Exportar a Excel (CSV)"));
    m_labelsBtn = new QPushButton(Theme::icon("tag"), QString());
    m_labelsBtn->setToolTip(QObject::tr("Etiquetas de los productos marcados en la tabla"));
    ioRow->addWidget(m_labelsBtn);
    ioRow->addStretch();
    ioRow->addWidget(importBtn);
    ioRow->addWidget(exportBtn);
    tableSide->addLayout(ioRow);
    tableSide->addWidget(m_table);
    mainLayout->addLayout(tableSide, 2);

    // Sin editar productos, el formulario solo consulta: no hay con qué guardar ni tocar categorías.
    const User &me = SessionManager::instance().currentUser();
    for (QWidget *w : {static_cast<QWidget *>(m_saveBtn), static_cast<QWidget *>(newCategoryBtn), static_cast<QWidget *>(manageCategoriesBtn),
                       static_cast<QWidget *>(addFieldBtn)})
        w->setVisible(me.has(Perm::Productos));
    importBtn->setVisible(me.has(Perm::ProductosCsv));
    exportBtn->setVisible(me.has(Perm::ProductosCsv));
    connect(m_newBtn, &QPushButton::clicked, this, &ProductManagementWidget::onNew);
    connect(m_saveBtn, &QPushButton::clicked, this, &ProductManagementWidget::onSave);
    connect(chooseImageBtn, &QPushButton::clicked, this, &ProductManagementWidget::onChooseImage);
    connect(printLabelBtn, &QPushButton::clicked, this, &ProductManagementWidget::onPrintLabel);
    connect(m_activeBtn, &QPushButton::clicked, this, &ProductManagementWidget::onToggleActive);
    Theme::makeDelete(m_deleteBtn, m_table);
    connect(m_deleteBtn, &QPushButton::clicked, this, &ProductManagementWidget::onDelete);
    connect(newCategoryBtn, &QPushButton::clicked, this, &ProductManagementWidget::onNewCategory);
    connect(manageCategoriesBtn, &QPushButton::clicked, this, &ProductManagementWidget::onManageCategories);
    connect(addFieldBtn, &QPushButton::clicked, this, &ProductManagementWidget::onAddCustomField);
    connect(importBtn, &QPushButton::clicked, this, &ProductManagementWidget::onImport);
    connect(exportBtn, &QPushButton::clicked, this, &ProductManagementWidget::onExport);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &ProductManagementWidget::onRowSelected);
    connect(m_labelsBtn, &QPushButton::clicked, this, &ProductManagementWidget::onPrintLabels);
    connect(m_table, &QTableWidget::itemChanged, this, [this](QTableWidgetItem *item) {
        if (item->column() != 0) return;
        m_boxToggled = true;
        const int id = item->text().toInt();
        if (item->checkState() == Qt::Checked) m_labelIds.insert(id);
        else m_labelIds.remove(id);
        updateLabelsButton();
    });
    connect(m_table, &QTableWidget::itemClicked, this, [this](QTableWidgetItem *item) {
        // Marcar casillas para etiquetas no es salir del producto: sigue abierto, con sus cambios.
        if (std::exchange(m_boxToggled, false) && item->column() == 0 && formState() != m_loaded) return selectEditing();
        onRowSelected();
    });

    refreshTable();
    onNew();
    // Ancho fijo: así el formulario no cambia de tamaño ni se recorre de lado al mostrar u ocultar renglones.
    // shortcut: un campo personalizado con nombre muy largo se recorta; si pasa, envolver etiquetas o subir el ancho.
    formScroll->setFixedWidth(qMax(formScroll->minimumSizeHint().width(), 480));
}

void ProductManagementWidget::updateMode() {
    bool editing = m_editingId > 0;
    m_modeLabel->setText(editing ? QObject::tr("Editando: %1%2").arg(m_titleEdit->text(), m_editingActive ? "" : QObject::tr(" (desactivado)"))
                                 : QObject::tr("Nuevo producto"));
    m_newBarcodeBtn->setVisible(editing && SessionManager::instance().currentUser().has(Perm::Productos));
    for (QPushButton *b : {m_activeBtn, m_deleteBtn}) b->setVisible(editing && SessionManager::instance().currentUser().has(Perm::ProductosBaja));
    m_activeBtn->setText(m_editingActive ? QObject::tr("Desactivar") : QObject::tr("Reactivar"));
    m_activeBtn->setToolTip(m_editingActive ? QObject::tr("Ya no aparece en ventas; se conserva en el historial") : QObject::tr("Vuelve a aparecer en ventas"));
    m_saveBtn->setText(editing ? QObject::tr("Guardar cambios") : QObject::tr("Crear producto"));
    m_newBtn->setText(editing ? QObject::tr("Cancelar edición") : QObject::tr("Limpiar"));
    m_newBtn->setToolTip(editing ? QObject::tr("Descarta los cambios y vuelve a crear un producto nuevo") : QObject::tr("Vacía el formulario"));
}

void ProductManagementWidget::onNew() {
    m_editingId = -1;
    m_editingActive = true;
    m_table->clearSelection();
    m_barcodeEdit->clear();
    m_titleEdit->clear();
    m_descriptionEdit->clear();
    m_categoryCombo->setCurrentIndex(0);
    for (QWidget *w : std::as_const(m_customEdits)) setCustomValue(w, QString());
    m_priceSpin->setValue(0);
    m_soldByWeightCheck->setChecked(false);
    m_trackStockCheck->setChecked(false);
    m_stockSpin->setValue(0);
    m_minStockSpin->setValue(0);
    m_warrantyCheck->setChecked(false);
    m_warrantyDaysSpin->setValue(Product::MinWarrantyDays);
    m_componentTable->setRowCount(0);
    m_extraSpin->setValue(0);
    m_compositeSwitch->setChecked(false);
    updateCompositePrice();
    m_image.clear();
    showImage();
    updateMode();
    m_loaded = formState();
}

void ProductManagementWidget::loadIntoForm(const Product &p) {
    m_editingId = p.id;
    m_editingActive = p.active;
    m_barcodeEdit->setText(p.barcode);
    m_titleEdit->setText(p.title);
    m_descriptionEdit->setPlainText(p.description);
    setCategory(p.category);
    for (auto it = m_customEdits.cbegin(); it != m_customEdits.cend(); ++it)
        setCustomValue(it.value(), p.custom.value(it.key()).toString());
    m_soldByWeightCheck->setChecked(p.soldByWeight);
    m_priceSpin->setValue(p.soldByWeight ? p.price * 1000 : p.price); // por peso: la BD guarda precio por gramo
    m_trackStockCheck->setChecked(p.trackStock);
    m_stockSpin->setValue(p.stock);
    m_minStockSpin->setValue(p.minStock);
    m_warrantyCheck->setChecked(p.warrantyDays > 0);
    m_warrantyDaysSpin->setValue(p.warrantyDays > 0 ? p.warrantyDays : Product::MinWarrantyDays);
    m_componentTable->setRowCount(0);
    for (const ProductComponent &c : ProductRepository::components(p.id)) addComponentRow(c.productId, c.quantity);
    m_extraSpin->setValue(p.compositeExtra);
    m_compositeSwitch->setChecked(m_componentTable->rowCount() > 0);
    updateCompositePrice();
    m_image = p.image;
    showImage();
    updateMode();
    m_loaded = formState();
}

Product ProductManagementWidget::formToProduct() const {
    Product p;
    p.id = m_editingId;
    p.barcode = m_barcodeEdit->text().trimmed();
    p.title = m_titleEdit->text().trimmed();
    p.description = m_descriptionEdit->toPlainText().trimmed();
    p.category = m_categoryCombo->currentData().toString();
    for (auto it = m_customEdits.cbegin(); it != m_customEdits.cend(); ++it)
        p.custom[it.key()] = customValue(it.value());
    p.soldByWeight = m_soldByWeightCheck->isChecked(); // antes del precio: por peso se guarda por gramo
    p.price = p.soldByWeight ? m_priceSpin->value() / 1000 : m_priceSpin->value();
    p.trackStock = m_trackStockCheck->isChecked();
    p.stock = m_stockSpin->value();
    p.minStock = m_minStockSpin->value();
    p.warrantyDays = m_warrantyCheck->isChecked() ? m_warrantyDaysSpin->value() : 0;
    p.image = m_image;
    p.active = m_editingActive;
    return p;
}

void ProductManagementWidget::onSave() {
    if (!Authorization::request(this, Perm::Productos, QObject::tr("Guardar un producto"))) return;
    Product p = formToProduct();
    for (auto it = p.custom.begin(); it != p.custom.end(); ++it) { // forma canónica: "1,5" se guarda 1.5
        QString error;
        it.value() = ProductCsv::normalizeCustom(m_customTypes.value(it.key(), "texto"), it.value().toString(), &error);
        if (!error.isEmpty())
            return void(QMessageBox::warning(this, QObject::tr("Dato inválido"), QObject::tr("%1: %2").arg(it.key(), error)));
    }
    if (p.title.isEmpty()) {
        QMessageBox::warning(this, QObject::tr("Falta información"), QObject::tr("El título del producto es obligatorio."));
        return;
    }
    if (m_compositeSwitch->isChecked() && formComponents().isEmpty())
        return void(QMessageBox::warning(this, QObject::tr("Producto compuesto"),
                                         QObject::tr("Busca y agrega al menos un producto, o apaga \"Producto compuesto\".")));
    if (p.price <= 0) {
        QMessageBox::warning(this, QObject::tr("Precio inválido"), QObject::tr("El precio de venta debe ser mayor a cero."));
        return;
    }

    const bool created = p.id <= 0;
    bool ok;
    if (!created) {
        ok = ProductRepository::update(p);
    } else {
        ok = ProductRepository::create(p);
    }

    if (!ok) {
        QMessageBox::critical(this, QObject::tr("Error"), QObject::tr("No se pudo guardar el producto (¿código de barras duplicado?)."));
        return;
    }
    QString error;
    const QVector<ProductComponent> components = formComponents();
    if ((!components.isEmpty() || ProductRepository::compositeIds().contains(p.id))
        && !ProductRepository::setComposite(p.id, components, m_extraSpin->value(), &error)) {
        QMessageBox::warning(this, QObject::tr("Compuesto"), error);
        m_editingId = p.id; // el producto sí quedó guardado
        refreshTable();
        return;
    }
    p = ProductRepository::findById(p.id).value_or(p); // precio recalculado

    QMessageBox::information(this, QObject::tr("Guardado"), QObject::tr("Producto guardado. Código de barras: %1").arg(p.barcode));
    refreshTable();
    if (created) { // vacío y listo para capturar el siguiente
        onNew();
        m_barcodeEdit->setFocus();
    } else {
        loadIntoForm(p);
    }
}

void ProductManagementWidget::onChooseImage() {
    QString path = QFileDialog::getOpenFileName(this, QObject::tr("Elegir imagen"), QString(), QObject::tr("Imágenes (*.png *.jpg *.jpeg *.bmp)"));
    if (path.isEmpty()) return;
    QImage img(path);
    if (img.isNull()) {
        QMessageBox::warning(this, QObject::tr("Imagen inválida"), QObject::tr("No se pudo leer esa imagen."));
        return;
    }
    m_image = ProductRepository::encodeImage(img);
    showImage();
}

void ProductManagementWidget::showImage() {
    QPixmap pix;
    pix.loadFromData(m_image);
    if (pix.isNull()) {
        m_imagePreview->setPixmap(QPixmap());
        m_imagePreview->setText(QObject::tr("Sin imagen"));
    } else {
        m_imagePreview->setPixmap(pix.scaled(100, 100, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    }
}

void ProductManagementWidget::onPrintLabel() {
    if (m_barcodeEdit->text().trimmed().isEmpty()) {
        QMessageBox::information(this, QObject::tr("Falta código"), QObject::tr("Guarda el producto primero para generar su código de barras."));
        return;
    }

    showLabelDialog({formToProduct()}, StoreConfigRepository::load().storeName, this);
}

// Los marcados con la casilla; sin marcas, las filas resaltadas (Ctrl o Mayús + clic).
void ProductManagementWidget::onPrintLabels() {
    QVector<Product> chosen;
    for (int row = 0; row < m_table->rowCount(); ++row) { // en el orden en que se ven
        const int id = m_table->item(row, 0)->text().toInt();
        if (m_labelIds.isEmpty() ? !m_table->selectionModel()->isRowSelected(row) : !m_labelIds.contains(id)) continue;
        if (const auto p = ProductRepository::findById(id)) chosen.append(*p);
    }
    if (chosen.isEmpty()) {
        QMessageBox::information(this, QObject::tr("Imprimir etiquetas"), QObject::tr("Marca en la tabla la casilla de los productos que quieras etiquetar."));
        return;
    }
    showLabelDialog(chosen, StoreConfigRepository::load().storeName, this);
}

void ProductManagementWidget::updateLabelsButton() {
    m_labelsBtn->setText(m_labelIds.isEmpty() ? QObject::tr("Imprimir etiquetas") : QObject::tr("Imprimir etiquetas (%1)").arg(m_labelIds.size()));
}

void ProductManagementWidget::onToggleActive() {
    if (m_editingId <= 0 || !Authorization::request(this, Perm::ProductosBaja, QObject::tr("Dar de baja o reactivar un producto"))) return;
    const bool activate = !m_editingActive;
    if (!activate && QMessageBox::question(this, QObject::tr("Desactivar producto"),
            QObject::tr("¿Desactivar \"%1\"? Ya no aparecerá en ventas, pero se conserva en el historial y puedes reactivarlo.")
                .arg(m_titleEdit->text())) != QMessageBox::Yes)
        return;
    if (!ProductRepository::setActive(m_editingId, activate)) {
        QMessageBox::critical(this, QObject::tr("Error"), QObject::tr("No se pudo cambiar el estado del producto."));
        return;
    }
    m_editingActive = activate;
    refreshTable();
    updateMode();
}

void ProductManagementWidget::onDelete() {
    if (m_editingId <= 0 || !Authorization::request(this, Perm::ProductosBaja, QObject::tr("Eliminar un producto"))) return;
    const auto product = ProductRepository::findById(m_editingId); // el nombre guardado, no el que se esté escribiendo
    if (!product || !Theme::confirmDelete(this, QObject::tr("Eliminar producto"),
                                          QObject::tr("¿Eliminar \"%1\"? También se borran sus promociones. No se puede deshacer.").arg(product->title)))
        return;
    QString error;
    if (!ProductRepository::remove(product->id, SessionManager::instance().currentUser(), &error)) {
        QMessageBox::warning(this, QObject::tr("No se puede eliminar"), error);
        return;
    }
    refreshTable();
    onNew();
}

void ProductManagementWidget::onModel3d() {
    if (m_editingId < 0)
        return void(QMessageBox::information(this, QObject::tr("Modelo 3D"), QObject::tr("Elige o guarda primero el producto.")));
    const bool has = !ProductRepository::model(m_editingId).isEmpty();
    if (has) {
        QMessageBox ask(QMessageBox::Question, QObject::tr("Modelo 3D"), QObject::tr("Este platillo ya tiene modelo 3D."), QMessageBox::Cancel, this);
        QPushButton *replace = ask.addButton(QObject::tr("Reemplazar…"), QMessageBox::AcceptRole);
        QPushButton *remove = ask.addButton(QObject::tr("Quitar"), QMessageBox::DestructiveRole);
        ask.exec();
        if (ask.clickedButton() == remove) {
            ProductRepository::setModel(m_editingId, {});
            return;
        }
        if (ask.clickedButton() != replace) return;
    }
    const QString path = QFileDialog::getOpenFileName(this, QObject::tr("Modelo 3D del platillo"), QString(), QObject::tr("glTF binario (*.glb)"));
    if (path.isEmpty()) return;
    QFile f(path);
    constexpr qint64 MaxSize = 20 * 1024 * 1024; // lo descarga cada teléfono por el wifi del local
    if (f.size() > MaxSize)
        return void(QMessageBox::warning(this, QObject::tr("Modelo 3D"), QObject::tr("El modelo pesa más de 20 MB: redúcelo (menos polígonos, texturas más chicas).")));
    if (!f.open(QIODevice::ReadOnly)) return void(QMessageBox::warning(this, QObject::tr("Modelo 3D"), QObject::tr("No se pudo leer el archivo.")));
    const QByteArray glb = f.readAll();
    if (!glb.startsWith("glTF")) // cabecera de un .glb
        return void(QMessageBox::warning(this, QObject::tr("Modelo 3D"), QObject::tr("No es un archivo .glb válido.")));
    if (!ProductRepository::setModel(m_editingId, glb))
        return void(QMessageBox::critical(this, QObject::tr("Modelo 3D"), QObject::tr("No se pudo guardar el modelo.")));
    QMessageBox::information(this, QObject::tr("Modelo 3D"), QObject::tr("Modelo guardado. Se ve en el menú de clientes si está activado \"Platillos en 3D\"."));
}

QVariantList ProductManagementWidget::formState() const {
    const Product p = formToProduct();
    QStringList components;
    for (const ProductComponent &c : formComponents()) components << QString("%1:%2").arg(c.productId).arg(c.quantity);
    QVariantMap custom;
    for (auto it = p.custom.cbegin(); it != p.custom.cend(); ++it)
        if (!it.value().toString().isEmpty()) custom[it.key()] = it.value(); // un campo recién creado y vacío no es un cambio
    return {p.barcode, p.title, p.description, p.category, p.image, p.price, p.soldByWeight, p.stock, p.trackStock, p.minStock,
            p.warrantyDays, custom, m_compositeSwitch->isChecked(), components, m_extraSpin->value()};
}

void ProductManagementWidget::selectEditing() {
    const QSignalBlocker block(m_table);
    m_table->clearSelection();
    for (int row = 0; row < m_table->rowCount(); ++row)
        if (m_table->item(row, 0)->text().toInt() == m_editingId) return m_table->selectRow(row);
}

void ProductManagementWidget::onRowSelected() {
    int row = m_table->currentRow();
    if (row < 0 || m_table->selectedItems().isEmpty()) return; // clearSelection() deja currentRow
    int id = m_table->item(row, 0)->text().toInt();
    if (id == m_editingId) return; // ya está en el formulario, quizá con cambios
    if (formState() != m_loaded && SessionManager::instance().currentUser().has(Perm::Productos)) {
        // Con el botón aún presionado, la pregunta se comería el soltar (y la casilla no se marcaría): se espera a itemClicked.
        if (QApplication::mouseButtons() != Qt::NoButton) return;
        const QString name = m_titleEdit->text().trimmed();
        QMessageBox ask(QMessageBox::Warning, QObject::tr("Cambios sin guardar"),
                        m_editingId > 0 ? QObject::tr("Hay cambios sin guardar en \"%1\". Si abres otro producto se perderán.").arg(name)
                                        : QObject::tr("El producto nuevo no se ha guardado. Si abres otro producto se perderá lo que escribiste."),
                        QMessageBox::NoButton, this);
        QPushButton *stay = ask.addButton(QObject::tr("Seguir editando"), QMessageBox::RejectRole);
        QPushButton *discard = ask.addButton(QObject::tr("Descartar cambios"), QMessageBox::DestructiveRole);
        ask.setDefaultButton(stay); // Enter o Esc por descuido no pierden nada
        ask.setEscapeButton(stay);
        ask.exec();
        if (ask.clickedButton() != discard) return selectEditing();
    }
    auto productOpt = ProductRepository::findById(id);
    if (productOpt.has_value()) loadIntoForm(productOpt.value());
}

void ProductManagementWidget::refreshTable() {
    auto products = ProductRepository::all(false);
    m_customTypes = ProductRepository::customFieldTypes(); // antes de crear controles: cada uno según su tipo
    const QString selected = m_categoryCombo->currentData().toString();
    while (m_categoryCombo->count() > 1) m_categoryCombo->removeItem(1);
    QStringList customNames = m_customTypes.keys();
    for (const Product &p : std::as_const(products))
        for (const QString &name : p.custom.keys())
            if (!customNames.contains(name)) customNames.append(name);
    customNames.sort(Qt::CaseInsensitive);
    QStringList headers = {QObject::tr("ID")};
    for (const QString &f : ProductCsv::FieldNames) headers.append(QObject::tr(f.toUtf8())); // mismos nombres que el diálogo de importar
    headers += customNames;
    const QSet<int> marked = std::exchange(m_labelIds, {}); // se vuelven a marcar abajo los que sigan existiendo
    const QSignalBlocker block(m_table);
    m_table->setSortingEnabled(false); // si no, cada setItem reacomoda las filas a medio llenar
    m_table->clear();
    m_table->setColumnCount(headers.size());
    m_table->setHorizontalHeaderLabels(headers);
    m_table->setRowCount(products.size());
    const int firstCustom = 1 + ProductCsv::FieldNames.size();
    for (int i = 0; i < products.size(); ++i) {
        const auto &p = products[i];
        QStringList cells = QStringList{QString::number(p.id)} + ProductCsv::fields(p);
        for (int f : {ProductCsv::SoldByWeight, ProductCsv::TrackStock, ProductCsv::Active}) // el CSV siempre dice Sí/No
            cells[1 + f] = QObject::tr(cells[1 + f].toUtf8());
        QVector<QVariant> keys(cells.size());
        for (const QString &name : customNames) {
            QString v = p.custom.value(name).toString();
            if (m_customTypes.value(name) == "fecha") // se guarda aaaa-mm-dd; se muestra como en Excel
                if (const QDate d = QDate::fromString(v, "yyyy-MM-dd"); d.isValid()) {
                    keys.append(v); // aaaa-mm-dd ordena bien como texto
                    cells.append(d.toString("dd/MM/yyyy"));
                    continue;
                }
            keys.append(QVariant());
            cells.append(m_customTypes.value(name) == "sino" && !v.isEmpty() ? QObject::tr(v.toUtf8()) : v);
        }
        for (int c = 0; c < cells.size(); ++c) {
            auto *item = new SortItem(cells[c].simplified()); // la descripción puede traer saltos de línea
            const bool numeric = c == 0 || c == 1 + ProductCsv::Price || c == 1 + ProductCsv::Stock || c == 1 + ProductCsv::MinStock
                                 || (c >= firstCustom && m_customTypes.value(customNames[c - firstCustom]) == "numero");
            if (numeric) item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            bool isNumber = false;
            const double n = cells[c].toDouble(&isNumber); // fields() y la BD ya los dan con punto decimal
            if (numeric && isNumber) item->setData(Qt::UserRole, n);
            else if (keys[c].isValid()) item->setData(Qt::UserRole, keys[c]);
            if (!p.active) item->setForeground(palette().color(QPalette::PlaceholderText)); // desactivado: atenuado
            if (c == 0) { // casilla: imprimir su etiqueta
                item->setCheckState(marked.contains(p.id) ? Qt::Checked : Qt::Unchecked);
                if (marked.contains(p.id)) m_labelIds.insert(p.id);
            }
            m_table->setItem(i, c, item);
        }
        if (!p.category.isEmpty() && m_categoryCombo->findData(p.category) < 0)
            m_categoryCombo->addItem(p.category, p.category);
        for (const QString &name : p.custom.keys()) ensureCustomField(name);
    }
    for (const QString &name : m_customTypes.keys()) ensureCustomField(name); // también los que aún no usa ningún producto
    updateLabelsButton();
    m_table->setSortingEnabled(true); // reaplica el orden que el usuario había elegido
    m_table->resizeColumnsToContents();
    for (int c = 0; c < m_table->columnCount(); ++c) // como Excel: anchos al contenido, sin columnas kilométricas
        m_table->setColumnWidth(c, qMin(m_table->columnWidth(c), 260));
    setCategory(selected); // conserva también una recién creada con "+" que aún no se guarda
    const QSet<int> composites = ProductRepository::compositeIds();
    m_componentChoices.clear();
    for (Product &p : products) {
        if (!p.active || composites.contains(p.id)) continue; // sin compuestos anidados
        p.image.clear();
        m_componentChoices.append(p);
    }
    auto *model = static_cast<QStandardItemModel *>(m_componentSearch->completer()->model());
    model->clear();
    for (const Product &p : std::as_const(m_componentChoices)) {
        auto *item = new QStandardItem(p.barcode.isEmpty() ? p.title : p.title + "  —  " + p.barcode);
        item->setData(p.id, Qt::UserRole);
        model->appendRow(item);
    }
}

const Product *ProductManagementWidget::componentChoice(int id) const {
    for (const Product &p : m_componentChoices)
        if (p.id == id) return &p;
    return nullptr;
}

void ProductManagementWidget::addComponentRow(int productId, double quantity) {
    const Product *c = componentChoice(productId);
    // shortcut: un componente que se desactivó ya no se muestra y al guardar sale del compuesto; avisar si llega a confundir.
    if (!c) return;
    if (productId == m_editingId)
        return void(QMessageBox::warning(this, QObject::tr("Producto compuesto"), QObject::tr("Un producto no puede formarse de sí mismo.")));
    const double step = c->soldByWeight ? 0.1 : 1; // a granel en kg
    for (int row = 0; row < m_componentTable->rowCount(); ++row) // ya está: se suma uno más
        if (m_componentTable->item(row, 0)->data(Qt::UserRole).toInt() == productId) {
            auto *qty = static_cast<QDoubleSpinBox *>(m_componentTable->cellWidget(row, 2));
            qty->setValue(qty->value() + step);
            return;
        }
    const int row = m_componentTable->rowCount();
    m_componentTable->insertRow(row);
    auto *name = new QTableWidgetItem(c->title);
    name->setData(Qt::UserRole, productId);
    name->setToolTip(c->barcode);
    m_componentTable->setItem(row, 0, name);
    const double unitPrice = c->soldByWeight ? c->price * 1000 : c->price;
    auto *price = new QTableWidgetItem(QString("$%1%2").arg(unitPrice, 0, 'f', 2).arg(c->soldByWeight ? QObject::tr(" /kg") : QString()));
    price->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_componentTable->setItem(row, 1, price);
    auto *qty = new QDoubleSpinBox();
    qty->setCursor(Qt::PointingHandCursor);
    qty->setAccessibleName(QObject::tr("Cantidad de %1").arg(c->title));
    qty->setDecimals(c->soldByWeight ? 3 : 0);
    qty->setRange(c->soldByWeight ? 0.001 : 1, 9999);
    qty->setSingleStep(step);
    qty->setSuffix(c->soldByWeight ? QObject::tr(" kg") : QObject::tr(" pzas"));
    qty->setValue(quantity > 0 ? (c->soldByWeight ? quantity / 1000 : quantity) : step); // la BD guarda gramos
    m_componentTable->setCellWidget(row, 2, qty);
    auto *subtotal = new QTableWidgetItem();
    subtotal->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_componentTable->setItem(row, 3, subtotal);
    auto *remove = new QPushButton(QStringLiteral("×"));
    remove->setToolTip(QObject::tr("Quitar %1").arg(c->title));
    remove->setAccessibleName(QObject::tr("Quitar %1").arg(c->title));
    m_componentTable->setCellWidget(row, 4, remove);
    connect(qty, &QDoubleSpinBox::valueChanged, this, &ProductManagementWidget::updateCompositePrice);
    connect(remove, &QPushButton::clicked, this, [this, remove] {
        for (int r = 0; r < m_componentTable->rowCount(); ++r)
            if (m_componentTable->cellWidget(r, 4) == remove) m_componentTable->removeRow(r);
        updateCompositePrice();
    });
    updateCompositePrice();
}

void ProductManagementWidget::addSearchedComponent() {
    const QString term = m_componentSearch->text().trimmed();
    if (term.isEmpty()) return;
    int found = -1, matches = 0;
    for (const Product &p : std::as_const(m_componentChoices)) {
        if (p.barcode == term) { found = p.id; matches = 1; break; } // escáner: código exacto
        if (p.title.contains(term, Qt::CaseInsensitive) || (p.barcode.contains(term) && term.size() >= 3)) {
            found = p.id;
            ++matches;
        }
    }
    if (matches != 1) return; // varios: la lista de sugerencias sigue abierta para elegir
    addComponentRow(found, 0);
    m_componentSearch->clear();
}

QVector<ProductComponent> ProductManagementWidget::formComponents() const {
    QVector<ProductComponent> result;
    if (!m_compositeSwitch->isChecked()) return result; // apagado: al guardar deja de ser compuesto
    for (int row = 0; row < m_componentTable->rowCount(); ++row) {
        const Product *c = componentChoice(m_componentTable->item(row, 0)->data(Qt::UserRole).toInt());
        auto *qty = static_cast<QDoubleSpinBox *>(m_componentTable->cellWidget(row, 2));
        if (c) result.append({c->id, c->soldByWeight ? qty->value() * 1000 : qty->value()});
    }
    return result;
}

void ProductManagementWidget::updateCompositePrice() {
    double sum = 0;
    for (const ProductComponent &c : formComponents()) {
        const double subtotal = componentChoice(c.productId)->price * c.quantity;
        sum += subtotal;
        for (int row = 0; row < m_componentTable->rowCount(); ++row)
            if (m_componentTable->item(row, 0)->data(Qt::UserRole).toInt() == c.productId)
                m_componentTable->item(row, 3)->setText(QString("$%1").arg(subtotal, 0, 'f', 2));
    }
    m_componentSumLabel->setText(QObject::tr("Suma de productos: $%1").arg(sum, 0, 'f', 2));
    m_compositePriceLabel->setText(QObject::tr("Precio de venta: $%1").arg(sum + m_extraSpin->value(), 0, 'f', 2));
    if (m_compositeSwitch->isChecked()) m_priceSpin->setValue(sum + m_extraSpin->value());
}

void ProductManagementWidget::setCategory(const QString &name) {
    if (!name.isEmpty() && m_categoryCombo->findData(name) < 0) m_categoryCombo->addItem(name, name);
    m_categoryCombo->setCurrentIndex(m_categoryCombo->findData(name));
}

void ProductManagementWidget::onNewCategory() {
    const QString name = QInputDialog::getText(this, QObject::tr("Nueva categoría"), QObject::tr("Nombre de la categoría:")).trimmed();
    if (name.isEmpty()) return;
    // Evita "Bebidas" y "bebidas" como dos categorías distintas.
    for (int i = 1; i < m_categoryCombo->count(); ++i)
        if (m_categoryCombo->itemData(i).toString().compare(name, Qt::CaseInsensitive) == 0) {
            m_categoryCombo->setCurrentIndex(i);
            return;
        }
    setCategory(name);
}

void ProductManagementWidget::ensureCustomField(const QString &name, int at) {
    if (m_customEdits.contains(name)) return;
    const QString type = m_customTypes.value(name, "texto");
    QWidget *edit = makeCustomEditor(type);
    edit->setAccessibleName(name);
    // Renglón: el control, su tipo (menú para cambiarlo) y × para borrar el campo.
    auto *row = new QWidget();
    auto *lay = new QHBoxLayout(row);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(6);
    lay->addWidget(edit, 1);
    auto *typeBtn = new QPushButton(typeLabel(type));
    typeBtn->setObjectName("customType");
    typeBtn->setToolTip(QObject::tr("Tipo de dato (cambiarlo convierte el valor en todos los productos) o renombrar el campo"));
    typeBtn->setAccessibleName(QObject::tr("Tipo de %1").arg(name));
    auto *menu = new QMenu(typeBtn);
    for (const QString &t : ProductCsv::CustomTypes)
        menu->addAction(typeLabel(t), this, [this, name, t] { changeCustomFieldType(name, t); });
    menu->addSeparator();
    auto *label = new EditableLabel(name, [this, name](const QString &to) { renameCustomField(name, to); });
    menu->addAction(QObject::tr("Renombrar campo"), label, &EditableLabel::startEditing);
    typeBtn->setMenu(menu);
    int widest = 0; // mismo ancho con cualquier tipo: así todos los campos personalizados quedan parejos
    for (const QString &t : ProductCsv::CustomTypes) {
        typeBtn->setText(typeLabel(t));
        widest = qMax(widest, typeBtn->sizeHint().width());
    }
    typeBtn->setText(typeLabel(type));
    typeBtn->setFixedWidth(widest);
    typeBtn->setCursor(Qt::PointingHandCursor);
    auto *removeBtn = new QPushButton(QStringLiteral("×"));
    removeBtn->setToolTip(QObject::tr("Eliminar el campo \"%1\"").arg(name));
    removeBtn->setAccessibleName(QObject::tr("Eliminar campo %1").arg(name));
    removeBtn->setCursor(Qt::PointingHandCursor);
    removeBtn->setFixedWidth(removeBtn->sizeHint().height()); // cuadrado
    connect(removeBtn, &QPushButton::clicked, this, [this, name] { removeCustomField(name); });
    lay->addWidget(typeBtn);
    lay->addWidget(removeBtn);
    if (at >= 0) m_customForm->insertRow(at, label, row);
    else m_customForm->addRow(label, row);
    m_customEdits.insert(name, edit);
    m_customRows.insert(name, row);
}

void ProductManagementWidget::renameCustomField(const QString &name, const QString &to) {
    if (to.isEmpty() || to == name || !m_customEdits.contains(name)) return;
    // Ni uno de los campos fijos ni otro personalizado: sus valores se mezclarían.
    bool taken = ProductCsv::FieldNames.contains(to, Qt::CaseInsensitive);
    for (const QString &other : m_customEdits.keys())
        taken = taken || (other != name && other.compare(to, Qt::CaseInsensitive) == 0);
    if (taken) return void(QMessageBox::warning(this, QObject::tr("Renombrar campo"), QObject::tr("Ya existe un campo llamado \"%1\".").arg(to)));
    if (!ProductRepository::renameCustomField(name, to))
        return void(QMessageBox::critical(this, QObject::tr("Renombrar campo"), QObject::tr("No se pudo renombrar; no se cambió ningún producto.")));

    // El renglón se rehace en el mismo lugar (sus botones llevan el nombre), conservando lo capturado.
    const QString value = customValue(m_customEdits.take(name));
    int at = -1;
    QFormLayout::ItemRole role;
    m_customForm->getWidgetPosition(m_customRows.value(name), &at, &role);
    m_customForm->removeRow(m_customRows.take(name));
    if (m_customTypes.contains(name)) m_customTypes[to] = m_customTypes.take(name);
    ensureCustomField(to, at);
    setCustomValue(m_customEdits[to], value);
}

void ProductManagementWidget::changeCustomFieldType(const QString &name, const QString &type) {
    const QString from = m_customTypes.value(name, "texto");
    if (type == from) return;
    // Convierte lo guardado; lo que no cabe en el tipo nuevo se borra, pero solo tras confirmarlo.
    QHash<int, QString> values;
    QStringList lost;
    for (const Product &p : ProductRepository::all(false)) {
        if (!p.custom.contains(name)) continue;
        const QString old = p.custom.value(name).toString();
        QString error;
        const QString converted = ProductCsv::normalizeCustom(type, old, &error);
        if (!error.isEmpty()) {
            values[p.id] = QString();
            lost << QString("• %1: %2").arg(p.title, old);
        } else if (converted != old) {
            values[p.id] = converted;
        }
    }
    if (!lost.isEmpty()
        && QMessageBox::question(this, QObject::tr("Cambiar tipo"),
               QObject::tr("%1 producto(s) tienen en \"%2\" valores que no son %3 y se borrarán:\n\n%4%5\n\n¿Cambiar el tipo de todos modos?")
                   .arg(lost.size()).arg(name, typeLabel(type).toLower(), lost.mid(0, 10).join('\n'), lost.size() > 10 ? "\n…" : ""))
               != QMessageBox::Yes)
        return;
    if (!ProductRepository::changeCustomFieldType(name, type, values))
        return void(QMessageBox::critical(this, QObject::tr("Cambiar tipo"), QObject::tr("No se pudo cambiar el tipo; no se cambió ningún producto.")));
    m_customTypes[name] = type;

    // El control nuevo conserva lo que hay en el formulario, convertido (si no cabe, queda vacío).
    QWidget *old = m_customEdits.value(name);
    QString error;
    const QString current = ProductCsv::normalizeCustom(type, customValue(old), &error);
    QWidget *edit = makeCustomEditor(type);
    edit->setAccessibleName(name);
    setCustomValue(edit, error.isEmpty() ? current : QString());
    auto *lay = static_cast<QHBoxLayout *>(m_customRows[name]->layout());
    lay->replaceWidget(old, edit);
    lay->setStretchFactor(edit, 1);
    old->deleteLater();
    m_customEdits[name] = edit;
    m_customRows[name]->findChild<QPushButton *>("customType")->setText(typeLabel(type));
}

void ProductManagementWidget::onAddCustomField() {
    const QString name = QInputDialog::getText(this, QObject::tr("Campo personalizado"),
                                               QObject::tr("Nombre del campo (ej. Marca, Proveedor).\nSe guarda al guardar el producto:")).trimmed();
    if (name.isEmpty()) return;
    if (ProductCsv::FieldNames.contains(name, Qt::CaseInsensitive)) {
        QMessageBox::warning(this, QObject::tr("Campo existente"), QObject::tr("Ese campo ya existe en todos los productos."));
        return;
    }
    if (m_customEdits.contains(name)) return m_customEdits[name]->setFocus(); // ya existe: conserva su tipo
    QStringList labels;
    for (const QString &t : ProductCsv::CustomTypes) labels << typeLabel(t);
    bool ok = false;
    const QString label = QInputDialog::getItem(this, QObject::tr("Campo personalizado"), QObject::tr("Tipo de dato de \"%1\":").arg(name), labels, 0, false, &ok);
    if (!ok) return;
    const QString type = ProductCsv::CustomTypes[labels.indexOf(label)];
    if (!ProductRepository::setCustomFieldType(name, type))
        return void(QMessageBox::critical(this, QObject::tr("Campo personalizado"), QObject::tr("No se pudo guardar el campo.")));
    m_customTypes[name] = type;
    ensureCustomField(name);
    m_customEdits[name]->setFocus();
}

void ProductManagementWidget::removeCustomField(const QString &name) {
    if (!Theme::confirmDelete(this, QObject::tr("Eliminar campo"),
                              QObject::tr("¿Eliminar el campo \"%1\" y su valor en TODOS los productos? No se puede deshacer.").arg(name)))
        return;
    if (!ProductRepository::removeCustomField(name))
        return void(QMessageBox::critical(this, QObject::tr("Eliminar campo"), QObject::tr("No se pudo eliminar; no se cambió ningún producto.")));
    m_customEdits.remove(name);
    m_customForm->removeRow(m_customRows.take(name)); // borra la etiqueta y el renglón (control, tipo y ×)
    m_customTypes.remove(name);
}

void ProductManagementWidget::onExport() {
    if (!Authorization::request(this, Perm::ProductosCsv, QObject::tr("Exportar productos"))) return;
    const QString path = QFileDialog::getSaveFileName(this, QObject::tr("Exportar productos"), "productos.csv", QObject::tr("CSV (*.csv)"));
    if (path.isEmpty()) return;
    const QStringList custom = m_customEdits.keys();
    const auto products = ProductRepository::all(false);
    QVector<QStringList> rows{ProductCsv::FieldNames + custom};
    for (const Product &p : products) {
        QStringList row = ProductCsv::fields(p);
        for (const QString &name : custom) row << p.custom.value(name).toString();
        rows << row;
    }
    QFile f(path);
    // El BOM hace que Excel lea los acentos como UTF-8.
    if (!f.open(QIODevice::WriteOnly) || f.write("\xEF\xBB\xBF" + ProductCsv::toCsv(rows).toUtf8()) < 0) {
        QMessageBox::critical(this, QObject::tr("Error"), QObject::tr("No se pudo guardar el archivo."));
        return;
    }
    QMessageBox::information(this, QObject::tr("Exportado"), QObject::tr("Se exportaron %1 productos.").arg(products.size()));
}

void ProductManagementWidget::onImport() {
    if (!Authorization::request(this, Perm::ProductosCsv, QObject::tr("Importar productos"))) return;
    const QString path = QFileDialog::getOpenFileName(this, QObject::tr("Importar productos"), QString(), QObject::tr("CSV (*.csv *.txt)"));
    if (path.isEmpty()) return;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, QObject::tr("Error"), QObject::tr("No se pudo abrir el archivo."));
        return;
    }
    QVector<QStringList> rows = ProductCsv::parse(ProductCsv::decode(f.readAll()));
    if (rows.size() < 2) {
        QMessageBox::information(this, QObject::tr("Archivo vacío"), QObject::tr("El archivo no tiene productos debajo de la cabecera."));
        return;
    }
    const QStringList headers = rows.takeFirst();

    // Vista previa del archivo; encima de cada columna, un combo con el campo al que va (las ignoradas se ven opacas).
    QDialog dlg(this);
    dlg.setWindowTitle(QObject::tr("Importar productos"));
    auto *lay = new QVBoxLayout(&dlg);
    // Todos los productos, con barra vertical para recorrerlos.
    // shortcut: tope de 5000 filas en la vista previa (la importación sí lleva todas); si hacen falta más, usar un modelo propio en vez de QTableWidget.
    const int previewRows = qMin<int>(rows.size(), 5000);
    auto *intro = new QLabel(QObject::tr("Elige arriba de cada columna a qué campo va. Si el código de barras ya existe, el producto se actualiza; si no, se crea.\n"
                                         "Las columnas nuevas se agregan como campos personalizados. El precio de productos por peso es por kg.\n"
                                         "Vista previa: %1 de %2 filas.").arg(previewRows).arg(rows.size()));
    intro->setWordWrap(true);
    lay->addWidget(intro);

    auto *table = new QTableWidget(previewRows, headers.size());
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionMode(QAbstractItemView::NoSelection);
    QStringList rowLabels; // número de fila como en Excel (la 1 es la cabecera)
    for (int r = 0; r < previewRows; ++r) rowLabels << QString::number(r + 2);
    table->setVerticalHeaderLabels(rowLabels);
    for (int r = 0; r < previewRows; ++r)
        for (int c = 0; c < headers.size(); ++c) table->setItem(r, c, new QTableWidgetItem(rows[r].value(c)));
    QHeaderView *hh = table->horizontalHeader();
    hh->setDefaultAlignment(Qt::AlignHCenter | Qt::AlignBottom); // el nombre de la columna, debajo del combo
    hh->setSectionResizeMode(QHeaderView::Interactive);

    const QStringList custom = m_customEdits.keys();
    QVector<QComboBox *> combos;
    QMap<QString, QString> newTypes; // columnas nuevas -> tipo elegido en su combo (de inicio, el adivinado)
    const int TypeRole = Qt::UserRole + 1; // en los "Nuevo campo (…)": el tipo de esa opción
    QStringList headerLabels;
    for (int c = 0; c < headers.size(); ++c) {
        const QString h = headers[c].trimmed();
        headerLabels << (h.isEmpty() ? QObject::tr("Columna %1").arg(c + 1) : h);
        auto *cb = new QComboBox(hh->viewport());
        cb->setCursor(Qt::PointingHandCursor);
        cb->setAccessibleName(QObject::tr("Campo para la columna %1").arg(headerLabels.last()));
        cb->addItem(QObject::tr("(Ignorar)"));
        for (int i = 0; i < ProductCsv::FieldNames.size(); ++i) cb->addItem(QObject::tr(ProductCsv::FieldNames[i].toUtf8()), i);
        for (const QString &name : custom)
            cb->addItem(QObject::tr("%1 (%2)").arg(name, typeLabel(m_customTypes.value(name, "texto"))), name);
        for (int i = 1; i < cb->count(); ++i) {
            const QVariant d = cb->itemData(i);
            const QString name = d.typeId() == QMetaType::QString ? d.toString() : ProductCsv::FieldNames[d.toInt()];
            if (name.compare(h, Qt::CaseInsensitive) == 0) cb->setCurrentIndex(i);
        }
        // Columna que no es de ningún campo: se importa como campo personalizado nuevo (se puede cambiar a Ignorar).
        // Una opción por tipo; queda elegido el que se adivina de sus valores (todos números, todas fechas o todos sí/no).
        if (cb->currentIndex() == 0 && !h.isEmpty()) {
            QStringList column;
            for (const QStringList &row : std::as_const(rows)) column << row.value(c);
            const QString guessed = ProductCsv::guessType(column);
            for (const QString &type : ProductCsv::CustomTypes) {
                cb->addItem(QObject::tr("Nuevo campo (%1)").arg(typeLabel(type)), h); // el nombre ya está en la cabecera
                cb->setItemData(cb->count() - 1, type, TypeRole);
                if (type == guessed) cb->setCurrentIndex(cb->count() - 1);
            }
        }
        cb->view()->setMinimumWidth(cb->view()->sizeHintForColumn(0) + 24); // la lista abierta muestra todo aunque la columna sea angosta
        cb->setToolTip(cb->currentText());
        auto dim = [this, table, cb, c, previewRows, TypeRole] { // ignorada = opaca; valor que no es del tipo = rojo
            const QColor fg = table->palette().color(cb->currentIndex() == 0 ? QPalette::PlaceholderText : QPalette::Text);
            const QVariant d = cb->currentData();
            const QString type = cb->currentData(TypeRole).isValid() ? cb->currentData(TypeRole).toString()
                                 : d.typeId() == QMetaType::QString ? m_customTypes.value(d.toString(), "texto") : QString("texto");
            int bad = 0;
            for (int r = 0; r < previewRows; ++r) {
                QTableWidgetItem *item = table->item(r, c);
                QString error;
                ProductCsv::normalizeCustom(type, item->text(), &error);
                item->setForeground(error.isEmpty() ? fg : Theme::color("danger"));
                item->setToolTip(error.isEmpty() ? QString() : QObject::tr("Este valor se dejará vacío: %1").arg(error));
                bad += !error.isEmpty();
            }
            cb->setToolTip(bad ? QObject::tr("%1\n%2 valores no son de este tipo (en rojo): el producto se importa con ese campo vacío").arg(cb->currentText()).arg(bad)
                               : cb->currentText());
        };
        connect(cb, &QComboBox::currentIndexChanged, &dlg, dim);
        dim();
        combos << cb;
    }
    table->setHorizontalHeaderLabels(headerLabels);
    const int comboH = combos.isEmpty() ? 0 : combos.first()->sizeHint().height();
    hh->setMinimumHeight(comboH + hh->fontMetrics().height() + 16);
    table->resizeColumnsToContents();
    for (int c = 0; c < combos.size(); ++c) // ancho mínimo: que quepa el combo
        table->setColumnWidth(c, qMax(qMin(combos[c]->sizeHint().width() + 8, 260), qMin(table->columnWidth(c), 320)));
    auto placeCombos = [hh, combos, comboH] { // siguen a su columna al desplazar o cambiar el ancho
        for (int c = 0; c < combos.size(); ++c)
            combos[c]->setGeometry(hh->sectionViewportPosition(c) + 3, 4, hh->sectionSize(c) - 6, comboH);
    };
    connect(hh, &QHeaderView::sectionResized, &dlg, placeCombos);
    connect(hh, &QHeaderView::geometriesChanged, &dlg, placeCombos);
    connect(table->horizontalScrollBar(), &QScrollBar::valueChanged, &dlg, placeCombos);
    placeCombos();
    lay->addWidget(table, 1);
    dlg.resize(qMin(1000, window()->width() - 40), qMin(560, window()->height() - 40));
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(QObject::tr("Importar"));
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(buttons);
    if (dlg.exec() != QDialog::Accepted) return;

    QVector<QVariant> targets;
    int barcodeCol = -1;
    bool hasTitle = false;
    for (int c = 0; c < combos.size(); ++c) {
        const QVariant t = combos[c]->currentData();
        targets << t;
        if (const QVariant type = combos[c]->currentData(TypeRole); type.isValid()) newTypes[t.toString()] = type.toString();
        if (t.typeId() == QMetaType::Int && t.toInt() == ProductCsv::Barcode) barcodeCol = c;
        if (t.typeId() == QMetaType::Int && t.toInt() == ProductCsv::Title) hasTitle = true;
    }
    if (barcodeCol < 0 && !hasTitle) {
        QMessageBox::warning(this, QObject::tr("Faltan columnas"), QObject::tr("Asigna al menos la columna de Título o la de Código de barras."));
        return;
    }

    for (const QVariant &t : std::as_const(targets)) // los campos nuevos quedan con el tipo elegido
        if (t.typeId() == QMetaType::QString && !m_customTypes.contains(t.toString()) && newTypes.contains(t.toString())
            && ProductRepository::setCustomFieldType(t.toString(), newTypes[t.toString()]))
            m_customTypes[t.toString()] = newTypes[t.toString()];

    DatabaseManager::instance().begin(); // miles de filas sin transacción tardan minutos en SQLite
    QSqlDatabase &db = DatabaseManager::instance().db();
    int created = 0, updated = 0;
    QStringList errors, emptied; // emptied: valores que no eran del tipo de su campo y se dejaron vacíos
    for (int r = 0; r < rows.size(); ++r) {
        if (rows[r].join(QString()).trimmed().isEmpty()) continue;
        const QString barcode = barcodeCol >= 0 ? rows[r].value(barcodeCol).trimmed() : QString();
        const auto existing = barcode.isEmpty() ? std::optional<Product>() : ProductRepository::findByBarcode(barcode);
        Product p = existing.value_or(Product());
        QStringList warnings;
        QString err = ProductCsv::applyRow(p, rows[r], targets, m_customTypes, &warnings);
        // En PostgreSQL una fila fallida aborta toda la transacción: cada fila en su savepoint.
        QSqlQuery(db).exec("SAVEPOINT fila");
        if (err.isEmpty() && !(existing ? ProductRepository::update(p) : ProductRepository::create(p))) {
            err = QObject::tr("no se pudo guardar (¿código de barras repetido?)");
            QSqlQuery(db).exec("ROLLBACK TO SAVEPOINT fila");
        }
        QSqlQuery(db).exec("RELEASE SAVEPOINT fila");
        if (!err.isEmpty()) errors << QObject::tr("Fila %1: %2").arg(r + 2).arg(err);
        else {
            existing ? ++updated : ++created;
            for (const QString &w : std::as_const(warnings)) emptied << QObject::tr("Fila %1: %2").arg(r + 2).arg(w);
        }
    }
    DatabaseManager::instance().commit();
    refreshTable();
    onNew();

    QString msg = QObject::tr("Creados: %1\nActualizados: %2").arg(created).arg(updated);
    if (!errors.isEmpty())
        msg += QObject::tr("\n\nSe omitieron %1 filas:\n%2%3").arg(errors.size())
                   .arg(errors.mid(0, 15).join('\n'), errors.size() > 15 ? "\n…" : "");
    if (!emptied.isEmpty())
        msg += QObject::tr("\n\nSe importaron, pero %1 valores no eran del tipo de su campo y se dejaron vacíos "
                           "(si el producto ya existía, conserva el que tenía):\n%2%3").arg(emptied.size())
                   .arg(emptied.mid(0, 15).join('\n'), emptied.size() > 15 ? "\n…" : "");
    QMessageBox::information(this, QObject::tr("Importación terminada"), msg);
}

void ProductManagementWidget::onManageCategories() {
    if (!Authorization::request(this, Perm::Productos, QObject::tr("Administrar las categorías"))) return;
    QDialog dlg(this);
    dlg.setWindowTitle(QObject::tr("Categorías"));
    auto *lay = new QVBoxLayout(&dlg);
    auto *list = new QListWidget();
    auto fill = [list] { list->clear(); list->addItems(ProductRepository::categories()); };
    fill();
    lay->addWidget(list);
    auto *row = new QHBoxLayout();
    auto *renameBtn = new QPushButton(QObject::tr("Renombrar"));
    renameBtn->setCursor(Qt::PointingHandCursor);
    auto *deleteBtn = new QPushButton(Theme::icon("trash"), QObject::tr("Borrar"));
    deleteBtn->setCursor(Qt::PointingHandCursor);
    auto *closeBtn = new QPushButton(QObject::tr("Cerrar"));
    closeBtn->setCursor(Qt::PointingHandCursor);
    row->addWidget(renameBtn);
    Theme::makeDelete(deleteBtn, &dlg);
    row->addWidget(deleteBtn);
    row->addStretch();
    row->addWidget(closeBtn);
    lay->addLayout(row);
    connect(closeBtn, &QPushButton::clicked, &dlg, &QDialog::accept);

    connect(renameBtn, &QPushButton::clicked, &dlg, [&] {
        if (!list->currentItem()) return;
        const QString old = list->currentItem()->text();
        QString name = QInputDialog::getText(&dlg, QObject::tr("Renombrar categoría"), QObject::tr("Nuevo nombre:"), QLineEdit::Normal, old).trimmed();
        if (name.isEmpty() || name == old) return;
        for (const QString &c : ProductRepository::categories()) // nombre de otra existente: se unen en esa
            if (c != old && c.compare(name, Qt::CaseInsensitive) == 0) name = c;
        if (!ProductRepository::renameCategory(old, name)) {
            QMessageBox::critical(&dlg, QObject::tr("Error"), QObject::tr("No se pudo renombrar la categoría."));
            return;
        }
        if (m_categoryCombo->currentData().toString() == old) setCategory(name);
        fill();
    });

    connect(deleteBtn, &QPushButton::clicked, &dlg, [&] {
        if (!list->currentItem()) return;
        const QString old = list->currentItem()->text();
        if (!Theme::confirmDelete(&dlg, QObject::tr("Borrar categoría"),
                                  QObject::tr("¿Borrar \"%1\"? Sus productos quedan sin categoría.").arg(old)))
            return;
        if (!ProductRepository::renameCategory(old, QString())) {
            QMessageBox::critical(&dlg, QObject::tr("Error"), QObject::tr("No se pudo borrar la categoría."));
            return;
        }
        if (m_categoryCombo->currentData().toString() == old) setCategory(QString());
        fill();
    });

    dlg.exec();
    refreshTable();
}
