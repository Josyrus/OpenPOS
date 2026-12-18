#include "include/Theme.h"
#include "include/ProductManagementWidget.h"
#include <QFile>
#include "../database/include/StoreConfigRepository.h"
#include "../database/include/ProductRepository.h"
#include "../services/include/BarcodeGenerator.h"
#include "../services/include/ProductCsv.h"
#include "../database/include/DatabaseManager.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QGridLayout>
#include <QLineEdit>
#include <QTextEdit>
#include <QDoubleSpinBox>
#include <QCheckBox>
#include <QPushButton>
#include <QTableWidget>
#include <QHeaderView>
#include <QLabel>
#include <QFileDialog>
#include <QMessageBox>
#include <QPixmap>
#include <QBuffer>
#include <QPrintPreviewDialog>
#include <cmath>
#include <QPrinter>
#include <QPainter>
#include <QComboBox>
#include <QInputDialog>
#include <QDialog>
#include <QDialogButtonBox>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QListWidget>

ProductManagementWidget::ProductManagementWidget(QWidget *parent) : QWidget(parent) {
    auto *mainLayout = new QHBoxLayout(this);

    // --- Formulario (izquierda) ---
    auto *formWidget = new QWidget();
    auto *formLayout = new QVBoxLayout(formWidget);
    m_modeLabel = new QLabel();
    m_modeLabel->setObjectName("panelTitle");
    formLayout->addWidget(m_modeLabel);
    auto *form = new QFormLayout();

    m_barcodeEdit = new QLineEdit();
    m_barcodeEdit->setPlaceholderText(QObject::tr("Vacío = se genera automáticamente"));
    m_titleEdit = new QLineEdit();
    m_descriptionEdit = new QTextEdit();
    m_descriptionEdit->setMaximumHeight(60);
    // Categoría como enum: solo de la lista o creando una nueva con "+", nunca texto libre.
    m_categoryCombo = new QComboBox();
    m_categoryCombo->addItem(QObject::tr("(Sin categoría)"), QString());
    auto *newCategoryBtn = new QPushButton(Theme::icon("plus"), QString());
    newCategoryBtn->setToolTip(QObject::tr("Nueva categoría"));
    newCategoryBtn->setAccessibleName(QObject::tr("Nueva categoría"));
    auto *categoryRow = new QHBoxLayout();
    categoryRow->addWidget(m_categoryCombo, 1);
    categoryRow->addWidget(newCategoryBtn);
    auto *manageCategoriesBtn = new QPushButton(Theme::icon("settings"), QString());
    manageCategoriesBtn->setToolTip(QObject::tr("Renombrar o borrar categorías"));
    manageCategoriesBtn->setAccessibleName(QObject::tr("Administrar categorías"));
    categoryRow->addWidget(manageCategoriesBtn);
    m_priceSpin = new QDoubleSpinBox();
    m_priceSpin->setRange(0, 999999);
    m_priceSpin->setDecimals(2);
    m_priceSpin->setPrefix("$ ");
    m_soldByWeightCheck = new QCheckBox(QObject::tr("Se vende por gramos (peso)"));
    m_trackStockCheck = new QCheckBox(QObject::tr("Controlar inventario"));
    m_stockSpin = new QDoubleSpinBox();
    m_stockSpin->setRange(0, 9999999);
    m_stockSpin->setDecimals(3);

    form->addRow(QObject::tr("Código de barras:"), m_barcodeEdit);
    form->addRow(QObject::tr("Título:"), m_titleEdit);
    form->addRow(QObject::tr("Descripción (opcional):"), m_descriptionEdit);
    form->addRow(QObject::tr("Categoría:"), categoryRow);
    form->addRow(QObject::tr("Precio de venta:"), m_priceSpin);
    connect(m_soldByWeightCheck, &QCheckBox::toggled, this, [this, form](bool byWeight) {
        static_cast<QLabel *>(form->labelForField(m_priceSpin))->setText(byWeight ? QObject::tr("Precio por kg:") : QObject::tr("Precio de venta:"));
    });
    form->addRow(m_soldByWeightCheck);
    form->addRow(m_trackStockCheck);
    form->addRow(QObject::tr("Existencias:"), m_stockSpin);
    formLayout->addLayout(form);
    m_customForm = new QFormLayout();
    formLayout->addLayout(m_customForm);
    auto *addFieldBtn = new QPushButton(Theme::icon("plus"), QObject::tr("Agregar campo personalizado"));
    auto *removeFieldBtn = new QPushButton(Theme::icon("trash"), QObject::tr("Eliminar campo…"));
    auto *fieldRow = new QHBoxLayout();
    fieldRow->addWidget(addFieldBtn, 1);
    fieldRow->addWidget(removeFieldBtn);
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
    // Desactivar en vez de borrar: las ventas pasadas apuntan al producto.
    m_activeBtn = new QPushButton(Theme::icon("trash"), QString());
    btnRow->addWidget(m_newBtn);
    btnRow->addWidget(m_saveBtn);
    btnRow->addWidget(printLabelBtn);
    btnRow->addWidget(m_activeBtn);
    formLayout->addLayout(btnRow);
    formLayout->addStretch();

    // --- Tabla (derecha) ---
    m_table = new QTableWidget(0, 6);
    m_table->setHorizontalHeaderLabels({QObject::tr("ID"), QObject::tr("Código"), QObject::tr("Título"), QObject::tr("Categoría"), QObject::tr("Precio"), QObject::tr("Por peso")});
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);

    mainLayout->addWidget(formWidget, 1);
    auto *tableSide = new QVBoxLayout();
    auto *ioRow = new QHBoxLayout();
    auto *importBtn = new QPushButton(QObject::tr("Importar desde Excel (CSV)"));
    auto *exportBtn = new QPushButton(QObject::tr("Exportar a Excel (CSV)"));
    ioRow->addStretch();
    ioRow->addWidget(importBtn);
    ioRow->addWidget(exportBtn);
    tableSide->addLayout(ioRow);
    tableSide->addWidget(m_table);
    mainLayout->addLayout(tableSide, 2);

    connect(m_newBtn, &QPushButton::clicked, this, &ProductManagementWidget::onNew);
    connect(m_saveBtn, &QPushButton::clicked, this, &ProductManagementWidget::onSave);
    connect(chooseImageBtn, &QPushButton::clicked, this, &ProductManagementWidget::onChooseImage);
    connect(printLabelBtn, &QPushButton::clicked, this, &ProductManagementWidget::onPrintLabel);
    connect(m_activeBtn, &QPushButton::clicked, this, &ProductManagementWidget::onToggleActive);
    connect(newCategoryBtn, &QPushButton::clicked, this, &ProductManagementWidget::onNewCategory);
    connect(manageCategoriesBtn, &QPushButton::clicked, this, &ProductManagementWidget::onManageCategories);
    connect(addFieldBtn, &QPushButton::clicked, this, &ProductManagementWidget::onAddCustomField);
    connect(removeFieldBtn, &QPushButton::clicked, this, &ProductManagementWidget::onRemoveCustomField);
    connect(importBtn, &QPushButton::clicked, this, &ProductManagementWidget::onImport);
    connect(exportBtn, &QPushButton::clicked, this, &ProductManagementWidget::onExport);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &ProductManagementWidget::onRowSelected);

    refreshTable();
    onNew();
}

void ProductManagementWidget::updateMode() {
    bool editing = m_editingId > 0;
    m_modeLabel->setText(editing ? QObject::tr("Editando: %1%2").arg(m_titleEdit->text(), m_editingActive ? "" : QObject::tr(" (desactivado)"))
                                 : QObject::tr("Nuevo producto"));
    m_activeBtn->setVisible(editing);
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
    for (QLineEdit *e : std::as_const(m_customEdits)) e->clear();
    m_priceSpin->setValue(0);
    m_soldByWeightCheck->setChecked(false);
    m_trackStockCheck->setChecked(false);
    m_stockSpin->setValue(0);
    m_image.clear();
    showImage();
    updateMode();
}

void ProductManagementWidget::loadIntoForm(const Product &p) {
    m_editingId = p.id;
    m_editingActive = p.active;
    m_barcodeEdit->setText(p.barcode);
    m_titleEdit->setText(p.title);
    m_descriptionEdit->setPlainText(p.description);
    setCategory(p.category);
    for (auto it = m_customEdits.cbegin(); it != m_customEdits.cend(); ++it)
        it.value()->setText(p.custom.value(it.key()).toString());
    m_soldByWeightCheck->setChecked(p.soldByWeight);
    m_priceSpin->setValue(p.soldByWeight ? p.price * 1000 : p.price); // por peso: la BD guarda precio por gramo
    m_trackStockCheck->setChecked(p.trackStock);
    m_stockSpin->setValue(p.stock);
    m_image = p.image;
    showImage();
    updateMode();
}

Product ProductManagementWidget::formToProduct() const {
    Product p;
    p.id = m_editingId;
    p.barcode = m_barcodeEdit->text().trimmed();
    p.title = m_titleEdit->text().trimmed();
    p.description = m_descriptionEdit->toPlainText().trimmed();
    p.category = m_categoryCombo->currentData().toString();
    for (auto it = m_customEdits.cbegin(); it != m_customEdits.cend(); ++it)
        p.custom[it.key()] = it.value()->text().trimmed();
    p.soldByWeight = m_soldByWeightCheck->isChecked(); // antes del precio: por peso se guarda por gramo
    p.price = p.soldByWeight ? m_priceSpin->value() / 1000 : m_priceSpin->value();
    p.trackStock = m_trackStockCheck->isChecked();
    p.stock = m_stockSpin->value();
    p.image = m_image;
    p.active = m_editingActive;
    return p;
}

void ProductManagementWidget::onSave() {
    Product p = formToProduct();
    if (p.title.isEmpty()) {
        QMessageBox::warning(this, QObject::tr("Falta información"), QObject::tr("El título del producto es obligatorio."));
        return;
    }
    if (p.price <= 0) {
        QMessageBox::warning(this, QObject::tr("Precio inválido"), QObject::tr("El precio de venta debe ser mayor a cero."));
        return;
    }

    bool ok;
    if (p.id > 0) {
        ok = ProductRepository::update(p);
    } else {
        ok = ProductRepository::create(p);
    }

    if (!ok) {
        QMessageBox::critical(this, QObject::tr("Error"), QObject::tr("No se pudo guardar el producto (¿código de barras duplicado?)."));
        return;
    }

    QMessageBox::information(this, QObject::tr("Guardado"), QObject::tr("Producto guardado. Código de barras: %1").arg(p.barcode));
    refreshTable();
    loadIntoForm(p);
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

    const QImage barcodeImg = BarcodeGenerator::generateCode39(m_barcodeEdit->text().trimmed());
    const QString title = m_titleEdit->text().trimmed();
    const QString price = QString("$ %1%2").arg(m_priceSpin->value(), 0, 'f', 2)
                              .arg(m_soldByWeightCheck->isChecked() ? QObject::tr(" /kg") : "");

    // Etiqueta adhesiva común de 50 x 30 mm; el tamaño se cambia en "Configurar página" de la vista previa.
    QPrinter printer(QPrinter::HighResolution);
    printer.setPageSize(QPageSize(QSizeF(50, 30), QPageSize::Millimeter, QObject::tr("Etiqueta 50 x 30 mm")));
    printer.setFullPage(true); // los márgenes mínimos de la impresora dejarían una franja de ~9 mm de alto

    QPrintPreviewDialog preview(&printer, this);
    preview.setWindowTitle(QObject::tr("Vista previa de la etiqueta"));
    connect(&preview, &QPrintPreviewDialog::paintRequested, this, [&](QPrinter *p) {
        QPainter painter(p);
        const qreal mm = p->resolution() / 25.4;
        painter.translate(2 * mm, 2 * mm);
        const QRectF area(0, 0, painter.window().width() - 4 * mm, painter.window().height() - 4 * mm);
        const qreal h = area.height();

        QFont font = painter.font();
        font.setBold(true);
        font.setPixelSize(qMax(1, int(h * 0.11)));
        painter.setFont(font);
        const QRectF titleRect(0, 0, area.width(), h * 0.2);
        painter.drawText(titleRect, Qt::AlignCenter, painter.fontMetrics().elidedText(title, Qt::ElideRight, int(area.width())));

        font.setPixelSize(qMax(1, int(h * 0.16)));
        painter.setFont(font);
        const QRectF priceRect(0, titleRect.bottom(), area.width(), h * 0.22);
        painter.drawText(priceRect, Qt::AlignCenter, price);

        // Escala entera de las barras para que ninguna barra cambie de grosor y el lector la lea.
        const QRectF codeArea(0, priceRect.bottom(), area.width(), h - priceRect.bottom());
        const qreal scale = qMin(codeArea.width() / barcodeImg.width(), codeArea.height() / barcodeImg.height());
        const qreal s = scale >= 1 ? std::floor(scale) : scale;
        const QSizeF size(barcodeImg.width() * s, barcodeImg.height() * s);
        painter.drawImage(QRectF(codeArea.center().x() - size.width() / 2, codeArea.top(), size.width(), size.height()), barcodeImg);
    });
    preview.exec();
}

void ProductManagementWidget::onToggleActive() {
    if (m_editingId <= 0) return;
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

void ProductManagementWidget::onRowSelected() {
    int row = m_table->currentRow();
    if (row < 0 || m_table->selectedItems().isEmpty()) return; // clearSelection() deja currentRow
    int id = m_table->item(row, 0)->text().toInt();
    auto productOpt = ProductRepository::findById(id);
    if (productOpt.has_value()) loadIntoForm(productOpt.value());
}

void ProductManagementWidget::refreshTable() {
    auto products = ProductRepository::all(false);
    const QString selected = m_categoryCombo->currentData().toString();
    while (m_categoryCombo->count() > 1) m_categoryCombo->removeItem(1);
    m_table->setRowCount(products.size());
    for (int i = 0; i < products.size(); ++i) {
        const auto &p = products[i];
        m_table->setItem(i, 0, new QTableWidgetItem(QString::number(p.id)));
        m_table->setItem(i, 1, new QTableWidgetItem(p.barcode));
        m_table->setItem(i, 2, new QTableWidgetItem(p.active ? p.title : p.title + QObject::tr(" (desactivado)")));
        m_table->setItem(i, 3, new QTableWidgetItem(p.category));
        m_table->setItem(i, 4, new QTableWidgetItem(p.soldByWeight ? QString::number(p.price * 1000, 'f', 2) + QObject::tr(" /kg")
                                                                   : QString::number(p.price, 'f', 2)));
        m_table->setItem(i, 5, new QTableWidgetItem(p.soldByWeight ? QObject::tr("Sí") : QObject::tr("No")));
        if (!p.category.isEmpty() && m_categoryCombo->findData(p.category) < 0)
            m_categoryCombo->addItem(p.category, p.category);
        for (const QString &name : p.custom.keys()) ensureCustomField(name);
    }
    setCategory(selected); // conserva también una recién creada con "+" que aún no se guarda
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

void ProductManagementWidget::ensureCustomField(const QString &name) {
    if (m_customEdits.contains(name)) return;
    auto *edit = new QLineEdit();
    m_customForm->addRow(name + ":", edit);
    m_customEdits.insert(name, edit);
}

void ProductManagementWidget::onAddCustomField() {
    const QString name = QInputDialog::getText(this, QObject::tr("Campo personalizado"),
                                               QObject::tr("Nombre del campo (ej. Marca, Proveedor).\nSe guarda al guardar el producto:")).trimmed();
    if (name.isEmpty()) return;
    if (ProductCsv::FieldNames.contains(name, Qt::CaseInsensitive)) {
        QMessageBox::warning(this, QObject::tr("Campo existente"), QObject::tr("Ese campo ya existe en todos los productos."));
        return;
    }
    ensureCustomField(name);
    m_customEdits[name]->setFocus();
}

void ProductManagementWidget::onRemoveCustomField() {
    if (m_customEdits.isEmpty()) return void(QMessageBox::information(this, QObject::tr("Eliminar campo"), QObject::tr("No hay campos personalizados.")));
    bool ok = false;
    const QString name = QInputDialog::getItem(this, QObject::tr("Eliminar campo"), QObject::tr("Campo a eliminar:"), m_customEdits.keys(), 0, false, &ok);
    if (!ok) return;
    if (QMessageBox::question(this, QObject::tr("Eliminar campo"),
                              QObject::tr("¿Eliminar el campo \"%1\" y su valor en TODOS los productos? No se puede deshacer.").arg(name))
        != QMessageBox::Yes)
        return;
    if (!ProductRepository::removeCustomField(name))
        return void(QMessageBox::critical(this, QObject::tr("Eliminar campo"), QObject::tr("No se pudo eliminar; no se cambió ningún producto.")));
    m_customForm->removeRow(m_customEdits.take(name)); // borra la etiqueta y el campo del formulario
}

void ProductManagementWidget::onExport() {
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

    // Cada columna del archivo va a un campo; las que no coinciden por nombre las asigna el usuario.
    QDialog dlg(this);
    dlg.setWindowTitle(QObject::tr("Asignar columnas"));
    auto *lay = new QVBoxLayout(&dlg);
    lay->addWidget(new QLabel(QObject::tr("Elige a qué campo va cada columna del archivo.\n"
                              "Si el código de barras ya existe, el producto se actualiza; si no, se crea.\n"
                              "El precio de productos por peso es por kg.")));
    auto *form = new QFormLayout();
    const QStringList custom = m_customEdits.keys();
    QVector<QComboBox *> combos;
    for (int c = 0; c < headers.size(); ++c) {
        const QString h = headers[c].trimmed();
        auto *cb = new QComboBox();
        cb->addItem(QObject::tr("(Ignorar)"));
        for (int i = 0; i < ProductCsv::FieldNames.size(); ++i) cb->addItem(ProductCsv::FieldNames[i], i);
        for (const QString &name : custom) cb->addItem(QObject::tr("Personalizado: ") + name, name);
        for (int i = 1; i < cb->count(); ++i) {
            const QVariant d = cb->itemData(i);
            const QString name = d.typeId() == QMetaType::QString ? d.toString() : ProductCsv::FieldNames[d.toInt()];
            if (name.compare(h, Qt::CaseInsensitive) == 0) cb->setCurrentIndex(i);
        }
        if (cb->currentIndex() == 0 && !h.isEmpty()) cb->addItem(QObject::tr("Nuevo campo personalizado: ") + h, h);
        form->addRow((h.isEmpty() ? QObject::tr("Columna %1").arg(c + 1) : h) + ":", cb);
        combos << cb;
    }
    lay->addLayout(form);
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
        if (t.typeId() == QMetaType::Int && t.toInt() == ProductCsv::Barcode) barcodeCol = c;
        if (t.typeId() == QMetaType::Int && t.toInt() == ProductCsv::Title) hasTitle = true;
    }
    if (barcodeCol < 0 && !hasTitle) {
        QMessageBox::warning(this, QObject::tr("Faltan columnas"), QObject::tr("Asigna al menos la columna de Título o la de Código de barras."));
        return;
    }

    DatabaseManager::instance().begin(); // miles de filas sin transacción tardan minutos en SQLite
    QSqlDatabase &db = DatabaseManager::instance().db();
    int created = 0, updated = 0;
    QStringList errors;
    for (int r = 0; r < rows.size(); ++r) {
        if (rows[r].join(QString()).trimmed().isEmpty()) continue;
        const QString barcode = barcodeCol >= 0 ? rows[r].value(barcodeCol).trimmed() : QString();
        const auto existing = barcode.isEmpty() ? std::optional<Product>() : ProductRepository::findByBarcode(barcode);
        Product p = existing.value_or(Product());
        QString err = ProductCsv::applyRow(p, rows[r], targets);
        // En PostgreSQL una fila fallida aborta toda la transacción: cada fila en su savepoint.
        QSqlQuery(db).exec("SAVEPOINT fila");
        if (err.isEmpty() && !(existing ? ProductRepository::update(p) : ProductRepository::create(p))) {
            err = QObject::tr("no se pudo guardar (¿código de barras repetido?)");
            QSqlQuery(db).exec("ROLLBACK TO SAVEPOINT fila");
        }
        QSqlQuery(db).exec("RELEASE SAVEPOINT fila");
        if (!err.isEmpty()) errors << QObject::tr("Fila %1: %2").arg(r + 2).arg(err);
        else if (existing) ++updated;
        else ++created;
    }
    DatabaseManager::instance().commit();
    refreshTable();
    onNew();

    QString msg = QObject::tr("Creados: %1\nActualizados: %2").arg(created).arg(updated);
    if (!errors.isEmpty())
        msg += QObject::tr("\n\nSe omitieron %1 filas:\n%2%3").arg(errors.size())
                   .arg(errors.mid(0, 15).join('\n'), errors.size() > 15 ? "\n…" : "");
    QMessageBox::information(this, QObject::tr("Importación terminada"), msg);
}

void ProductManagementWidget::onManageCategories() {
    QDialog dlg(this);
    dlg.setWindowTitle(QObject::tr("Categorías"));
    auto *lay = new QVBoxLayout(&dlg);
    auto *list = new QListWidget();
    auto fill = [list] { list->clear(); list->addItems(ProductRepository::categories()); };
    fill();
    lay->addWidget(list);
    auto *row = new QHBoxLayout();
    auto *renameBtn = new QPushButton(QObject::tr("Renombrar"));
    auto *deleteBtn = new QPushButton(Theme::icon("trash"), QObject::tr("Borrar"));
    auto *closeBtn = new QPushButton(QObject::tr("Cerrar"));
    row->addWidget(renameBtn);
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
        if (QMessageBox::question(&dlg, QObject::tr("Borrar categoría"),
                                  QObject::tr("¿Borrar \"%1\"? Sus productos quedan sin categoría.").arg(old)) != QMessageBox::Yes)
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
