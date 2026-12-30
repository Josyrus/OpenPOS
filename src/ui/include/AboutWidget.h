#pragma once
#include <QWidget>

class QLabel;

// Configuración → Acerca de: versión, enlaces del proyecto, autor y créditos (CREDITOS.txt, embebido en los recursos).
class AboutWidget : public QWidget {
    Q_OBJECT
public:
    explicit AboutWidget(QWidget *parent = nullptr);

protected:
    void showEvent(QShowEvent *event) override;
    void changeEvent(QEvent *event) override; // el logo, con el acento del tema

private:
    QLabel *m_logo = nullptr;
};
