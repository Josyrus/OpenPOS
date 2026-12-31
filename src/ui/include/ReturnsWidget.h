#pragma once
#include <QWidget>
#include <QSet>
#include <optional>
#include "../../models/Sale.h"

class QLineEdit;
class QDoubleSpinBox;
class QTableWidget;
class QLabel;
class QComboBox;
class QButtonGroup;
class QPushButton;

// Devoluciones: a la izquierda se registra (venta → productos a devolver, tipo, destino, reembolso y motivo);
// a la derecha, lo de hoy y el historial con filtros.
class ReturnsWidget : public QWidget {
    Q_OBJECT
public:
    explicit ReturnsWidget(QWidget *parent = nullptr);

protected:
    void showEvent(QShowEvent *event) override;

private:
    // Un producto de la venta (sus renglones sumados), con lo que aún se puede devolver.
    struct Line {
        int productId;
        QString title;
        double sold = 0, available = 0; // piezas o gramos
        SaleUnit byWeight = ByPiece;
        int lotId = -1; // el último que se escaneó con etiqueta de lote
        QDoubleSpinBox *spin = nullptr; // a devolver (kg o litros si es a granel)
    };
    void searchSale(const QSet<int> &checked = {}); // los marcados ya salen elegidos
    void openSaleSearch();
    void scanProduct();
    void setWhole(bool on);
    // Lo marcado, listo para previewReturn/createReturn; sin los que ya entran por la promoción NxM de otro.
    // false y el motivo si alguno no se puede devolver.
    bool plan(QVector<ReturnRecord> *returns, QVector<QVector<ReturnRecord>> *rows, QString *error) const;
    void updateAmount();
    void syncReasons(); // muestra solo los motivos que van con el destino elegido
    void registerReturn();
    void clearForm();
    void refreshHistory();

    std::optional<Sale> m_sale;
    QVector<Line> m_lines;

    QLineEdit *m_saleIdEdit;
    QLabel *m_saleInfo;
    QPushButton *m_wholeBtn; // cancelar el ticket: se devuelve todo lo que queda, de una vez
    QLineEdit *m_barcodeEdit;
    QTableWidget *m_itemsTable;
    QButtonGroup *m_typeGroup;   // id 1 = falla, 0 = política de la tienda
    QButtonGroup *m_destGroup;   // id 1 = reingresa a stock, 0 = merma
    QComboBox *m_methodCombo;
    QButtonGroup *m_reasonGroup;
    QLineEdit *m_reasonEdit;
    QLabel *m_amountLabel;
    QLabel *m_amountError;
    QPushButton *m_registerBtn;

    QLabel *m_todayCount;
    QLabel *m_todayAmount;
    QLabel *m_pendingCount;
    QLineEdit *m_searchEdit;
    QComboBox *m_filterCombo;
    QComboBox *m_rangeCombo;
    QTableWidget *m_historyTable;
};
