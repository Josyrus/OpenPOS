#pragma once
#include <QWidget>
#include "../../models/User.h"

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
    void onChangeRole();
    void refreshTable();

private:
    static constexpr int AdminRole = -100; // en las listas de roles: el administrador (no es un rol personalizado)
    void fillRoles(QComboBox *combo);
    bool applyRole(User &u, int roleId);

    QLineEdit *m_usernameEdit;
    QLineEdit *m_fullNameEdit;
    QLineEdit *m_passwordEdit;
    QComboBox *m_roleCombo;
    QTableWidget *m_table;
};
