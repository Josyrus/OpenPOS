#include "include/Theme.h"
#include "include/Motion.h"
#include "include/ToggleSwitch.h"
#include "include/Authorization.h"
#include "../services/include/SessionManager.h"
#include "include/ProductManagementWidget.h"
#include "include/LabelDialog.h"
#include "include/StockDialog.h"
#include "include/ExpiryDialog.h"
#include "../database/include/SupplierRepository.h"
#include "../models/StoredText.h"
#include <QFile>
#include "../database/include/StoreConfigRepository.h"
#include "../database/include/ProductRepository.h"
#include "../services/include/ProductCsv.h"
#include "../services/include/SoftRestaurant.h"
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
#include <QToolButton>
#include <QSettings>
#include <QTableWidget>
#include <QTabWidget>
#include <QHash>
#include <QSet>
#include <optional>
#include <QHeaderView>
#include <QLabel>
#include <QFileDialog>
#include <QMessageBox>
#include <QPixmap>
#include <QBuffer>
#include <utility>
#include <QSignalBlocker>
#include <QShortcut>
#include <algorithm>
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
#include <QTranslator>
#include <QDateEdit>
#include <QDate>
#include <QMenu>
#include <QRegularExpressionValidator>
#include <QScrollBar>
#include <qnamespace.h>

namespace {
constexpr int DefaultExpiryDays = 7; // con cuánta anticipación avisar que caduca, mientras no se cambie
// Los nombres que puede llevar la columna de un campo fijo en un CSV: en español y como los exporta cada idioma.
const QStringList &columnNames(int field) {
    static const QVector<QStringList> names = [] {
        QVector<QStringList> all;
        for (const QString &name : ProductCsv::FieldNames) all << QStringList{name};
        for (const char *language : {"en", "fr", "pt", "zh_CN"})
            if (QTranslator t; t.load(QString(":/i18n/openpos_") + language))
                for (int i = 0; i < all.size(); ++i) all[i] << t.translate("QObject", ProductCsv::FieldKeys[i]);
        return all;
    }();
    return names[field];
}

bool isFixedColumn(const QString &name) {
    for (int i = 0; i < ProductCsv::FieldNames.size(); ++i)
        if (columnNames(i).contains(name, Qt::CaseInsensitive)) return true;
    return false;
}

// Lo guardado siempre es "Sí" o "No"; en pantalla y en el CSV va en el idioma elegido.
QString yesNoText(const QString &saved) {
    if (saved == QStringLiteral("Litros")) return QObject::tr("products_liters"); // "Por peso" de lo que va por volumen
    return saved == QStringLiteral("Sí") ? QObject::tr("common_yes") : saved == QStringLiteral("No") ? QObject::tr("common_no") : saved;
}

QString typeLabel(const QString &type) {
    if (type == "numero") return QObject::tr("products_number");
    if (type == "fecha") return QObject::tr("common_date");
    if (type == "sino") return QObject::tr("products_yes_no");
    return QObject::tr("products_text");
}

// Control de un campo personalizado según su tipo. Todos aceptan "vacío".
QWidget *makeCustomEditor(const QString &type) {
    if (type == "numero") {
        auto *e = new QLineEdit();
        e->setValidator(new QRegularExpressionValidator(QRegularExpression("^-?\\d*([.,]\\d*)?$"), e));
        e->setPlaceholderText(QObject::tr("products_number"));
        return e;
    }
    if (type == "fecha") {
        auto *d = new QDateEdit();
        d->setCalendarPopup(true);
        d->setCursor(Qt::PointingHandCursor);
        d->setDisplayFormat("dd/MM/yyyy");
        d->setMinimumDate(QDate(1900, 1, 1));
        d->setSpecialValueText(QObject::tr("products_no_date")); // la fecha mínima se muestra así y se guarda vacía
        d->setDate(d->minimumDate());
        return d;
    }
    if (type == "sino") {
        auto *c = new QComboBox();
        c->addItem(QObject::tr("products_no_value"), QString());
        c->addItem(QObject::tr("common_yes"), QStringLiteral("Sí"));
        c->addItem(QObject::tr("common_no"), QStringLiteral("No"));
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
        setWordWrap(true); // un nombre largo baja de renglón en vez de ensanchar el panel
        setMaximumWidth(180);
        setToolTip(name + "\n" + QObject::tr("products_double_click_rename_field")); // una palabra sin espacios más ancha que esto se corta
        setCursor(Qt::IBeamCursor);
    }
    void startEditing() {
        if (m_editor) return;
        m_editor = new QLineEdit(m_name, this);
        m_editor->setAccessibleName(QObject::tr("products_new_name_value").arg(m_name));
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
        if (watched == m_editor && event->type() == QEvent::ShortcutOverride && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
            event->accept(); // aquí Esc cancela el nombre, no cierra el formulario
            return true;
        }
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

// Para buscar: sin mayúsculas ni acentos, "cafe" encuentra "Café".
QString plain(const QString &text) {
    static const QRegularExpression marks("\\p{Mn}");
    return text.normalized(QString::NormalizationForm_D).remove(marks).toLower().simplified();
}

// Textos de la columna "Por peso" que el programa no entiende ("Tipo A"): quien importa dice qué es cada uno y las celdas
// quedan en Sí, No o Litros. Lo elegido se recuerda en esta computadora y sale ya puesto la próxima vez. false = canceló.
bool askSaleTypes(QWidget *parent, QVector<QStringList> &rows, const QVector<QVariant> &targets) {
    QVector<int> columns;
    for (int c = 0; c < targets.size(); ++c)
        if (targets[c].typeId() == QMetaType::Int && targets[c].toInt() == ProductCsv::SoldByWeight) columns << c;
    QMap<QString, QString> unknown; // plain(texto) -> como viene en el archivo
    for (const QStringList &row : std::as_const(rows))
        for (int c : std::as_const(columns)) {
            const QString v = ProductCsv::clean(row.value(c));
            QString error;
            if (!ProductCsv::saleByWeight(v)) ProductCsv::normalizeCustom("sino", v, &error);
            if (!error.isEmpty()) unknown.insert(plain(v), v);
        }
    // Con tantos textos distintos, la columna no es de tipo de venta: cada fila sale con su error.
    if (unknown.isEmpty() || unknown.size() > 15) return true;

    QVariantMap saved = QSettings().value("import/saleTypes").toMap(); // plain(texto) -> SaleUnit (antes, true = por peso)
    QDialog dlg(parent);
    dlg.setWindowTitle(QObject::tr("products_weight"));
    auto *form = new QFormLayout(&dlg);
    auto *intro = new QLabel(QObject::tr("products_import_sale_types"));
    intro->setWordWrap(true);
    form->addRow(intro);
    QMap<QString, QComboBox *> combos;
    for (auto it = unknown.cbegin(); it != unknown.cend(); ++it) {
        auto *cb = new QComboBox();
        cb->setPlaceholderText(QObject::tr("products_import_choose"));
        cb->addItem(QObject::tr("products_weight"), int(ByWeight));
        cb->addItem(QObject::tr("products_volume"), int(ByVolume));
        cb->addItem(QObject::tr("products_by_piece"), int(ByPiece));
        cb->setCurrentIndex(saved.contains(it.key()) ? cb->findData(saved[it.key()].toInt()) : -1);
        cb->setAccessibleName(it.value());
        auto *label = new QLabel(it.value());
        label->setTextFormat(Qt::PlainText); // viene del archivo
        form->addRow(label, cb);
        combos.insert(it.key(), cb);
    }
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(QObject::tr("products_import"));
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(buttons);
    if (dlg.exec() != QDialog::Accepted) return false;

    for (auto it = combos.cbegin(); it != combos.cend(); ++it)
        if (it.value()->currentIndex() >= 0) saved[it.key()] = it.value()->currentData().toInt();
    QSettings().setValue("import/saleTypes", saved);
    for (QStringList &row : rows)
        for (int c : std::as_const(columns)) {
            const QComboBox *cb = combos.value(plain(ProductCsv::clean(row.value(c))));
            if (cb && cb->currentIndex() >= 0)
                row[c] = cb->currentData().toInt() == ByVolume ? QStringLiteral("Litros") : cb->currentData().toInt() == ByWeight ? QStringLiteral("Sí") : QStringLiteral("No");
        }
    return true;
}

// Lo que la importación le haría a un producto. Sin before = se crea.
struct ImportChange {
    std::optional<Product> before;
    Product after;
};

QString priceText(const Product &p) {
    return QString("$%1%2").arg(p.soldByWeight ? p.price * 1000 : p.price, 0, 'f', 2).arg(perUnitSuffix(p.soldByWeight));
}

QString costText(const Product &p) { // vacío = sin capturar
    const QString cost = ProductCsv::fields(p)[ProductCsv::Cost];
    return cost.isEmpty() ? cost : "$" + cost + perUnitSuffix(p.soldByWeight);
}

QString saleTypeText(const Product &p) { return p.soldByWeight == ByVolume ? QObject::tr("products_volume") : p.soldByWeight ? QObject::tr("products_weight") : QObject::tr("products_by_piece"); }

// "$8.00 → $9.50", o vacío si no cambia.
QString changeText(const QString &before, const QString &after) {
    if (before == after) return QString();
    return (before.isEmpty() ? QStringLiteral("—") : before) + " → " + (after.isEmpty() ? QStringLiteral("—") : after);
}

// Resumen antes de guardar la importación. true = importar.
bool confirmImport(QWidget *parent, const QVector<ImportChange> &changes, const QVector<Product> &missing, const QStringList &errors, int repeated) {
    // En ese orden: cambia el precio, solo cambia otro dato de los que se muestran, y lo demás.
    QVector<QStringList> priced, other, same, created, absent, failed;
    int costOrWholesale = 0;
    for (const ImportChange &change : changes) {
        const Product &p = change.after;
        if (!change.before) {
            created << QStringList{p.barcode, p.title, priceText(p), costText(p), ProductCsv::fields(p)[ProductCsv::Wholesale],
                                   p.category, saleTypeText(p)};
            continue;
        }
        const Product &old = *change.before;
        const bool changed = priceText(old) != priceText(p);
        QString percent;
        if (changed && old.price > 0 && old.soldByWeight == p.soldByWeight) {
            const double d = (p.price / old.price - 1) * 100;
            percent = (d > 0 ? "+" : "") + QString::number(d, 'f', 1) + " %";
        }
        const QString cost = changeText(costText(old), costText(p));
        const QString wholesale = changeText(ProductCsv::fields(old)[ProductCsv::Wholesale], ProductCsv::fields(p)[ProductCsv::Wholesale]);
        const QString category = changeText(old.category, p.category), saleType = changeText(saleTypeText(old), saleTypeText(p));
        costOrWholesale += !cost.isEmpty() || !wholesale.isEmpty();
        const bool alsoChanged = !(cost + wholesale + category + saleType).isEmpty() || p.title != old.title;
        (changed ? priced : alsoChanged ? other : same) << QStringList{p.barcode, old.title, p.title == old.title ? QString() : p.title, priceText(old),
                                                 changed ? priceText(p) : QString(), percent, cost, wholesale, category, saleType};
    }
    for (const Product &p : missing) absent << QStringList{p.barcode, p.title, priceText(p)};
    for (const QString &e : errors) failed << QStringList{e};

    QDialog dlg(parent);
    dlg.setWindowTitle(QObject::tr("products_import_summary"));
    auto *lay = new QVBoxLayout(&dlg);
    QString text = QObject::tr("products_import_summary_brief").arg(priced.size()).arg(costOrWholesale);
    if (repeated > 0) text += "\n" + QObject::tr("products_import_summary_repeated").arg(repeated);
    auto *intro = new QLabel(text);
    intro->setWordWrap(true);
    lay->addWidget(intro);
    auto *tabs = new QTabWidget();
    auto addTab = [tabs](const QString &title, const QStringList &headers, const QVector<QStringList> &rows) {
        auto *table = new QTableWidget(rows.size(), headers.size());
        table->setHorizontalHeaderLabels(headers);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->verticalHeader()->hide();
        for (int r = 0; r < rows.size(); ++r)
            for (int c = 0; c < headers.size(); ++c) {
                auto *item = new QTableWidgetItem(rows[r][c]);
                if (!rows[r][c].isEmpty()) // los nombres largos se cortan
                    item->setToolTip("<p>" + rows[r][c].toHtmlEscaped() + "</p>");
                table->setItem(r, c, item);
            }
        table->resizeColumnsToContents();
        for (int c = 0; c < headers.size(); ++c) table->setColumnWidth(c, qMin(table->columnWidth(c), headers.size() == 1 ? 900 : 300));
        tabs->addTab(table, title.arg(rows.size()));
    };
    const QString code = QObject::tr("common_barcode"), name = QObject::tr("products_title"), price = QObject::tr("common_price"),
                  cost = QObject::tr("products_cost"), wholesale = QObject::tr("products_wholesale_price"),
                  category = QObject::tr("common_category"), saleType = QObject::tr("products_sale_type");
    addTab(QObject::tr("products_import_tab_updated"), {code, name, QObject::tr("products_new_title"), QObject::tr("products_previous_price"),
                                           QObject::tr("products_new_price"), QObject::tr("products_price_change"), cost, wholesale, category, saleType}, priced + other + same);
    addTab(QObject::tr("products_import_tab_new"), {code, name, price, cost, wholesale, category, saleType}, created);
    if (!absent.isEmpty()) addTab(QObject::tr("products_import_tab_missing"), {code, name, price}, absent);
    if (!failed.isEmpty()) addTab(QObject::tr("products_import_tab_errors"), {QObject::tr("common_error")}, failed);
    if (priced.isEmpty() && other.isEmpty() && same.isEmpty()) tabs->setCurrentIndex(1);
    lay->addWidget(tabs, 1);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(QObject::tr("products_import"));
    buttons->button(QDialogButtonBox::Ok)->setEnabled(!changes.isEmpty());
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(buttons);
    dlg.resize(qMin(1000, parent->window()->width() - 40), qMin(560, parent->window()->height() - 40));
    return dlg.exec() == QDialog::Accepted;
}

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

// Desplazable solo a lo alto: a lo ancho pide lo que el formulario necesita, para que sus campos no se angosten.
class VerticalScrollArea : public QScrollArea {
public:
    QSize minimumSizeHint() const override {
        return {widget()->minimumSizeHint().width() + verticalScrollBar()->sizeHint().width(), QScrollArea::minimumSizeHint().height()};
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override {
        if (watched == widget() && event->type() == QEvent::LayoutRequest) updateGeometry(); // QScrollArea no avisa que su contenido pide otro ancho
        return QScrollArea::eventFilter(watched, event);
    }
};

// Panel de ancho fijo que crece si su contenido ya no cabe (campo nuevo, otro diseño). Si no, el formulario se recorrería
// de lado al pasar de un campo a otro, sin barra para regresarlo, y escondería los botones de la derecha.
class FormPanel : public QWidget {
protected:
    bool event(QEvent *event) override {
        const bool handled = QWidget::event(event);
        if (event->type() == QEvent::LayoutRequest && minimumSizeHint().width() > width()) setFixedWidth(minimumSizeHint().width());
        return handled;
    }
};
} // namespace

ProductManagementWidget::ProductManagementWidget(QWidget *parent) : QWidget(parent) {
    auto *pageLayout = new QVBoxLayout(this); // botones a todo lo ancho; abajo, la tabla y el formulario
    auto *mainLayout = new QHBoxLayout();

    // --- Formulario (derecha, solo al crear o editar: así la tabla no se mueve bajo el cursor) ---
    m_formPanel = new FormPanel();
    auto *panelLayout = new QVBoxLayout(m_formPanel);
    panelLayout->setContentsMargins(0, 0, 0, 0);
    auto *formWidget = new QWidget();
    auto *formLayout = new QVBoxLayout(formWidget);
    m_modeLabel = new QLabel();
    m_modeLabel->setObjectName("panelTitle");
    m_modeLabel->setWordWrap(true); // un nombre largo no ensancha el panel...
    m_modeLabel->setMinimumWidth(1); // ...ni una sola palabra larga (sin espacios no hay dónde partirla): completo está en su campo
    panelLayout->addWidget(m_modeLabel);
    auto *form = new QFormLayout();
    form->setHorizontalSpacing(14);
    form->setVerticalSpacing(10);
    // Lo que pocos productos usan, plegado.
    auto *moreWidget = new QWidget();
    auto *moreLayout = new QVBoxLayout(moreWidget);
    moreLayout->setContentsMargins(0, 0, 0, 0);
    auto *more = new QFormLayout();
    more->setHorizontalSpacing(14);
    more->setVerticalSpacing(10);

    m_barcodeEdit = new QLineEdit();
    m_barcodeEdit->setPlaceholderText(QObject::tr("products_empty_generated_automatically"));
    // Solo al editar: en uno nuevo basta dejarlo vacío. Llena el campo; se guarda con "Guardar cambios".
    m_newBarcodeBtn = new QPushButton(Theme::icon("refresh"), QString());
    m_newBarcodeBtn->setToolTip(QObject::tr("products_generate_another_barcode_once_saved"));
    m_newBarcodeBtn->setCursor(Qt::PointingHandCursor);
    m_newBarcodeBtn->setAccessibleName(QObject::tr("products_generate_another_barcode"));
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
    m_categoryCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon); // una categoría de nombre largo no ensancha el panel
    m_categoryCombo->setMinimumContentsLength(12);
    m_categoryCombo->addItem(QObject::tr("products_no_category"), QString());
    auto *newCategoryBtn = new QPushButton(Theme::icon("plus"), QString());
    newCategoryBtn->setToolTip(QObject::tr("products_new_category"));
    newCategoryBtn->setCursor(Qt::PointingHandCursor);
    newCategoryBtn->setAccessibleName(QObject::tr("products_new_category"));
    auto *categoryRow = new QHBoxLayout();
    categoryRow->addWidget(m_categoryCombo, 1);
    categoryRow->addWidget(newCategoryBtn);
    auto *manageCategoriesBtn = new QPushButton(Theme::icon("settings"), QString());
    manageCategoriesBtn->setToolTip(QObject::tr("products_rename_delete_categories"));
    manageCategoriesBtn->setCursor(Qt::PointingHandCursor);
    manageCategoriesBtn->setAccessibleName(QObject::tr("products_manage_categories"));
    categoryRow->addWidget(manageCategoriesBtn);
    m_supplierCombo = new QComboBox();
    m_supplierCombo->setCursor(Qt::PointingHandCursor);
    m_supplierCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_supplierCombo->setMinimumContentsLength(12);
    m_supplierCombo->addItem(QObject::tr("suppliers_none"), -1);
    auto *suppliersBtn = new QPushButton(Theme::icon("plus"), QString());
    suppliersBtn->setToolTip(QObject::tr("suppliers_new"));
    suppliersBtn->setCursor(Qt::PointingHandCursor);
    suppliersBtn->setAccessibleName(QObject::tr("suppliers_new"));
    connect(suppliersBtn, &QPushButton::clicked, this, &ProductManagementWidget::onNewSupplier);
    auto *supplierRow = new QHBoxLayout();
    supplierRow->addWidget(m_supplierCombo, 1);
    supplierRow->addWidget(suppliersBtn);
    m_priceSpin = new QDoubleSpinBox();
    m_priceSpin->setCursor(Qt::PointingHandCursor);
    m_priceSpin->setRange(0, 999999);
    m_priceSpin->setDecimals(2);
    m_priceSpin->setPrefix("$ ");
    m_costSpin = new QDoubleSpinBox();
    m_costSpin->setCursor(Qt::PointingHandCursor);
    m_costSpin->setRange(0, 999999);
    m_costSpin->setPrefix("$ ");
    m_costSpin->setToolTip(QObject::tr("products_cost_hint"));
    m_unitCombo = new QComboBox();
    m_unitCombo->setCursor(Qt::PointingHandCursor);
    m_unitCombo->addItem(QObject::tr("products_by_piece"), int(ByPiece));
    m_unitCombo->addItem(QObject::tr("products_weight") + " (kg)", int(ByWeight));
    m_unitCombo->addItem(QObject::tr("products_volume") + " (L)", int(ByVolume));
    m_trackStockCheck = new QCheckBox(QObject::tr("products_track_stock"));
    m_trackStockCheck->setCursor(Qt::PointingHandCursor);
    m_trackStockCheck->setToolTip(QObject::tr("products_warns_sale_leaves_stock_below"));
    m_minStockSpin = new QDoubleSpinBox();
    m_minStockSpin->setCursor(Qt::PointingHandCursor);
    m_minStockSpin->setRange(0, 9999999);
    m_minStockSpin->setDecimals(3);
    m_minStockSpin->setAccessibleName(QObject::tr("products_minimum_stock"));
    m_minStockSpin->setToolTip(QObject::tr("products_stock_reaches_amount_cashier_warned"));
    m_stockSpin = new QDoubleSpinBox();
    m_stockSpin->setCursor(Qt::PointingHandCursor);
    m_stockSpin->setRange(-9999999, 9999999); // negativas: se vendió sin existencias
    m_stockSpin->setDecimals(3);

    form->addRow(QObject::tr("products_barcode"), barcodeRow);
    form->addRow(QObject::tr("products_title_label"), m_titleEdit);
    form->addRow(QObject::tr("common_category_label"), categoryRow);
    form->addRow(QObject::tr("suppliers_label"), supplierRow);
    more->addRow(QObject::tr("products_description_optional"), m_descriptionEdit);

    // Compuesto: primero se buscan los productos que lo forman; el precio es su suma más un extra opcional.
    m_compositeSwitch = new ToggleSwitch(QObject::tr("products_bundle_product"));
    m_compositeSwitch->setCursor(Qt::PointingHandCursor);
    m_compositeSwitch->setToolTip(QObject::tr("products_made_other_products_selling_deducts"));
    m_compositePanel = new QWidget();
    m_compositePanel->setToolTip(m_compositeSwitch->toolTip());
    auto *compositeLayout = new QVBoxLayout(m_compositePanel);
    compositeLayout->setContentsMargins(0, 0, 0, 0);
    m_componentSearch = new QLineEdit();
    m_componentSearch->setPlaceholderText(QObject::tr("common_search_product_name_barcode_enter"));
    m_componentSearch->addAction(Theme::icon("search"), QLineEdit::LeadingPosition);
    m_componentSearch->setClearButtonEnabled(true);
    m_componentSearch->setAccessibleName(QObject::tr("products_search_product_add_bundle"));
    auto *completer = new QCompleter(new QStandardItemModel(this), this);
    completer->setCaseSensitivity(Qt::CaseInsensitive);
    completer->setFilterMode(Qt::MatchContains); // "coca" encuentra "Refresco Coca-Cola"; también parte del código
    completer->setMaxVisibleItems(10);
    Theme::stylePopup(completer);
    m_componentSearch->setCompleter(completer);
    m_componentTable = new QTableWidget(0, 5);
    m_componentTable->setHorizontalHeaderLabels({QObject::tr("common_product"), QObject::tr("common_price"), QObject::tr("common_quantity"),
                                                 QObject::tr("products_subtotal"), QString()});
    m_componentTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_componentTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_componentTable->verticalHeader()->hide();
    m_componentTable->verticalHeader()->setDefaultSectionSize(40); // cabe el control de cantidad
    m_componentTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_componentTable->setSelectionMode(QAbstractItemView::NoSelection);
    m_componentTable->setFixedHeight(150);
    m_componentTable->setAccessibleName(QObject::tr("products_products_make_up_bundle"));
    m_componentSumLabel = new QLabel();
    m_extraSpin = new QDoubleSpinBox();
    m_extraSpin->setCursor(Qt::PointingHandCursor);
    m_extraSpin->setRange(0, 999999);
    m_extraSpin->setPrefix("$ ");
    m_extraSpin->setAccessibleName(QObject::tr("products_extra_over_sum"));
    m_extraSpin->setToolTip(QObject::tr("products_optional_what_charged_top_sum"));
    m_compositePriceLabel = new QLabel();
    m_compositePriceLabel->setObjectName("panelTitle");
    auto *sumRow = new QHBoxLayout();
    sumRow->addWidget(m_componentSumLabel);
    sumRow->addWidget(new QLabel(QObject::tr("products_extra")));
    sumRow->addWidget(m_extraSpin);
    sumRow->addStretch();
    compositeLayout->addWidget(m_componentSearch);
    compositeLayout->addWidget(m_componentTable);
    compositeLayout->addLayout(sumRow);
    compositeLayout->addWidget(m_compositePriceLabel, 0, Qt::AlignRight); // en su línea: junto a la suma no cabía
    // Ancho reservado para montos grandes: el formulario no se ensancha solo cuando el texto crece.
    m_componentSumLabel->setMinimumWidth(m_componentSumLabel->fontMetrics().horizontalAdvance(QObject::tr("products_sum_products").arg("99999.99")));
    m_compositePriceLabel->setText(QObject::tr("products_sale_price_value").arg("99999.99"));
    m_compositePriceLabel->setMinimumWidth(m_compositePriceLabel->sizeHint().width());
    m_compositePanel->hide();
    more->addRow(m_compositeSwitch);
    more->addRow(m_compositePanel);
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
        form->setRowVisible(m_costSpin, !on); // la suma de sus componentes
        form->setRowVisible(m_unitCombo, !on);
        if (on) {
            m_unitCombo->setCurrentIndex(0);
            m_componentSearch->setFocus();
        }
        updateCompositePrice();
    });

    form->addRow(QObject::tr("products_sale_price"), m_priceSpin);
    form->addRow(QObject::tr("products_cost_label"), m_costSpin);
    connect(m_unitCombo, &QComboBox::currentIndexChanged, this, [this, form] {
        const SaleUnit unit = formUnit();
        static_cast<QLabel *>(form->labelForField(m_priceSpin))->setText(unit == ByVolume ? QObject::tr("products_price_per_liter") : unit ? QObject::tr("products_price_per_kg") : QObject::tr("products_sale_price"));
        static_cast<QLabel *>(form->labelForField(m_costSpin))->setText(unit == ByVolume ? QObject::tr("products_cost_per_liter") : unit ? QObject::tr("products_cost_per_kg") : QObject::tr("products_cost_label"));
    });
    form->addRow(QObject::tr("products_sale_type") + ":", m_unitCombo);
    m_wholesaleLayout = new QVBoxLayout();
    m_wholesaleLayout->setSpacing(6);
    auto *addWholesaleBtn = new QPushButton(Theme::icon("plus"), QObject::tr("products_add_wholesale_price"));
    addWholesaleBtn->setToolTip(QObject::tr("products_wholesale_hint"));
    addWholesaleBtn->setCursor(Qt::PointingHandCursor);
    m_wholesaleLayout->addWidget(addWholesaleBtn); // siempre al final: los renglones se insertan antes
    more->addRow(m_wholesaleLayout);
    connect(addWholesaleBtn, &QPushButton::clicked, this, [this] {
        addWholesaleRow(0, 0);
        m_wholesaleRows.last().from->setFocus();
        m_wholesaleRows.last().from->selectAll();
    });
    connect(m_unitCombo, &QComboBox::currentIndexChanged, this, &ProductManagementWidget::updateWholesaleUnits);
    form->addRow(m_trackStockCheck);
    form->addRow(QObject::tr("products_stock"), m_stockSpin);
    form->addRow(QObject::tr("products_minimum_stock_label"), m_minStockSpin);
    m_expiresCheck = new QCheckBox(QObject::tr("expiry_product_expires"));
    m_expiresCheck->setCursor(Qt::PointingHandCursor);
    m_expiresCheck->setToolTip(QObject::tr("expiry_product_expires_hint"));
    m_expiryDaysSpin = new QSpinBox();
    m_expiryDaysSpin->setCursor(Qt::PointingHandCursor);
    m_expiryDaysSpin->setRange(1, 365);
    m_expiryDaysSpin->setValue(DefaultExpiryDays);
    m_expiryDaysSpin->setAccessibleName(QObject::tr("expiry_warn_days_label"));
    form->addRow(m_expiresCheck);
    form->addRow(QObject::tr("expiry_warn_days_label"), m_expiryDaysSpin);
    form->setRowVisible(m_expiresCheck, false);
    form->setRowVisible(m_expiryDaysSpin, false);
    connect(m_expiresCheck, &QCheckBox::toggled, this, [form, this](bool on) { form->setRowVisible(m_expiryDaysSpin, on && m_trackStockCheck->isChecked()); });
    // Sin la casilla no se cuentan existencias: ni se ven.
    form->setRowVisible(m_stockSpin, false);
    form->setRowVisible(m_minStockSpin, false);
    connect(m_trackStockCheck, &QCheckBox::toggled, this, [form, this](bool on) {
        form->setRowVisible(m_stockSpin, on);
        form->setRowVisible(m_minStockSpin, on);
        form->setRowVisible(m_expiresCheck, on);
        form->setRowVisible(m_expiryDaysSpin, on && m_expiresCheck->isChecked());
    });
    // Garantía: la casilla activa los días; por ley no menos de Product::MinWarrantyDays.
    m_warrantyCheck = new QCheckBox(QObject::tr("products_warranty"));
    m_warrantyCheck->setCursor(Qt::PointingHandCursor);
    m_warrantyCheck->setToolTip(QObject::tr("products_returns_defects_accepted_warranty_days"));
    m_warrantyDaysSpin = new QSpinBox();
    m_warrantyDaysSpin->setCursor(Qt::PointingHandCursor);
    m_warrantyDaysSpin->setRange(Product::MinWarrantyDays, 3650);
    m_warrantyDaysSpin->setAccessibleName(QObject::tr("products_warranty_days"));
    m_warrantyDaysSpin->setToolTip(QObject::tr("products_calendar_days_sale_law_least").arg(Product::MinWarrantyDays));
    more->addRow(m_warrantyCheck);
    more->addRow(QObject::tr("products_warranty_days_label"), m_warrantyDaysSpin);
    more->setRowVisible(m_warrantyDaysSpin, false);
    connect(m_warrantyCheck, &QCheckBox::toggled, this, [more, this](bool on) { more->setRowVisible(m_warrantyDaysSpin, on); });
    formLayout->addLayout(form);
    m_customForm = more; // en uno aparte sus etiquetas no se alinearían con las demás
    moreLayout->addLayout(more);
    auto *addFieldBtn = new QPushButton(Theme::icon("plus"), QObject::tr("products_add_custom_field"));
    auto *fieldRow = new QHBoxLayout();
    fieldRow->addWidget(addFieldBtn, 1);
    moreLayout->addLayout(fieldRow);

    auto *imageRow = new QHBoxLayout();
    m_imagePreview = new QLabel(QObject::tr("products_no_image"));
    m_imagePreview->setFixedSize(100, 100);
    m_imagePreview->setAlignment(Qt::AlignCenter);
    m_imagePreview->setObjectName("imagePreview");
    auto *chooseImageBtn = new QPushButton(Theme::icon("photo"), QObject::tr("products_choose_image_optional"));
    imageRow->addWidget(m_imagePreview);
    imageRow->addWidget(chooseImageBtn);
    if (StoreConfigRepository::load().restaurant) { // el cliente gira el platillo en el menú web
        auto *modelBtn = new QPushButton(QObject::tr("products_3d_model_more"));
        imageRow->addWidget(modelBtn);
        connect(modelBtn, &QPushButton::clicked, this, &ProductManagementWidget::onModel3d);
    }
    formLayout->addLayout(imageRow);

    m_moreToggle = new QToolButton();
    m_moreToggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_moreToggle->setCheckable(true);
    m_moreToggle->setCursor(Qt::PointingHandCursor);
    m_moreToggle->setToolTip(QObject::tr("products_more_options_hint"));
    formLayout->addWidget(m_moreToggle);
    formLayout->addWidget(moreWidget);
    connect(m_moreToggle, &QToolButton::toggled, this, [this, moreWidget](bool on) {
        moreWidget->setVisible(on);
        m_moreToggle->setArrowType(on ? Qt::DownArrow : Qt::RightArrow);
    });
    connect(m_moreToggle, &QToolButton::clicked, this, [](bool on) { QSettings().setValue("products/moreOptions", on); }); // como lo dejó
    formLayout->addStretch();

    auto *btnRow = new QHBoxLayout();
    auto *closeBtn = new QPushButton(QObject::tr("products_close_form"));
    m_saveBtn = new QPushButton(Theme::icon("device-floppy-w"), QString());
    m_printLabelBtn = new QPushButton(Theme::icon("tag"), QObject::tr("printers_print_label"));
    m_saveBtn->setObjectName("primary");
    // Con historial solo se desactiva: las ventas pasadas apuntan al producto. Eliminar es para el que nunca se usó.
    m_activeBtn = new QPushButton();
    m_deleteBtn = new QPushButton(QObject::tr("common_delete"));
    Theme::makeDanger(m_deleteBtn); // aquí: si ya se le aplicó el estilo, el color no cambia
    btnRow->addWidget(closeBtn);
    btnRow->addWidget(m_saveBtn, 1);
    auto *editRow = new QHBoxLayout(); // solo al editar
    editRow->addWidget(m_printLabelBtn);
    editRow->addWidget(m_activeBtn);
    editRow->addWidget(m_deleteBtn);

    // --- Tabla (izquierda) ---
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
    panelLayout->addWidget(formScroll, 1);
    panelLayout->addLayout(editRow);  // fuera de lo que se desplaza: siempre a la vista
    panelLayout->addLayout(btnRow);
    auto *tableSide = new QVBoxLayout();
    const User &me = SessionManager::instance().currentUser();
    auto *toolRow = new QHBoxLayout();
    auto *newBtn = new QPushButton(Theme::icon("plus-w"), QObject::tr("products_new_product"));
    newBtn->setObjectName("primary");
    auto *stockInBtn = new QPushButton(Theme::icon("plus"), QObject::tr("common_stock_entry"));
    stockInBtn->setToolTip(QObject::tr("products_adds_stock_find_each_product"));
    auto *stockOutBtn = new QPushButton(Theme::icon("package"), QObject::tr("common_stock_out"));
    stockOutBtn->setToolTip(QObject::tr("products_build_ticket_what_leaves_without"));
    m_labelsBtn = new QPushButton(Theme::icon("tag"), QString());
    m_labelsBtn->setToolTip(QObject::tr("products_labels_products_ticked_table"));
    m_deleteMarkedBtn = new QPushButton();
    Theme::makeDanger(m_deleteMarkedBtn);
    m_deleteMarkedBtn->setCursor(Qt::PointingHandCursor);
    m_deleteMarkedBtn->setToolTip(QObject::tr("products_delete_marked_hint"));
    // Lo de vez en cuando, en un menú.
    auto *moreBtn = new QPushButton(QObject::tr("products_more"));
    auto *moreMenu = new QMenu(moreBtn);
    if (me.has(Perm::Productos))
        moreMenu->addAction(Theme::icon("package"), QObject::tr("expiry_title"), this, [this] { showExpirations(this); reload(); });
    if (me.has(Perm::Productos)) moreMenu->addAction(Theme::icon("truck"), QObject::tr("suppliers_assign"), this, &ProductManagementWidget::onAssignSupplier);
    if (me.has(Perm::Productos))
        moreMenu->addAction(Theme::icon("file-text"), QObject::tr("common_stock_history"), this, [this] {
            if (Authorization::request(this, Perm::Productos, QObject::tr("products_view_stock_history"))) showStockHistory(this);
        });
    if (me.has(Perm::ProductosCsv)) {
        moreMenu->addAction(QObject::tr("products_import_excel_csv"), this, &ProductManagementWidget::onImport);
        moreMenu->addAction(QObject::tr("products_export_excel_csv"), this, &ProductManagementWidget::onExport);
    }
    moreBtn->setMenu(moreMenu);
    for (QPushButton *b : {newBtn, stockInBtn, stockOutBtn, m_labelsBtn, m_deleteMarkedBtn}) toolRow->addWidget(b);
    toolRow->addStretch();
    toolRow->addWidget(moreBtn);
    if (moreMenu->isEmpty()) moreBtn->hide();
    for (QPushButton *b : {newBtn, stockInBtn, stockOutBtn})
        if (!me.has(Perm::Productos)) b->hide();
    connect(newBtn, &QPushButton::clicked, this, [this, formScroll] {
        if (m_formAside) { // primero vuelve el formulario: puede tener algo sin guardar
            m_table->clearSelection();
            markSelected();
        }
        const bool capturing = !m_formPanel->isHidden() && m_editingId <= 0; // ya se está capturando uno: no se borra
        if (!capturing) {
            if (!confirmDiscard()) return;
            onNew();
            Motion::setOpen(m_formPanel, true, Qt::RightEdge);
            formScroll->verticalScrollBar()->setValue(0);
        }
        m_table->clearSelection();
        markSelected(); // con varias casillas marcadas el formulario se escondería
        m_barcodeEdit->setFocus();
    });
    connect(stockInBtn, &QPushButton::clicked, this, [this] { onMoveStock(false); });
    connect(stockOutBtn, &QPushButton::clicked, this, [this] { onMoveStock(true); });
    m_search = new QLineEdit();
    m_search->setPlaceholderText(QObject::tr("common_search_product_name_barcode_enter"));
    m_search->setAccessibleName(QObject::tr("common_search"));
    m_search->addAction(Theme::icon("search"), QLineEdit::LeadingPosition);
    m_search->setClearButtonEnabled(true);
    connect(m_search, &QLineEdit::textChanged, this, &ProductManagementWidget::filterTable);
    // Enter, o el lector: abre el del código exacto, o el único que quedó. El texto queda elegido, para escanear otro encima.
    connect(m_search, &QLineEdit::returnPressed, this, [this] {
        const QString term = plain(m_search->text());
        if (term.isEmpty()) return;
        int found = -1, visible = 0;
        for (int row = 0; row < m_table->rowCount(); ++row) {
            if (m_table->isRowHidden(row)) continue;
            if (plain(m_table->item(row, 1 + ProductCsv::Barcode)->text()) == term) {
                found = row;
                visible = 1;
                break;
            }
            found = row;
            ++visible;
        }
        m_search->selectAll();
        if (visible != 1) return;
        m_table->selectRow(found);
        onRowSelected(); // si ya estaba elegida, selectRow no avisa
    });
    // Diferido: después de que la tabla se ordene.
    connect(m_table->horizontalHeader(), &QHeaderView::sortIndicatorChanged, this, &ProductManagementWidget::filterTable, Qt::QueuedConnection);
    pageLayout->addLayout(toolRow);
    pageLayout->addLayout(mainLayout, 1);
    tableSide->addWidget(m_search);
    tableSide->addWidget(m_table);
    mainLayout->addLayout(tableSide, 1);
    mainLayout->addWidget(m_formPanel);

    // Sin editar productos, el formulario solo consulta: no hay con qué guardar ni tocar categorías.
    for (QWidget *w : {static_cast<QWidget *>(m_saveBtn), static_cast<QWidget *>(newCategoryBtn), static_cast<QWidget *>(manageCategoriesBtn), static_cast<QWidget *>(suppliersBtn),
                       static_cast<QWidget *>(addFieldBtn), static_cast<QWidget *>(addWholesaleBtn)})
        w->setVisible(me.has(Perm::Productos));
    connect(closeBtn, &QPushButton::clicked, this, [this] {
        if (confirmDiscard()) closeForm();
    });
    connect(m_saveBtn, &QPushButton::clicked, this, &ProductManagementWidget::onSave);
    connect(chooseImageBtn, &QPushButton::clicked, this, &ProductManagementWidget::onChooseImage);
    connect(m_printLabelBtn, &QPushButton::clicked, this, &ProductManagementWidget::onPrintLabel);
    connect(m_activeBtn, &QPushButton::clicked, this, &ProductManagementWidget::onToggleActive);
    connect(m_deleteBtn, &QPushButton::clicked, this, &ProductManagementWidget::onDelete);
    connect(m_deleteMarkedBtn, &QPushButton::clicked, this, &ProductManagementWidget::onDeleteMarked);
    // Supr en la tabla: los marcados; sin marcas, el que está abierto.
    connect(new QShortcut(QKeySequence(Qt::Key_Delete), m_table, nullptr, nullptr, Qt::WidgetWithChildrenShortcut), &QShortcut::activated, this, [this] {
        QPushButton *b = m_markedIds.isEmpty() ? m_deleteBtn : m_deleteMarkedBtn;
        if (b->isVisible()) b->click();
    });
    connect(newCategoryBtn, &QPushButton::clicked, this, &ProductManagementWidget::onNewCategory);
    connect(manageCategoriesBtn, &QPushButton::clicked, this, &ProductManagementWidget::onManageCategories);
    connect(addFieldBtn, &QPushButton::clicked, this, &ProductManagementWidget::onAddCustomField);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &ProductManagementWidget::onRowSelected);
    connect(m_labelsBtn, &QPushButton::clicked, this, &ProductManagementWidget::onPrintLabels);
    connect(m_table, &QTableWidget::itemChanged, this, [this](QTableWidgetItem *item) {
        if (item->column() != 0) return;
        m_boxToggled = true;
        const int id = item->text().toInt();
        if (item->checkState() == Qt::Checked) m_markedIds.insert(id);
        else m_markedIds.remove(id);
        updateMarkedButtons();
    });
    connect(m_table, &QTableWidget::itemPressed, this, [this] { m_boxToggled = false; }); // la casilla cambia al soltar
    connect(m_table, &QTableWidget::itemClicked, this, [this](QTableWidgetItem *item) {
        const bool box = m_boxToggled && item->column() == 0;
        updateMode(); // si ya no quedan varios, el formulario vuelve antes de decidir qué muestra
        // De varios quedó uno: el formulario pasa a ese, salvo que tenga cambios sin guardar.
        const auto openMarked = [this] {
            if (m_formPanel->isHidden() || m_markedIds.size() != 1 || m_markedIds.contains(m_editingId) || formState() != m_loaded) return;
            if (const auto p = ProductRepository::findById(*m_markedIds.cbegin())) loadIntoForm(*p);
        };
        if (QApplication::keyboardModifiers() & (Qt::ShiftModifier | Qt::ControlModifier)) {
            if (box) item->setCheckState(item->isSelected() ? Qt::Checked : Qt::Unchecked); // la selección ya la había marcado
            return openMarked();
        }
        if (!box) return onRowSelected();
        // La casilla suma o quita solo ese producto; con cambios sin guardar, el formulario sigue en el suyo.
        m_rangeIds = {item->text().toInt()};
        if (m_formPanel->isHidden() || m_markedIds.size() > 1) return; // marcar para etiquetas no abre el formulario
        openMarked();
        selectEditing();
    });
    // Esc en cualquier parte de la sección: cierra el formulario, como el botón Cerrar, y quita la selección.
    connect(new QShortcut(QKeySequence(Qt::Key_Escape), this, nullptr, nullptr, Qt::WidgetWithChildrenShortcut), &QShortcut::activated, this, [this] {
        if (!m_formPanel->isHidden() || (m_formAside && formState() == m_loaded)) { // escondido y con cambios: al quitar la selección vuelve
            if (!confirmDiscard()) return;
            closeForm();
        }
        m_table->clearSelection();
        markSelected(); // sin nada resaltado no hay señal, pero puede haber casillas marcadas
    });

    refreshTable();
    m_moreToggle->setChecked(true); // desplegado para medir el ancho con todo
    onNew();
    // Ancho fijo: así el formulario no cambia de tamaño ni se recorre de lado al mostrar u ocultar renglones.
    m_formPanel->setFixedWidth(qMax(m_formPanel->minimumSizeHint().width(), 480));
    m_moreToggle->setChecked(QSettings().value("products/moreOptions", false).toBool());
    closeForm();
}

void ProductManagementWidget::updateMode() {
    bool editing = m_editingId > 0;
    // Con varios marcados no se edita ninguno: el formulario se esconde con lo capturado y vuelve al quedar uno o ninguno.
    const bool several = m_markedIds.size() > 1;
    if (several && !m_formPanel->isHidden()) {
        m_formAside = true;
        Motion::setOpen(m_formPanel, false, Qt::RightEdge);
    } else if (!several && m_formAside) {
        if (QApplication::mouseButtons() != Qt::NoButton) { // al soltar: abrirse a medio clic movería la tabla bajo el cursor
            QTimer::singleShot(50, this, &ProductManagementWidget::updateMode);
        } else {
            m_formAside = false;
            Motion::setOpen(m_formPanel, true, Qt::RightEdge);
        }
    }
    m_modeLabel->setText(editing ? QObject::tr("products_editing").arg(m_titleEdit->text(), m_editingActive ? "" : QObject::tr("products_disabled"))
                                 : QObject::tr("products_new_product"));
    m_newBarcodeBtn->setVisible(editing && SessionManager::instance().currentUser().has(Perm::Productos));
    for (QPushButton *b : {m_activeBtn, m_deleteBtn}) b->setVisible(editing && SessionManager::instance().currentUser().has(Perm::ProductosBaja));
    m_activeBtn->setText(m_editingActive ? QObject::tr("products_disable") : QObject::tr("products_enable"));
    m_activeBtn->setToolTip(m_editingActive ? QObject::tr("products_no_longer_appears_sales_kept") : QObject::tr("products_appears_sales_again"));
    m_saveBtn->setText(editing ? QObject::tr("products_save_changes") : QObject::tr("products_create_product"));
    m_printLabelBtn->setVisible(editing); // uno nuevo aún no tiene código
    // Plegadas no se ven: que se note si este producto las usa.
    bool used = !m_descriptionEdit->toPlainText().isEmpty() || !m_wholesaleRows.isEmpty() || m_warrantyCheck->isChecked() || m_compositeSwitch->isChecked();
    for (const QWidget *w : std::as_const(m_customEdits)) used = used || !customValue(w).isEmpty();
    m_moreToggle->setText(used ? QObject::tr("products_more_options_used") : QObject::tr("products_more_options"));
}

void ProductManagementWidget::closeForm() {
    m_formAside = false;
    Motion::setOpen(m_formPanel, false, Qt::RightEdge); // antes de vaciarlo: sale con lo que tenía
    onNew();
}

bool ProductManagementWidget::confirmDiscard() {
    if (formState() == m_loaded || !SessionManager::instance().currentUser().has(Perm::Productos)) return true;
    QMessageBox ask(QMessageBox::Warning, QObject::tr("products_unsaved_changes"),
                    m_editingId > 0 ? QObject::tr("products_unsaved_changes_lost_open_another").arg(m_titleEdit->text().trimmed())
                                    : QObject::tr("products_new_product_not_saved_what"),
                    QMessageBox::NoButton, this);
    QPushButton *stay = ask.addButton(QObject::tr("products_keep_editing"), QMessageBox::RejectRole);
    QPushButton *discard = ask.addButton(QObject::tr("products_discard_changes"), QMessageBox::DestructiveRole);
    ask.setDefaultButton(stay); // Enter o Esc por descuido no pierden nada
    ask.setEscapeButton(stay);
    ask.exec();
    return ask.clickedButton() == discard;
}

void ProductManagementWidget::onNew() {
    m_editingId = -1;
    m_editingActive = true;
    m_table->clearSelection();
    m_barcodeEdit->clear();
    m_titleEdit->clear();
    m_descriptionEdit->clear();
    m_categoryCombo->setCurrentIndex(0);
    m_supplierCombo->setCurrentIndex(0);
    for (QWidget *w : std::as_const(m_customEdits)) setCustomValue(w, QString());
    m_priceSpin->setValue(0);
    m_costSpin->setValue(0);
    clearWholesaleRows();
    m_unitCombo->setCurrentIndex(0);
    m_trackStockCheck->setChecked(false);
    m_stockSpin->setValue(0);
    m_minStockSpin->setValue(0);
    m_expiresCheck->setChecked(false);
    m_expiryDaysSpin->setValue(DefaultExpiryDays);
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
    if (p.supplierId > 0 && m_supplierCombo->findData(p.supplierId) < 0) fillSuppliers(); // dado de alta en otra caja
    m_supplierCombo->setCurrentIndex(qMax(0, m_supplierCombo->findData(p.supplierId)));
    for (auto it = m_customEdits.cbegin(); it != m_customEdits.cend(); ++it)
        setCustomValue(it.value(), p.custom.value(it.key()).toString());
    m_unitCombo->setCurrentIndex(m_unitCombo->findData(int(p.soldByWeight)));
    m_priceSpin->setValue(p.soldByWeight ? p.price * 1000 : p.price); // por peso: la BD guarda precio por gramo
    m_costSpin->setValue(p.soldByWeight ? p.cost * 1000 : p.cost);
    clearWholesaleRows();
    for (auto it = p.wholesale.cbegin(); it != p.wholesale.cend(); ++it)
        addWholesaleRow(p.soldByWeight ? it.key() / 1000 : it.key(), p.soldByWeight ? it.value() * 1000 : it.value());
    m_trackStockCheck->setChecked(p.trackStock);
    m_stockSpin->setValue(p.stock);
    m_loadedStock = m_stockSpin->value();
    m_minStockSpin->setValue(p.minStock);
    m_expiresCheck->setChecked(p.expiryDays > 0);
    m_expiryDaysSpin->setValue(p.expiryDays > 0 ? p.expiryDays : DefaultExpiryDays);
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
    p.supplierId = m_supplierCombo->currentData().toInt();
    for (auto it = m_customEdits.cbegin(); it != m_customEdits.cend(); ++it)
        p.custom[it.key()] = customValue(it.value());
    p.soldByWeight = formUnit(); // antes del precio: a granel se guarda por gramo o mililitro
    p.price = p.soldByWeight ? m_priceSpin->value() / 1000 : m_priceSpin->value();
    p.cost = p.soldByWeight ? m_costSpin->value() / 1000 : m_costSpin->value();
    for (const WholesaleRow &r : m_wholesaleRows)
        p.wholesale.insert(p.soldByWeight ? qRound(r.from->value() * 1000) : r.from->value(),
                           p.soldByWeight ? r.price->value() / 1000 : r.price->value());
    p.trackStock = m_trackStockCheck->isChecked();
    p.stock = m_stockSpin->value();
    p.minStock = m_minStockSpin->value();
    p.expiryDays = p.trackStock && m_expiresCheck->isChecked() ? m_expiryDaysSpin->value() : 0;
    p.warrantyDays = m_warrantyCheck->isChecked() ? m_warrantyDaysSpin->value() : 0;
    p.image = m_image;
    p.active = m_editingActive;
    return p;
}

void ProductManagementWidget::onSave() {
    if (!Authorization::request(this, Perm::Productos, QObject::tr("products_save_product"))) return;
    Product p = formToProduct();
    for (auto it = p.custom.begin(); it != p.custom.end(); ++it) { // forma canónica: "1,5" se guarda 1.5
        QString error;
        it.value() = ProductCsv::normalizeCustom(m_customTypes.value(it.key(), "texto"), it.value().toString(), &error);
        if (!error.isEmpty()) {
            m_moreToggle->setChecked(true); // que se vea qué corregir
            return void(QMessageBox::warning(this, QObject::tr("products_invalid_value"), QObject::tr("products_name_value").arg(it.key(), error)));
        }
    }
    if (p.title.isEmpty()) {
        QMessageBox::warning(this, QObject::tr("common_missing_information"), QObject::tr("products_product_title_required"));
        return;
    }
    if (m_compositeSwitch->isChecked() && formComponents().isEmpty()) {
        m_moreToggle->setChecked(true);
        return void(QMessageBox::warning(this, QObject::tr("products_bundle_product"),
                                         QObject::tr("products_search_add_least_one_product")));
    }
    if (p.price <= 0) {
        QMessageBox::warning(this, QObject::tr("products_invalid_price"), QObject::tr("products_sale_price_must_greater_zero"));
        return;
    }
    bool wholesaleOk = p.wholesale.size() == m_wholesaleRows.size(); // menos = dos con la misma cantidad
    for (double price : std::as_const(p.wholesale)) wholesaleOk = wholesaleOk && price > 0 && price < p.price;
    if (!wholesaleOk) {
        m_moreToggle->setChecked(true);
        return void(QMessageBox::warning(this, QObject::tr("products_invalid_price"), QObject::tr("products_wholesale_invalid")));
    }

    const bool created = p.id <= 0;
    bool ok;
    if (!created) {
        const auto stored = ProductRepository::findById(p.id);
        const double before = stored ? stored->stock : p.stock;
        if (p.stock == m_loadedStock) p.stock = before; // pudo venderse mientras se editaba
        auto &mgr = DatabaseManager::instance();
        mgr.begin();
        ok = ProductRepository::update(p)
             && ProductRepository::logStockEdit(p, before, StoredText::saveReason(QObject::tr("products_adjustment_editing_product")), SessionManager::instance().currentUser());
        if (ok) ok = mgr.commit();
        else mgr.rollback();
    } else {
        ok = ProductRepository::create(p);
    }

    if (!ok) {
        QMessageBox::critical(this, QObject::tr("common_error"), QObject::tr("products_could_not_save_product_duplicate"));
        return;
    }
    QString error;
    const QVector<ProductComponent> components = formComponents();
    if ((!components.isEmpty() || ProductRepository::compositeIds().contains(p.id))
        && !ProductRepository::setComposite(p.id, components, m_extraSpin->value(), &error)) {
        QMessageBox::warning(this, QObject::tr("common_composite"), error);
        m_editingId = p.id; // el producto sí quedó guardado
        refreshTable();
        return;
    }
    p = ProductRepository::findById(p.id).value_or(p); // precio recalculado

    QMessageBox::information(this, QObject::tr("settings_saved"), QObject::tr("products_product_saved_barcode").arg(p.barcode));
    refreshTable();
    if (created) { // vacío y listo para capturar el siguiente
        onNew();
        m_barcodeEdit->setFocus();
    } else {
        loadIntoForm(p);
    }
}

void ProductManagementWidget::onChooseImage() {
    QString path = QFileDialog::getOpenFileName(this, QObject::tr("settings_choose_image"), QString(), QObject::tr("common_images_png_jpg_jpeg_bmp"));
    if (path.isEmpty()) return;
    QImage img(path);
    if (img.isNull()) {
        QMessageBox::warning(this, QObject::tr("products_invalid_image"), QObject::tr("products_could_not_read_image"));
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
        m_imagePreview->setText(QObject::tr("products_no_image"));
    } else {
        m_imagePreview->setPixmap(pix.scaled(100, 100, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    }
}

void ProductManagementWidget::onPrintLabel() {
    if (m_barcodeEdit->text().trimmed().isEmpty()) {
        QMessageBox::information(this, QObject::tr("products_missing_code"), QObject::tr("products_save_product_first_generate_barcode"));
        return;
    }

    showLabelDialog({formToProduct()}, StoreConfigRepository::load().storeName, this);
}

// Los marcados con la casilla; sin marcas, la fila resaltada.
void ProductManagementWidget::onPrintLabels() {
    QVector<Product> chosen;
    for (int row = 0; row < m_table->rowCount(); ++row) { // en el orden en que se ven
        const int id = m_table->item(row, 0)->text().toInt();
        if (m_markedIds.isEmpty() ? m_table->isRowHidden(row) || !m_table->selectionModel()->isRowSelected(row) : !m_markedIds.contains(id)) continue;
        if (const auto p = ProductRepository::findById(id)) chosen.append(*p);
    }
    if (chosen.isEmpty()) {
        QMessageBox::information(this, QObject::tr("common_print_labels"), QObject::tr("products_tick_box_products_want_label"));
        return;
    }
    showLabelDialog(chosen, StoreConfigRepository::load().storeName, this);
}

void ProductManagementWidget::updateMarkedButtons() {
    m_labelsBtn->setText(m_markedIds.isEmpty() ? QObject::tr("common_print_labels") : QObject::tr("products_print_labels").arg(m_markedIds.size()));
    m_deleteMarkedBtn->setText(QObject::tr("products_delete_marked").arg(m_markedIds.size()));
    m_deleteMarkedBtn->setVisible(!m_markedIds.isEmpty() && SessionManager::instance().currentUser().has(Perm::ProductosBaja));
    updateMode();
}

// Las casillas siguen a la selección: un clic marca solo ese producto; Mayús o Ctrl suman o quitan. true = se eligen varios.
bool ProductManagementWidget::markSelected() {
    QSet<int> selected;
    for (const QModelIndex &i : m_table->selectionModel()->selectedRows())
        if (!m_table->isRowHidden(i.row())) selected.insert(i.data().toInt()); // Mayús o Ctrl+A también eligen las que el buscador esconde
    const bool modifier = QApplication::keyboardModifiers() & (Qt::ShiftModifier | Qt::ControlModifier);
    // Al presionar en la primera columna aún no se sabe si es la casilla, que conserva las demás: lo decide itemClicked.
    if (!modifier && selected.size() == 1 && m_table->currentColumn() == 0 && QApplication::mouseButtons() != Qt::NoButton) return false;
    const QSet<int> removed = (modifier ? m_rangeIds : m_markedIds) - selected;
    const QSet<int> added = modifier ? selected - m_rangeIds : selected;
    m_rangeIds = selected;
    const QSignalBlocker block(m_table); // itemChanged es para el clic en la casilla
    for (int row = 0; row < m_table->rowCount(); ++row) {
        QTableWidgetItem *item = m_table->item(row, 0);
        const int id = item->text().toInt();
        if (added.contains(id)) item->setCheckState(Qt::Checked);
        else if (removed.contains(id)) item->setCheckState(Qt::Unchecked);
    }
    m_markedIds.subtract(removed);
    m_markedIds.unite(added);
    updateMarkedButtons();
    return modifier || selected.size() > 1;
}

void ProductManagementWidget::onToggleActive() {
    if (m_editingId <= 0 || !Authorization::request(this, Perm::ProductosBaja, QObject::tr("products_deactivate_reactivate_product"))) return;
    const bool activate = !m_editingActive;
    if (const auto stored = ProductRepository::findById(m_editingId); activate && stored && stored->price <= 0) // del catálogo: se vendería en $0
        return void(QMessageBox::warning(this, QObject::tr("products_invalid_price"), QObject::tr("products_sale_price_must_greater_zero")));
    if (!activate && QMessageBox::question(this, QObject::tr("products_disable_product"),
            QObject::tr("products_disable_no_longer_appear_sales")
                .arg(m_titleEdit->text())) != QMessageBox::Yes)
        return;
    if (!ProductRepository::setActive(m_editingId, activate)) {
        QMessageBox::critical(this, QObject::tr("common_error"), QObject::tr("products_could_not_change_product_status"));
        return;
    }
    m_editingActive = activate;
    refreshTable();
    updateMode();
}

void ProductManagementWidget::onDelete() {
    if (m_editingId <= 0 || !Authorization::request(this, Perm::ProductosBaja, QObject::tr("products_auth_delete"))) return;
    const auto product = ProductRepository::findById(m_editingId); // el nombre guardado, no el que se esté escribiendo
    if (!product || !Theme::confirmDelete(this, QObject::tr("products_delete_product"),
                                          QObject::tr("products_delete_promotions_deleted_too_cannot").arg(product->title)))
        return;
    QString error;
    if (!ProductRepository::remove(product->id, SessionManager::instance().currentUser(), &error)) {
        QMessageBox::warning(this, QObject::tr("common_cannot_delete"), error);
        return;
    }
    refreshTable();
    closeForm();
}

void ProductManagementWidget::onDeleteMarked() {
    if (m_markedIds.isEmpty() || !Authorization::request(this, Perm::ProductosBaja, QObject::tr("products_auth_delete"))) return;
    const auto bullets = [](const QStringList &names) {
        return "• " + names.mid(0, 15).join("\n• ") + (names.size() > 15 ? "\n…" : "");
    };
    QVector<QPair<int, QString>> chosen;
    QStringList names;
    for (int row = 0; row < m_table->rowCount(); ++row) { // en el orden en que se ven
        const int id = m_table->item(row, 0)->text().toInt();
        if (!m_markedIds.contains(id)) continue;
        chosen.append({id, m_table->item(row, 1 + ProductCsv::Title)->text()});
        names << chosen.last().second;
    }
    if (!Theme::confirmDelete(this, QObject::tr("products_delete_marked").arg(chosen.size()),
                              QObject::tr("products_delete_marked_question").arg(chosen.size()).arg(bullets(names))))
        return;

    // Los compuestos primero: un componente no se puede borrar mientras exista el compuesto que lo usa.
    const QSet<int> composites = ProductRepository::compositeIds();
    std::stable_partition(chosen.begin(), chosen.end(), [&](const auto &p) { return composites.contains(p.first); });
    QMap<QString, QStringList> kept; // motivo -> productos que no se pudieron eliminar
    QVector<int> canDisable;
    int deleted = 0;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    for (const auto &[id, title] : std::as_const(chosen)) {
        QString error;
        if (ProductRepository::remove(id, SessionManager::instance().currentUser(), &error)) {
            ++deleted;
            continue;
        }
        kept[error] << title;
        if (const auto p = ProductRepository::findById(id); p && p->active) canDisable << id;
    }
    QApplication::restoreOverrideCursor();

    if (!kept.isEmpty()) {
        QString text = QObject::tr("products_marked_deleted_count").arg(deleted).arg(chosen.size());
        for (auto it = kept.cbegin(); it != kept.cend(); ++it) text += "\n\n" + it.key() + "\n" + bullets(it.value());
        if (canDisable.isEmpty()) {
            QMessageBox::warning(this, QObject::tr("common_cannot_delete"), text);
        } else if (QMessageBox::question(this, QObject::tr("common_cannot_delete"),
                                         text + "\n\n" + QObject::tr("products_marked_disable_instead").arg(canDisable.size())) == QMessageBox::Yes) {
            bool ok = true;
            for (int id : std::as_const(canDisable)) {
                if (!ProductRepository::setActive(id, false)) {
                    ok = false;
                    continue;
                }
                m_markedIds.remove(id);
                if (id == m_editingId) m_editingActive = false; // si no, guardar el formulario lo reactivaría
            }
            if (!ok) QMessageBox::critical(this, QObject::tr("common_error"), QObject::tr("products_could_not_change_product_status"));
        }
    }
    refreshTable();
    if (m_editingId > 0 && !ProductRepository::findById(m_editingId)) closeForm(); // el que estaba abierto se eliminó
    else updateMode();
}

void ProductManagementWidget::onMoveStock(bool out) {
    if (!Authorization::request(this, Perm::Productos, out ? QObject::tr("products_record_stock_out") : QObject::tr("products_record_stock")))
        return;
    if (showStockDialog(out, this)) reload();
}

void ProductManagementWidget::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    reload(); // lo vendido o devuelto desde la última vez, aquí o en otra caja, cambió las existencias
}

void ProductManagementWidget::reload() {
    const bool clean = formState() == m_loaded;
    refreshTable();
    if (m_editingId <= 0) return;
    selectEditing();
    if (const auto p = ProductRepository::findById(m_editingId); p && clean) loadIntoForm(*p); // con cambios a medias no se tocan
}

void ProductManagementWidget::onModel3d() {
    if (m_editingId < 0)
        return void(QMessageBox::information(this, QObject::tr("products_3d_model"), QObject::tr("products_choose_save_product_first")));
    const bool has = !ProductRepository::model(m_editingId).isEmpty();
    if (has) {
        QMessageBox ask(QMessageBox::Question, QObject::tr("products_3d_model"), QObject::tr("products_dish_already_3d_model"), QMessageBox::Cancel, this);
        QPushButton *replace = ask.addButton(QObject::tr("products_replace"), QMessageBox::AcceptRole);
        QPushButton *remove = ask.addButton(QObject::tr("common_remove"), QMessageBox::DestructiveRole);
        ask.exec();
        if (ask.clickedButton() == remove) {
            ProductRepository::setModel(m_editingId, {});
            return;
        }
        if (ask.clickedButton() != replace) return;
    }
    const QString path = QFileDialog::getOpenFileName(this, QObject::tr("products_3d_model_dish"), QString(), QObject::tr("products_binary_gltf_glb"));
    if (path.isEmpty()) return;
    QFile f(path);
    constexpr qint64 MaxSize = 20 * 1024 * 1024; // lo descarga cada teléfono por el wifi del local
    if (f.size() > MaxSize)
        return void(QMessageBox::warning(this, QObject::tr("products_3d_model"), QObject::tr("products_model_larger_20_mb_reduce")));
    if (!f.open(QIODevice::ReadOnly)) return void(QMessageBox::warning(this, QObject::tr("products_3d_model"), QObject::tr("products_could_not_read_file")));
    const QByteArray glb = f.readAll();
    if (!glb.startsWith("glTF")) // cabecera de un .glb
        return void(QMessageBox::warning(this, QObject::tr("products_3d_model"), QObject::tr("products_not_valid_glb_file")));
    if (!ProductRepository::setModel(m_editingId, glb))
        return void(QMessageBox::critical(this, QObject::tr("products_3d_model"), QObject::tr("products_could_not_save_model")));
    QMessageBox::information(this, QObject::tr("products_3d_model"), QObject::tr("products_model_saved_shows_customer_menu"));
}

QVariantList ProductManagementWidget::formState() const {
    const Product p = formToProduct();
    QStringList components;
    for (const ProductComponent &c : formComponents()) components << QString("%1:%2").arg(c.productId).arg(c.quantity);
    QVariantMap custom;
    for (auto it = p.custom.cbegin(); it != p.custom.cend(); ++it)
        if (!it.value().toString().isEmpty()) custom[it.key()] = it.value(); // un campo recién creado y vacío no es un cambio
    QVariantList wholesale;
    for (auto it = p.wholesale.cbegin(); it != p.wholesale.cend(); ++it) wholesale << it.key() << it.value();
    return {p.barcode, p.title, p.description, p.category, p.image, p.price, p.cost, int(p.soldByWeight), p.stock, p.trackStock, p.minStock, p.expiryDays,
            p.warrantyDays, custom, QVariant(wholesale), m_compositeSwitch->isChecked(), components, m_extraSpin->value(),
            p.supplierId}; // al final: ver onAssignSupplier
}

void ProductManagementWidget::selectEditing() {
    const QSignalBlocker block(m_table);
    m_rangeIds = {m_editingId};
    m_table->clearSelection();
    for (int row = 0; row < m_table->rowCount(); ++row)
        if (m_table->item(row, 0)->text().toInt() == m_editingId) return m_table->selectRow(row);
}

void ProductManagementWidget::onRowSelected() {
    if (!markSelected()) openSelected(); // eligiendo varios, el formulario se esconde (updateMode)
}

void ProductManagementWidget::openSelected() {
    int row = m_table->currentRow();
    if (row < 0 || m_table->selectedItems().isEmpty()) return; // clearSelection() deja currentRow
    int id = m_table->item(row, 0)->text().toInt();
    if (id == m_editingId) return; // ya está en el formulario, quizá con cambios
    // Con el botón aún presionado se espera a itemClicked: la pregunta se comería el soltar (y la casilla no se marcaría), y al
    // marcar una casilla o arrastrar para elegir varios no se abre el formulario.
    if (QApplication::mouseButtons() != Qt::NoButton && (m_table->currentColumn() == 0 || m_formPanel->isHidden() || formState() != m_loaded)) return;
    if (!confirmDiscard()) {
        selectEditing();
        markSelected();
        return;
    }
    auto productOpt = ProductRepository::findById(id);
    if (!productOpt.has_value()) return;
    loadIntoForm(productOpt.value());
    Motion::setOpen(m_formPanel, true, Qt::RightEdge);
}

void ProductManagementWidget::filterTable() {
    const QString term = plain(m_search->text());
    for (int row = 0; row < m_table->rowCount(); ++row)
        m_table->setRowHidden(row, !plain(m_table->item(row, 1 + ProductCsv::Title)->text()).contains(term)
                                       && !plain(m_table->item(row, 1 + ProductCsv::Barcode)->text()).contains(term));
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
    QStringList headers = {QObject::tr("products_id")};
    for (const char *f : ProductCsv::FieldKeys) headers.append(QObject::tr(f)); // mismos nombres que el diálogo de importar
    headers += customNames;
    m_rangeIds.clear(); // la selección se pierde al rehacer la tabla
    const QSet<int> marked = std::exchange(m_markedIds, {}); // se vuelven a marcar abajo los que sigan existiendo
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
            cells[1 + f] = yesNoText(cells[1 + f]);
        if (!p.trackStock) cells[1 + ProductCsv::Stock] = cells[1 + ProductCsv::MinStock] = QStringLiteral("—");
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
            cells.append(m_customTypes.value(name) == "sino" && !v.isEmpty() ? yesNoText(v) : v);
        }
        for (int c = 0; c < cells.size(); ++c) {
            auto *item = new SortItem(cells[c].simplified()); // la descripción puede traer saltos de línea
            const bool numeric = c == 0 || c == 1 + ProductCsv::Price || c == 1 + ProductCsv::Cost || c == 1 + ProductCsv::Stock || c == 1 + ProductCsv::MinStock
                                 || (c >= firstCustom && m_customTypes.value(customNames[c - firstCustom]) == "numero");
            if (numeric) item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            bool isNumber = false;
            const double n = cells[c].toDouble(&isNumber); // fields() y la BD ya los dan con punto decimal
            if (numeric && isNumber) item->setData(Qt::UserRole, n);
            else if (keys[c].isValid()) item->setData(Qt::UserRole, keys[c]);
            if (!p.active) item->setForeground(palette().color(QPalette::PlaceholderText)); // desactivado: atenuado
            if (c == 0) { // casilla: imprimir su etiqueta o eliminarlo con otros
                item->setCheckState(marked.contains(p.id) ? Qt::Checked : Qt::Unchecked);
                if (marked.contains(p.id)) m_markedIds.insert(p.id);
            }
            m_table->setItem(i, c, item);
        }
        if (!p.category.isEmpty() && m_categoryCombo->findData(p.category) < 0)
            m_categoryCombo->addItem(p.category, p.category);
        for (const QString &name : p.custom.keys()) ensureCustomField(name);
    }
    for (const QString &name : m_customTypes.keys()) ensureCustomField(name); // también los que aún no usa ningún producto
    updateMarkedButtons();
    m_table->setSortingEnabled(true); // reaplica el orden que el usuario había elegido
    filterTable();
    m_table->resizeColumnsToContents();
    for (int c = 0; c < m_table->columnCount(); ++c) // como Excel: anchos al contenido, sin columnas kilométricas
        m_table->setColumnWidth(c, qMin(m_table->columnWidth(c), 260));
    fillSuppliers();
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
        return void(QMessageBox::warning(this, QObject::tr("products_bundle_product"), QObject::tr("products_product_cannot_made_itself")));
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
    auto *price = new QTableWidgetItem(QString("$%1%2").arg(unitPrice, 0, 'f', 2).arg(perUnitSuffix(c->soldByWeight)));
    price->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_componentTable->setItem(row, 1, price);
    auto *qty = new QDoubleSpinBox();
    qty->setCursor(Qt::PointingHandCursor);
    qty->setAccessibleName(QObject::tr("common_quantity_value").arg(c->title));
    qty->setDecimals(c->soldByWeight ? 3 : 0);
    qty->setRange(c->soldByWeight ? 0.001 : 1, 9999);
    qty->setSingleStep(step);
    qty->setSuffix(c->soldByWeight ? unitSuffix(c->soldByWeight) : QObject::tr("common_pcs"));
    qty->setValue(quantity > 0 ? (c->soldByWeight ? quantity / 1000 : quantity) : step); // la BD guarda gramos
    m_componentTable->setCellWidget(row, 2, qty);
    auto *subtotal = new QTableWidgetItem();
    subtotal->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_componentTable->setItem(row, 3, subtotal);
    auto *remove = new QPushButton(QStringLiteral("×"));
    remove->setToolTip(QObject::tr("common_remove_value").arg(c->title));
    remove->setAccessibleName(QObject::tr("common_remove_value").arg(c->title));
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
    m_componentSumLabel->setText(QObject::tr("products_sum_products").arg(sum, 0, 'f', 2));
    m_compositePriceLabel->setText(QObject::tr("products_sale_price_value").arg(sum + m_extraSpin->value(), 0, 'f', 2));
    if (m_compositeSwitch->isChecked()) m_priceSpin->setValue(sum + m_extraSpin->value());
}

void ProductManagementWidget::addWholesaleRow(double from, double price) {
    // Renglón: desde qué cantidad, a qué precio y × para quitarlo.
    auto *row = new QWidget();
    auto *lay = new QHBoxLayout(row);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(6);
    auto *fromSpin = new QDoubleSpinBox();
    fromSpin->setCursor(Qt::PointingHandCursor);
    fromSpin->setAccessibleName(QObject::tr("products_wholesale_from_quantity"));
    fromSpin->setToolTip(QObject::tr("products_wholesale_hint"));
    auto *priceSpin = new QDoubleSpinBox();
    priceSpin->setCursor(Qt::PointingHandCursor);
    priceSpin->setRange(0, 999999);
    priceSpin->setPrefix("$ ");
    priceSpin->setAccessibleName(QObject::tr("products_wholesale_price"));
    priceSpin->setToolTip(QObject::tr("products_wholesale_price"));
    auto *removeBtn = new QPushButton(QStringLiteral("×"));
    removeBtn->setToolTip(QObject::tr("products_wholesale_remove"));
    removeBtn->setAccessibleName(QObject::tr("products_wholesale_remove"));
    removeBtn->setCursor(Qt::PointingHandCursor);
    removeBtn->setFixedWidth(removeBtn->sizeHint().height()); // cuadrado
    connect(removeBtn, &QPushButton::clicked, this, [this, row] {
        m_wholesaleRows.removeIf([row](const WholesaleRow &r) { return r.widget == row; });
        row->hide();
        row->deleteLater(); // diferido: el clic viene de un botón suyo
    });
    lay->addWidget(new QLabel(QObject::tr("products_wholesale_from")));
    lay->addWidget(fromSpin, 1);
    lay->addWidget(priceSpin, 1);
    lay->addWidget(removeBtn);
    m_wholesaleLayout->insertWidget(m_wholesaleLayout->count() - 1, row);
    m_wholesaleRows.append({row, fromSpin, priceSpin});
    updateWholesaleUnits(); // antes del valor: los decimales lo redondearían
    fromSpin->setValue(from);
    priceSpin->setValue(price);
}

void ProductManagementWidget::clearWholesaleRows() {
    for (const WholesaleRow &r : std::as_const(m_wholesaleRows)) delete r.widget;
    m_wholesaleRows.clear();
}

SaleUnit ProductManagementWidget::formUnit() const { return SaleUnit(m_unitCombo->currentData().toInt()); }

void ProductManagementWidget::updateWholesaleUnits() {
    const SaleUnit unit = formUnit();
    for (const WholesaleRow &r : std::as_const(m_wholesaleRows)) {
        r.from->setDecimals(unit ? 3 : 0);
        r.from->setRange(unit ? 0.001 : 2, 99999); // desde 1 pieza sería el precio normal
        r.from->setSuffix(unitSuffix(unit));
        r.price->setSuffix(perUnitSuffix(unit));
    }
}

void ProductManagementWidget::setCategory(const QString &name) {
    if (!name.isEmpty() && m_categoryCombo->findData(name) < 0) m_categoryCombo->addItem(name, name);
    m_categoryCombo->setCurrentIndex(m_categoryCombo->findData(name));
}

void ProductManagementWidget::onNewCategory() {
    const QString name = QInputDialog::getText(this, QObject::tr("products_new_category"), QObject::tr("products_category_name")).trimmed();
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
    typeBtn->setToolTip(QObject::tr("products_data_type_changing_converts_value"));
    typeBtn->setAccessibleName(QObject::tr("products_type").arg(name));
    auto *menu = new QMenu(typeBtn);
    for (const QString &t : ProductCsv::CustomTypes)
        menu->addAction(typeLabel(t), this, [this, name, t] { changeCustomFieldType(name, t); });
    menu->addSeparator();
    auto *label = new EditableLabel(name, [this, name](const QString &to) { renameCustomField(name, to); });
    menu->addAction(QObject::tr("products_rename_field"), label, &EditableLabel::startEditing);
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
    removeBtn->setToolTip(QObject::tr("products_delete_field_question").arg(name));
    removeBtn->setAccessibleName(QObject::tr("products_delete_field_value").arg(name));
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
    bool taken = isFixedColumn(to);
    for (const QString &other : m_customEdits.keys())
        taken = taken || (other != name && other.compare(to, Qt::CaseInsensitive) == 0);
    if (taken) return void(QMessageBox::warning(this, QObject::tr("products_rename_field"), QObject::tr("products_field_named_already_exists").arg(to)));
    if (!ProductRepository::renameCustomField(name, to))
        return void(QMessageBox::critical(this, QObject::tr("products_rename_field"), QObject::tr("products_could_not_rename_no_product")));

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
        && QMessageBox::question(this, QObject::tr("products_change_type"),
               QObject::tr("products_product_values_not_erased_change")
                   .arg(lost.size()).arg(name, typeLabel(type).toLower(), lost.mid(0, 10).join('\n'), lost.size() > 10 ? "\n…" : ""))
               != QMessageBox::Yes)
        return;
    if (!ProductRepository::changeCustomFieldType(name, type, values))
        return void(QMessageBox::critical(this, QObject::tr("products_change_type"), QObject::tr("products_could_not_change_type_no")));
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
    const QString name = QInputDialog::getText(this, QObject::tr("products_custom_field"),
                                               QObject::tr("products_field_name_e_g_brand")).trimmed();
    if (name.isEmpty()) return;
    if (isFixedColumn(name)) {
        QMessageBox::warning(this, QObject::tr("products_existing_field"), QObject::tr("products_field_already_exists_all_products"));
        return;
    }
    if (m_customEdits.contains(name)) return m_customEdits[name]->setFocus(); // ya existe: conserva su tipo
    QStringList labels;
    for (const QString &t : ProductCsv::CustomTypes) labels << typeLabel(t);
    bool ok = false;
    const QString label = QInputDialog::getItem(this, QObject::tr("products_custom_field"), QObject::tr("products_data_type").arg(name), labels, 0, false, &ok);
    if (!ok) return;
    const QString type = ProductCsv::CustomTypes[labels.indexOf(label)];
    if (!ProductRepository::setCustomFieldType(name, type))
        return void(QMessageBox::critical(this, QObject::tr("products_custom_field"), QObject::tr("products_could_not_save_field")));
    m_customTypes[name] = type;
    ensureCustomField(name);
    m_customEdits[name]->setFocus();
}

void ProductManagementWidget::removeCustomField(const QString &name) {
    if (!Theme::confirmDelete(this, QObject::tr("products_delete_field"),
                              QObject::tr("products_delete_field_value_all_products").arg(name)))
        return;
    if (!ProductRepository::removeCustomField(name))
        return void(QMessageBox::critical(this, QObject::tr("products_delete_field"), QObject::tr("products_could_not_delete_no_product")));
    m_customEdits.remove(name);
    m_customForm->removeRow(m_customRows.take(name)); // borra la etiqueta y el renglón (control, tipo y ×)
    m_customTypes.remove(name);
}

void ProductManagementWidget::onExport() {
    if (!Authorization::request(this, Perm::ProductosCsv, QObject::tr("products_export_products"))) return;
    const QString path = QFileDialog::getSaveFileName(this, QObject::tr("products_export_products"), "productos.csv", QObject::tr("products_csv_csv"));
    if (path.isEmpty()) return;
    const QStringList custom = m_customEdits.keys();
    const auto products = ProductRepository::all(false);
    QStringList header; // en el idioma de la pantalla; al importar se reconoce el de cualquiera (columnNames)
    for (const char *key : ProductCsv::FieldKeys) header << QObject::tr(key);
    QVector<QStringList> rows{header + custom};
    for (const Product &p : products) {
        QStringList row = ProductCsv::fields(p);
        for (int f : {ProductCsv::SoldByWeight, ProductCsv::TrackStock, ProductCsv::Active}) row[f] = yesNoText(row[f]);
        for (const QString &name : custom) {
            const QString v = p.custom.value(name).toString();
            row << (m_customTypes.value(name) == "sino" ? yesNoText(v) : v);
        }
        rows << row;
    }
    QFile f(path);
    // El BOM hace que Excel lea los acentos como UTF-8.
    if (!f.open(QIODevice::WriteOnly) || f.write("\xEF\xBB\xBF" + ProductCsv::toCsv(rows).toUtf8()) < 0) {
        QMessageBox::critical(this, QObject::tr("common_error"), QObject::tr("products_could_not_save_file"));
        return;
    }
    QMessageBox::information(this, QObject::tr("products_exported"), QObject::tr("products_products_exported").arg(products.size()));
}

void ProductManagementWidget::onImport() {
    if (!Authorization::request(this, Perm::ProductosCsv, QObject::tr("products_import_products"))) return;
    const QString path = QFileDialog::getOpenFileName(this, QObject::tr("products_import_products"), QString(), QObject::tr("products_csv_csv_txt"));
    if (!path.isEmpty()) importFile(path);
}

void ProductManagementWidget::importFile(const QString &path) {
    QVector<QStringList> rows;
    if (path.endsWith(".zip", Qt::CaseInsensitive)) { // catálogo de Soft Restaurant
        SoftRestaurant::Tables tables;
        if (const QString error = SoftRestaurant::read(path, tables); !error.isEmpty())
            return void(QMessageBox::warning(this, QObject::tr("common_error"), error));
        rows = SoftRestaurant::products(tables);
    } else {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) {
            QMessageBox::warning(this, QObject::tr("common_error"), QObject::tr("common_could_not_open_file"));
            return;
        }
        rows = ProductCsv::parse(ProductCsv::decode(f.readAll()));
    }
    const int headerRow = ProductCsv::headerRow(rows);
    rows.remove(0, headerRow);
    const int firstRow = headerRow + 2; // número en Excel de la primera fila de productos
    if (rows.size() < 2) {
        QMessageBox::information(this, QObject::tr("products_empty_file"), QObject::tr("products_file_no_products_below_header"));
        return;
    }
    const QStringList headers = rows.takeFirst();
    QVector<QStringList> fieldNames;
    for (int i = 0; i < ProductCsv::FieldNames.size(); ++i) fieldNames << columnNames(i);
    const QVector<int> guessedFields = ProductCsv::guessFields(headers, rows, fieldNames);
    ProductCsv::adaptEleventa(headers, guessedFields, rows);

    // Vista previa del archivo; encima de cada columna, un combo con el campo al que va (las ignoradas se ven opacas).
    QDialog dlg(this);
    dlg.setWindowTitle(QObject::tr("products_import_products"));
    auto *lay = new QVBoxLayout(&dlg);
    // Todos los productos, con barra vertical para recorrerlos.
    // shortcut: tope de 5000 filas en la vista previa (la importación sí lleva todas); si hacen falta más, usar un modelo propio en vez de QTableWidget.
    const int previewRows = qMin<int>(rows.size(), 5000);
    auto *intro = Theme::help(QObject::tr("products_import_brief").arg(previewRows).arg(rows.size()),
                              QObject::tr("products_choose_above_each_column_field").arg(previewRows).arg(rows.size()));
    lay->addWidget(intro);

    auto *table = new QTableWidget(previewRows, headers.size());
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionMode(QAbstractItemView::NoSelection);
    QStringList rowLabels; // número de fila como en Excel
    for (int r = 0; r < previewRows; ++r) rowLabels << QString::number(r + firstRow);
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
        headerLabels << (h.isEmpty() ? QObject::tr("products_column").arg(c + 1) : h);
        auto *cb = new QComboBox(hh->viewport());
        cb->setCursor(Qt::PointingHandCursor);
        cb->setAccessibleName(QObject::tr("products_field_column").arg(headerLabels.last()));
        cb->addItem(QObject::tr("products_ignore"));
        for (int i = 0; i < ProductCsv::FieldNames.size(); ++i) cb->addItem(QObject::tr(ProductCsv::FieldKeys[i]), i);
        for (const QString &name : custom)
            cb->addItem(QObject::tr("products").arg(name, typeLabel(m_customTypes.value(name, "texto"))), name);
        for (int i = 1; i < cb->count(); ++i) {
            const QVariant d = cb->itemData(i);
            if (d.typeId() == QMetaType::QString ? d.toString().compare(h, Qt::CaseInsensitive) == 0 : d.toInt() == guessedFields[c])
                cb->setCurrentIndex(i);
        }
        // Columna que no es de ningún campo: se importa como campo personalizado nuevo (se puede cambiar a Ignorar).
        // Una opción por tipo; queda elegido el que se adivina de sus valores (todos números, todas fechas o todos sí/no).
        if (cb->currentIndex() == 0 && !h.isEmpty()) {
            QStringList column;
            bool hasData = false; // vacía o en ceros (como los totales de un cotizador sin llenar): se queda en Ignorar
            for (const QStringList &row : std::as_const(rows)) {
                column << row.value(c);
                bool number = false;
                const double value = ProductCsv::parseNumber(column.last(), &number);
                hasData = hasData || (!column.last().trimmed().isEmpty() && !(number && value == 0));
            }
            const QString guessed = ProductCsv::guessType(column);
            for (const QString &type : ProductCsv::CustomTypes) {
                cb->addItem(QObject::tr("products_new_field").arg(typeLabel(type)), h); // el nombre ya está en la cabecera
                cb->setItemData(cb->count() - 1, type, TypeRole);
                if (hasData && type == guessed) cb->setCurrentIndex(cb->count() - 1);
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
                item->setToolTip(error.isEmpty() ? QString() : QObject::tr("products_value_left_empty").arg(error));
                bad += !error.isEmpty();
            }
            cb->setToolTip(bad ? QObject::tr("products_values_not_type_red_product").arg(cb->currentText()).arg(bad)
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

    // Para archivos sin precio de mayoreo: un mismo descuento para todo lo que se importa.
    auto *wholesaleAll = new QCheckBox(QObject::tr("products_import_wholesale_all"));
    wholesaleAll->setToolTip(QObject::tr("products_import_wholesale_all_hint"));
    auto *discountSpin = new QDoubleSpinBox();
    discountSpin->setRange(0.01, 99.99);
    discountSpin->setValue(10);
    discountSpin->setSuffix(QObject::tr("products_import_discount_suffix"));
    discountSpin->setAccessibleName(QObject::tr("products_import_wholesale_all"));
    auto *fromSpin = new QSpinBox();
    fromSpin->setRange(2, 1000000);
    fromSpin->setValue(12);
    fromSpin->setSuffix(QObject::tr("products_import_quantity_suffix"));
    fromSpin->setAccessibleName(QObject::tr("products_wholesale_from_quantity"));
    auto *wholesaleRow = new QHBoxLayout();
    wholesaleRow->addWidget(wholesaleAll);
    wholesaleRow->addWidget(discountSpin);
    wholesaleRow->addWidget(new QLabel(QObject::tr("products_wholesale_from")));
    wholesaleRow->addWidget(fromSpin);
    wholesaleRow->addStretch();
    lay->addLayout(wholesaleRow);
    for (QWidget *w : {static_cast<QWidget *>(discountSpin), static_cast<QWidget *>(fromSpin)}) {
        w->setEnabled(false);
        connect(wholesaleAll, &QCheckBox::toggled, w, &QWidget::setEnabled);
    }

    dlg.resize(qMin(1000, window()->width() - 40), qMin(560, window()->height() - 40));
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(QObject::tr("products_import"));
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
        QMessageBox::warning(this, QObject::tr("products_missing_columns"), QObject::tr("products_map_least_title_column_barcode"));
        return;
    }

    if (!askSaleTypes(this, rows, targets)) return;

    // Mayoreo con el puro precio ("136.40", sin "12="): la cantidad se pregunta una vez para todo el archivo.
    int wholesaleFrom = 0;
    for (int c = 0; c < targets.size(); ++c) {
        if (targets[c].typeId() != QMetaType::Int || targets[c].toInt() != ProductCsv::Wholesale) continue;
        for (QStringList &row : rows) {
            const QString v = ProductCsv::clean(row.value(c));
            if (v.isEmpty() || v.contains('=')) continue;
            if (wholesaleFrom == 0) {
                bool ok = false;
                wholesaleFrom = QInputDialog::getInt(this, QObject::tr("products_wholesale_price"),
                                                     QObject::tr("products_import_wholesale_from"), 12, 2, 1000000, 1, &ok);
                if (!ok) return;
            }
            row[c] = QString::number(wholesaleFrom) + "=" + v;
        }
    }

    auto applyRow = [&](Product &p, int r, const QMap<QString, QString> &types, QStringList *warnings) {
        const QString err = ProductCsv::applyRow(p, rows[r], targets, types, warnings);
        if (err.isEmpty() && wholesaleAll->isChecked()) {
            bool ownWholesale = false; // el mayoreo que trae la fila manda sobre el descuento general
            for (int c = 0; c < targets.size(); ++c)
                ownWholesale = ownWholesale || (targets[c].typeId() == QMetaType::Int && targets[c].toInt() == ProductCsv::Wholesale
                                                && !ProductCsv::clean(rows[r].value(c)).isEmpty());
            if (!ownWholesale) ProductCsv::applyWholesaleDiscount(p, fromSpin->value(), discountSpin->value());
        }
        return err;
    };

    // Resumen: se calcula todo sin guardar. Al guardar se vuelve a leer cada producto, porque mientras se revisa pudo venderse.
    {
        QMap<QString, QString> types = m_customTypes;
        for (auto it = newTypes.cbegin(); it != newTypes.cend(); ++it)
            if (!types.contains(it.key())) types.insert(it.key(), it.value());
        const QVector<Product> products = ProductRepository::all(false);
        QHash<QString, int> saved, inFile; // código -> posición en products / en changes
        for (int i = 0; i < products.size(); ++i) saved.insert(products[i].barcode, i);
        QVector<ImportChange> changes;
        QStringList failed;
        QSet<QString> listed;
        int repeated = 0;
        for (int r = 0; r < rows.size(); ++r) {
            if (rows[r].join(QString()).trimmed().isEmpty()) continue;
            const QString barcode = barcodeCol >= 0 ? ProductCsv::clean(rows[r].value(barcodeCol)) : QString();
            listed.insert(barcode);
            const int again = barcode.isEmpty() ? -1 : inFile.value(barcode, -1); // repetido: la fila se aplica sobre la anterior
            ImportChange change;
            if (again >= 0) change = changes[again];
            else if (const int i = barcode.isEmpty() ? -1 : saved.value(barcode, -1); i >= 0) {
                change.before = products[i];
                change.after = products[i];
            }
            if (const QString err = applyRow(change.after, r, types, nullptr); !err.isEmpty()) {
                failed << QObject::tr("products_row").arg(r + firstRow).arg(err);
            } else if (again >= 0) {
                changes[again] = change;
                ++repeated;
            } else {
                if (!barcode.isEmpty()) inFile.insert(barcode, changes.size());
                changes << change;
            }
        }
        QVector<Product> missing;
        if (barcodeCol >= 0)
            for (const Product &p : products)
                if (p.active && !listed.contains(p.barcode)) missing << p;
        if (!confirmImport(this, changes, missing, failed, repeated)) return;
    }

    for (const QVariant &t : std::as_const(targets)) // los campos nuevos quedan con el tipo elegido
        if (t.typeId() == QMetaType::QString && !m_customTypes.contains(t.toString()) && newTypes.contains(t.toString())
            && ProductRepository::setCustomFieldType(t.toString(), newTypes[t.toString()]))
            m_customTypes[t.toString()] = newTypes[t.toString()];

    if (!DatabaseManager::instance().begin()) // miles de filas sin transacción tardan minutos en SQLite
        return void(QMessageBox::critical(this, QObject::tr("common_error"), QObject::tr("common_could_not_save")));
    QSqlDatabase &db = DatabaseManager::instance().db();
    int created = 0, updated = 0;
    QStringList errors, emptied; // emptied: valores que no eran del tipo de su campo y se dejaron vacíos
    for (int r = 0; r < rows.size(); ++r) {
        if (rows[r].join(QString()).trimmed().isEmpty()) continue;
        const QString barcode = barcodeCol >= 0 ? ProductCsv::clean(rows[r].value(barcodeCol)) : QString();
        const auto existing = barcode.isEmpty() ? std::optional<Product>() : ProductRepository::findByBarcode(barcode);
        Product p = existing.value_or(Product());
        QStringList warnings;
        QString err = applyRow(p, r, m_customTypes, &warnings);
        // En PostgreSQL una fila fallida aborta toda la transacción: cada fila en su savepoint.
        QSqlQuery(db).exec("SAVEPOINT fila");
        if (err.isEmpty() && !(existing ? ProductRepository::update(p, false)
                                              && ProductRepository::logStockEdit(p, existing->stock, StoredText::saveReason(QObject::tr("products_product_import")),
                                                                                 SessionManager::instance().currentUser())
                                        : ProductRepository::create(p))) {
            err = QObject::tr("products_could_not_save_duplicate_barcode");
            QSqlQuery(db).exec("ROLLBACK TO SAVEPOINT fila");
        }
        QSqlQuery(db).exec("RELEASE SAVEPOINT fila");
        if (!err.isEmpty()) errors << QObject::tr("products_row").arg(r + firstRow).arg(err);
        else {
            existing ? ++updated : ++created;
            for (const QString &w : std::as_const(warnings)) emptied << QObject::tr("products_row").arg(r + firstRow).arg(w);
        }
    }
    if (updated > 0 && !ProductRepository::recalcCompositePrices(db)) {
        DatabaseManager::instance().rollback();
        return void(QMessageBox::critical(this, QObject::tr("common_error"), QObject::tr("common_could_not_save")));
    }
    if (!DatabaseManager::instance().commit())
        return void(QMessageBox::critical(this, QObject::tr("common_error"), QObject::tr("common_could_not_save")));
    refreshTable();
    closeForm();

    QString msg = QObject::tr("products_created_updated").arg(created).arg(updated);
    if (!errors.isEmpty())
        msg += QObject::tr("products_rows_skipped").arg(errors.size())
                   .arg(errors.mid(0, 15).join('\n'), errors.size() > 15 ? "\n…" : "");
    if (!emptied.isEmpty())
        msg += QObject::tr("products_imported_but_values_not_field").arg(emptied.size())
                   .arg(emptied.mid(0, 15).join('\n'), emptied.size() > 15 ? "\n…" : "");
    QMessageBox::information(this, QObject::tr("products_import_finished"), msg);
}

void ProductManagementWidget::fillSuppliers() {
    const int selected = m_supplierCombo->currentData().toInt();
    while (m_supplierCombo->count() > 1) m_supplierCombo->removeItem(1);
    for (const Supplier &s : SupplierRepository::all()) m_supplierCombo->addItem(s.name, s.id);
    m_supplierCombo->setCurrentIndex(qMax(0, m_supplierCombo->findData(selected)));
}

// Solo el nombre, sin salir del producto; el teléfono y las notas se ponen en Proveedores.
void ProductManagementWidget::onNewSupplier() {
    if (!Authorization::request(this, Perm::Productos, QObject::tr("suppliers_save"))) return;
    Supplier s;
    bool ok = false;
    s.name = QInputDialog::getText(this, QObject::tr("suppliers_new"), QObject::tr("common_name_label"), QLineEdit::Normal, QString(), &ok);
    if (!ok) return;
    QString error;
    if (!SupplierRepository::save(s, &error)) return void(QMessageBox::warning(this, QObject::tr("suppliers_new"), error));
    fillSuppliers();
    m_supplierCombo->setCurrentIndex(m_supplierCombo->findData(s.id));
}

void ProductManagementWidget::onAssignSupplier() {
    const QString title = QObject::tr("suppliers_assign");
    if (m_markedIds.isEmpty()) return void(QMessageBox::information(this, title, QObject::tr("suppliers_tick_products")));
    if (!Authorization::request(this, Perm::Productos, title)) return;
    fillSuppliers(); // también los dados de alta en otra caja
    QStringList names;
    for (int i = 0; i < m_supplierCombo->count(); ++i) names << m_supplierCombo->itemText(i);
    bool ok = false;
    const QString name = QInputDialog::getItem(this, title, QObject::tr("suppliers_assign_which").arg(m_markedIds.size()), names, 0, false, &ok);
    if (!ok) return;
    const int index = names.indexOf(name), supplier = m_supplierCombo->itemData(index).toInt();
    if (!SupplierRepository::assign(m_markedIds, supplier)) return void(QMessageBox::critical(this, title, QObject::tr("suppliers_could_not_save")));
    if (m_markedIds.contains(m_editingId)) { // el formulario, aunque esté escondido: si no, al guardar regresaría el de antes
        m_supplierCombo->setCurrentIndex(index);
        m_loaded.last() = supplier;
    }
    QMessageBox::information(this, title, QObject::tr("suppliers_assigned").arg(m_markedIds.size()).arg(name));
}

void ProductManagementWidget::onManageCategories() {
    if (!Authorization::request(this, Perm::Productos, QObject::tr("products_auth_manage_categories"))) return;
    QDialog dlg(this);
    dlg.setWindowTitle(QObject::tr("products_categories"));
    auto *lay = new QVBoxLayout(&dlg);
    auto *list = new QListWidget();
    auto fill = [list] { list->clear(); list->addItems(ProductRepository::categories()); };
    fill();
    lay->addWidget(list);
    auto *row = new QHBoxLayout();
    auto *renameBtn = new QPushButton(QObject::tr("products_rename_category"));
    renameBtn->setCursor(Qt::PointingHandCursor);
    auto *deleteBtn = new QPushButton(Theme::icon("trash"), QObject::tr("users_delete"));
    deleteBtn->setCursor(Qt::PointingHandCursor);
    auto *closeBtn = new QPushButton(QObject::tr("sell_close"));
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
        QString name = QInputDialog::getText(&dlg, QObject::tr("products_rename_category_title"), QObject::tr("products_new_name"), QLineEdit::Normal, old).trimmed();
        if (name.isEmpty() || name == old) return;
        for (const QString &c : ProductRepository::categories()) // nombre de otra existente: se unen en esa
            if (c != old && c.compare(name, Qt::CaseInsensitive) == 0) name = c;
        if (!ProductRepository::renameCategory(old, name)) {
            QMessageBox::critical(&dlg, QObject::tr("common_error"), QObject::tr("products_could_not_rename_category"));
            return;
        }
        if (m_categoryCombo->currentData().toString() == old) setCategory(name);
        fill();
    });

    connect(deleteBtn, &QPushButton::clicked, &dlg, [&] {
        if (!list->currentItem()) return;
        const QString old = list->currentItem()->text();
        if (!Theme::confirmDelete(&dlg, QObject::tr("products_delete_category"),
                                  QObject::tr("products_delete_products_no_category").arg(old)))
            return;
        if (!ProductRepository::renameCategory(old, QString())) {
            QMessageBox::critical(&dlg, QObject::tr("common_error"), QObject::tr("products_could_not_delete_category"));
            return;
        }
        if (m_categoryCombo->currentData().toString() == old) setCategory(QString());
        fill();
    });

    dlg.exec();
    refreshTable();
}
