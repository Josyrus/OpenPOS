#pragma once
#include <QIcon>
#include <QMainWindow>

class QListWidget;
class QStackedWidget;
class QHBoxLayout;
class QLabel;
class QPushButton;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    void importProducts(const QString &csv); // el archivo elegido en la bienvenida o en Configuración, en la sección Productos

protected:
    void closeEvent(QCloseEvent *event) override; // confirma antes de cerrar (✕, Alt+F4)
    void changeEvent(QEvent *event) override;

private:
    void buildNavigationForRole();
    void arrangeNav(); // arriba o a un lado, según Configuración
    void addTables();
    void addOrders();
    void switchUser();
    void checkSession(); // si desactivaron a quien está en la caja, pide que entre otro
    void applyMode(); // tienda o restaurante: si cambió en Configuración, rehace la ventana
    MainWindow *reopen(); // otra ventana en lugar de esta
    void addSection(const QString &icon, const QString &label, QWidget *widget);

    QListWidget *m_nav;
    QStackedWidget *m_stack;
    QHBoxLayout *m_topLayout;
    QHBoxLayout *m_body;
    QPushButton *m_navToggle;
    QLabel *m_logo = nullptr;
    QIcon m_logoIcon;
    bool m_restaurant; // con qué modo se armó esta ventana
};
