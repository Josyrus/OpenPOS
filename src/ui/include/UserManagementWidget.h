#pragma once
#include <QWidget>

class QLineEdit;
class QComboBox;
class QTableWidget;

class UserManagementWidget : public QWidget {
    Q_OBJECT
public:
    explicit UserManagementWidget(QWidget *parent = nullptr);

private slots:
    void onCreate();
    void onToggleActive();
    void onResetPassword();
    void onDelete();
    void onPhoto();
    void refreshTable();

private:
    QLineEdit *m_usernameEdit;
    QLineEdit *m_fullNameEdit;
    QLineEdit *m_passwordEdit;
    QComboBox *m_roleCombo;
    QTableWidget *m_table;
};
