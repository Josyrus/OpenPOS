#pragma once
#include <QWidget>
#include "../models/Product.h"
#include <QMap>

class QLineEdit;
class QTextEdit;
class QDoubleSpinBox;
class QCheckBox;
class QTableWidget;
class QLabel;
class QPushButton;
class QComboBox;
class QFormLayout;

class ProductManagementWidget : public QWidget {
    Q_OBJECT
public:
    explicit ProductManagementWidget(QWidget *parent = nullptr);

private slots:
    void onSave();
    void onNew();
    void onRowSelected();
    void onChooseImage();
    void onPrintLabel();
    void refreshTable();
    void onNewCategory();
    void onManageCategories();
    void onAddCustomField();
    void onRemoveCustomField();
    void onImport();
    void onExport();
    void onToggleActive();
    void onModel3d();

private:
    void loadIntoForm(const Product &p);
    Product formToProduct() const;
    void updateMode(); // ajusta textos según se cree o edite
    void showImage();  // vista previa de m_image
    void setCategory(const QString &name); // la agrega a la lista si es nueva
    void ensureCustomField(const QString &name);

    QLineEdit *m_barcodeEdit;
    QLineEdit *m_titleEdit;
    QTextEdit *m_descriptionEdit;
    QComboBox *m_categoryCombo;
    QFormLayout *m_customForm;
    QMap<QString, QLineEdit *> m_customEdits; // campos personalizados por nombre
    QDoubleSpinBox *m_priceSpin;
    QCheckBox *m_soldByWeightCheck;
    QCheckBox *m_trackStockCheck;
    QDoubleSpinBox *m_stockSpin;
    QLabel *m_imagePreview;
    QByteArray m_image; // copia de la imagen que se guarda en la BD

    QTableWidget *m_table;
    int m_editingId = -1;
    QLabel *m_modeLabel;
    QPushButton *m_newBtn;
    QPushButton *m_saveBtn;
    QPushButton *m_activeBtn;
    bool m_editingActive = true;
};
