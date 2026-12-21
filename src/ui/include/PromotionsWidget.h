#pragma once
#include <QWidget>
#include <QVector>
#include "../models/Promotion.h"

class QLineEdit;
class QComboBox;
class QDoubleSpinBox;
class QSpinBox;
class QDateEdit;
class QCheckBox;
class QTableWidget;
class QLabel;
class QFormLayout;
class QHBoxLayout;

// Promociones automáticas (por producto o categoría, % o NxM, con vigencia) y vales de despensa de un solo uso.
// Gerente y admin.
class PromotionsWidget : public QWidget {
    Q_OBJECT
public:
    explicit PromotionsWidget(QWidget *parent = nullptr);

protected:
    void showEvent(QShowEvent *event) override; // productos y categorías pudieron cambiar

private:
    QWidget *buildPromotionsPage();
    QWidget *buildVouchersPage();
    void clearForm();
    void updateKind();
    void refreshPromotions();
    void refreshVouchers();
    int typedProduct() const; // id del producto escrito o escaneado, -1 si no hay uno solo
    QString productText(int id) const;
    void onSave();
    void onDelete();
    void onCreateVouchers();
    void onReprint();

    QLabel *m_modeLabel;
    QFormLayout *m_promoForm;
    QHBoxLayout *m_nxmRow;
    QLineEdit *m_nameEdit;
    QComboBox *m_targetCombo;   // producto o categoría
    QLineEdit *m_productSearch; // busca el producto por nombre o código
    QComboBox *m_categoryCombo;
    QComboBox *m_kindCombo;
    QDoubleSpinBox *m_percentSpin;
    QSpinBox *m_buySpin;
    QSpinBox *m_paySpin;
    QDateEdit *m_startEdit;
    QDateEdit *m_endEdit;
    QTableWidget *m_promoTable;
    QVector<Promotion> m_promotions;
    int m_editingId = -1;

    QSpinBox *m_countSpin;
    QComboBox *m_voucherKindCombo;
    QDoubleSpinBox *m_valueSpin;
    QCheckBox *m_stackableCheck;
    QTableWidget *m_voucherTable;
    QVector<Voucher> m_vouchers;
};
