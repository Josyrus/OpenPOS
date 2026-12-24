#pragma once
#include <QWidget>

// Configuración → Acerca de: versión, enlaces del proyecto, autor y créditos (CREDITOS.txt, embebido en los recursos).
class AboutWidget : public QWidget {
    Q_OBJECT
public:
    explicit AboutWidget(QWidget *parent = nullptr);

protected:
    void showEvent(QShowEvent *event) override;
};
