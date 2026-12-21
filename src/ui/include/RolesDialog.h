#pragma once
#include <QDialog>

class QListWidget;
class QLineEdit;
class QCheckBox;
class QLabel;
class QTimer;

// Roles personalizados (solo el administrador): nombre y permisos de cada uno.
class RolesDialog : public QDialog {
public:
    explicit RolesDialog(QWidget *parent = nullptr);

private:
    void reload(int selectId = -1);
    void showRole();
    void save();
    void remove();
    void flush(); // guarda ya si hay un cambio pendiente
    void done(int r) override;

    QListWidget *m_list;
    QLineEdit *m_name;
    QList<QPair<int, QCheckBox *>> m_perms;
    bool m_restaurant = false;
    QLabel *m_status;
    QTimer *m_autoSave;
    int m_currentId = -1; // rol en edición; -1 = nuevo, aún sin guardar
};
