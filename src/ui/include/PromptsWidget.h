#pragma once
#include <QWidget>

class QListWidget;

// Frases de "Verdad o reto" (dueño y gerente): agregar, editar y eliminar verdades y retos.
class PromptsWidget : public QWidget {
    Q_OBJECT
public:
    explicit PromptsWidget(QWidget *parent = nullptr);

private:
    void refresh();
    void edit(const QString &kind, QListWidget *list, bool add);

    QListWidget *m_truths;
    QListWidget *m_dares;
};
