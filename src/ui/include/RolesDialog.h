#pragma once
#include <QDialog>
#include <QHash>

class QListWidget;
class QLineEdit;
class QCheckBox;
class QLabel;
class QPushButton;
class QToolButton;
class QTimer;

// Roles personalizados: nombre y permisos de cada uno. El administrador, o quien tenga Perm::Roles (con menos permisos que él).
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
    QList<QPair<qint64, QCheckBox *>> m_perms;
    QHash<qint64, QToolButton *> m_locks; // candado de cada permiso que lo admite
    QHash<qint64, bool> m_grantable; // casillas que el usuario actual puede marcar
    qint64 m_hidden = 0;             // permisos sin casilla (solo restaurante): se conservan al guardar
    QPushButton *m_removeBtn;
    bool m_restaurant = false;
    QLabel *m_status;
    QTimer *m_autoSave;
    int m_currentId = -1; // rol en edición; -1 = nuevo, aún sin guardar
};
