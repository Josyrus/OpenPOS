#pragma once
#include <QWidget>

class QListWidget;

// Personajes con foto de "Adivina el personaje" (dueño y gerente): agregar, editar y eliminar.
class CharactersWidget : public QWidget {
    Q_OBJECT
public:
    explicit CharactersWidget(QWidget *parent = nullptr);

private:
    void refresh();
    void edit(int id, const QString &name); // id -1 = nuevo

    QListWidget *m_list;
};
