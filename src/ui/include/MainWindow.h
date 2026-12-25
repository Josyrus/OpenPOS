#pragma once
#include <QMainWindow>

class QListWidget;
class QStackedWidget;
class QFrame;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);

protected:
    void closeEvent(QCloseEvent *event) override; // confirma antes de cerrar (✕, Alt+F4)

private:
    void buildNavigationForRole();
    void addTables();
    void addOrders();
    void switchUser();
    void addSection(const QString &icon, const QString &label, QWidget *widget);

    QListWidget *m_nav;
    QStackedWidget *m_stack;
};
