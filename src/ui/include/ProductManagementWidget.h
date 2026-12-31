#pragma once
#include <QWidget>
#include "../models/Product.h"
#include <QMap>

class QLineEdit;
class QTextEdit;
class QDoubleSpinBox;
class QSpinBox;
class QCheckBox;
class QTableWidget;
class QLabel;
class QPushButton;
class QToolButton;
class QComboBox;
class QFormLayout;
class QVBoxLayout;

class ProductManagementWidget : public QWidget {
    Q_OBJECT
public:
    explicit ProductManagementWidget(QWidget *parent = nullptr);
    void importFile(const QString &path); // columnas, resumen y guardar; el permiso lo pide quien llama

private slots:
    void onSave();
    void onNew();
    void onRowSelected();
    void onChooseImage();
    void onPrintLabel();
    void onPrintLabels();
    void refreshTable();
    void onNewCategory();
    void onManageCategories();
    void fillSuppliers(); // conserva el elegido
    void onNewSupplier();
    void onAssignSupplier(); // a los marcados
    void onAddCustomField();
    void removeCustomField(const QString &name);   // con confirmación: lo borra de todos los productos
    void changeCustomFieldType(const QString &name, const QString &type); // convierte los valores guardados
    void renameCustomField(const QString &name, const QString &to); // to viene de editar la etiqueta del campo
    void onImport();
    void onExport();
    void onToggleActive();
    void onDelete();
    void onDeleteMarked(); // los de la casilla; los que tienen historial se pueden desactivar
    void onModel3d();
    void onMoveStock(bool out);

protected:
    void showEvent(QShowEvent *event) override;

private:
    void reload(); // la tabla y, si no tiene cambios sin guardar, el producto abierto
    void loadIntoForm(const Product &p);
    Product formToProduct() const;
    QVariantList formState() const; // todo lo capturado, para saber si cambió desde m_loaded
    void selectEditing();           // resalta en la tabla el producto del formulario, sin volver a cargarlo
    void updateMarkedButtons();
    bool markSelected(); // marca las casillas de las filas elegidas
    void openSelected(); // la fila actual, en el formulario
    void filterTable();  // deja a la vista lo que coincide con m_search
    void closeForm();    // vacío y escondido: la tabla usa toda la ventana
    bool confirmDiscard(); // false = hay cambios sin guardar y se queda con ellos
    void updateMode(); // ajusta textos según se cree o edite; con varios marcados esconde el formulario
    void showImage();  // vista previa de m_image
    void setCategory(const QString &name); // la agrega a la lista si es nueva
    void ensureCustomField(const QString &name, int at = -1); // at: renglón del formulario; -1 = al final
    void addWholesaleRow(double from, double price); // en piezas o kg, y precio por pieza o por kg
    void clearWholesaleRows();
    SaleUnit formUnit() const;   // cómo se vende, según el formulario
    void updateWholesaleUnits(); // piezas, kg o litros, según formUnit
    // Compuestos: una fila = producto, precio, cantidad (kg si es a granel), subtotal y ×; el precio se calcula.
    void addComponentRow(int productId, double quantity);
    void addSearchedComponent(); // Enter en el buscador: código exacto o el único nombre que coincide
    QVector<ProductComponent> formComponents() const;
    const Product *componentChoice(int id) const;
    void updateCompositePrice();

    QLineEdit *m_barcodeEdit;
    QLineEdit *m_titleEdit;
    QTextEdit *m_descriptionEdit;
    QComboBox *m_categoryCombo;
    QComboBox *m_supplierCombo; // su id; -1 = sin proveedor
    QFormLayout *m_customForm;
    QMap<QString, QWidget *> m_customEdits;  // campos personalizados por nombre; el control depende del tipo
    QMap<QString, QString> m_customTypes;    // nombre -> tipo (ProductCsv::CustomTypes); sin tipo = texto
    QMap<QString, QWidget *> m_customRows;   // renglón de cada campo: control, botón de tipo y ×
    QDoubleSpinBox *m_priceSpin;
    QDoubleSpinBox *m_costSpin;
    QComboBox *m_unitCombo; // SaleUnit
    struct WholesaleRow { QWidget *widget; QDoubleSpinBox *from, *price; };
    QVector<WholesaleRow> m_wholesaleRows; // sin límite: uno por precio de mayoreo
    QVBoxLayout *m_wholesaleLayout;
    QCheckBox *m_trackStockCheck;
    QDoubleSpinBox *m_stockSpin;
    QDoubleSpinBox *m_minStockSpin;
    QCheckBox *m_expiresCheck;
    QSpinBox *m_expiryDaysSpin; // con cuántos días de anticipación avisar
    QCheckBox *m_warrantyCheck;
    QSpinBox *m_warrantyDaysSpin;
    QCheckBox *m_compositeSwitch;
    QWidget *m_compositePanel;          // buscador, tabla y suma; solo con el switch encendido
    QLineEdit *m_componentSearch;
    QLabel *m_componentSumLabel;
    QLabel *m_compositePriceLabel;
    QTableWidget *m_componentTable;
    QDoubleSpinBox *m_extraSpin;
    QVector<Product> m_componentChoices; // activos que pueden ser componente (sin imagen)
    QLabel *m_imagePreview;
    QByteArray m_image; // copia de la imagen que se guarda en la BD

    QLineEdit *m_search;
    QTableWidget *m_table;
    int m_editingId = -1;
    double m_loadedStock = 0; // existencias que mostró el formulario al cargar: si no se tocan, guardar no las pisa
    QLabel *m_modeLabel;
    QWidget *m_formPanel;      // el mismo para crear y editar; escondido mientras no se usa
    bool m_formAside = false;  // escondido solo porque hay varios marcados: vuelve con lo que tenía
    QToolButton *m_moreToggle; // pliega lo que pocos productos usan
    QPushButton *m_printLabelBtn;
    QPushButton *m_saveBtn;
    QPushButton *m_newBarcodeBtn;
    QPushButton *m_labelsBtn;
    QVariantList m_loaded;     // formState() al cargar el producto o vaciar el formulario
    bool m_boxToggled = false; // el clic en curso solo marcó o desmarcó una casilla
    QSet<int> m_markedIds; // productos con la casilla marcada: para etiquetas o eliminarlos
    QSet<int> m_rangeIds;  // las filas elegidas la última vez: con Mayús o Ctrl solo se cambia la diferencia
    QPushButton *m_deleteMarkedBtn;
    QPushButton *m_deleteBtn;
    QPushButton *m_activeBtn;
    bool m_editingActive = true;
};
