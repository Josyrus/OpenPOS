#include "include/Theme.h"
#include "include/PromptsWidget.h"
#include "../services/include/SessionManager.h"
#include "../database/include/RestaurantRepository.h"
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

PromptsWidget::PromptsWidget(QWidget *parent) : QWidget(parent) {
    auto *layout = new QVBoxLayout(this);
    auto *help = new QLabel("Frases del juego \"Verdad o reto\" del menú de clientes. Si no hay ninguna verdad (o ningún reto), "
                            "el juego usa las que trae de fábrica. Que sean para todo público: las ve toda la mesa.");
    help->setWordWrap(true);
    layout->addWidget(help);
    auto *columns = new QHBoxLayout();
    for (const auto &[kind, title] : {std::pair{"verdad", "Verdades"}, std::pair{"reto", "Retos"}}) {
        auto *col = new QVBoxLayout();
        auto *label = new QLabel(QString("<b>%1</b>").arg(title));
        auto *list = new QListWidget();
        list->setWordWrap(true);
        list->setAccessibleName(title);
        (QString(kind) == "verdad" ? m_truths : m_dares) = list;
        auto *row = new QHBoxLayout();
        auto *add = new QPushButton(Theme::icon("plus"), "Agregar");
        auto *editBtn = new QPushButton("Editar");
        auto *remove = new QPushButton(Theme::icon("trash"), "Eliminar");
        row->addWidget(add);
        row->addWidget(editBtn);
        row->addWidget(remove);
        row->addStretch();
        col->addWidget(label);
        col->addWidget(list, 1);
        col->addLayout(row);
        columns->addLayout(col, 1);
        const QString k = kind;
        connect(add, &QPushButton::clicked, this, [this, k, list] { edit(k, list, true); });
        connect(editBtn, &QPushButton::clicked, this, [this, k, list] { edit(k, list, false); });
        connect(list, &QListWidget::itemDoubleClicked, this, [this, k, list] { edit(k, list, false); });
        connect(remove, &QPushButton::clicked, this, [this, list] {
            QListWidgetItem *item = list->currentItem();
            if (!item || QMessageBox::question(this, "Eliminar", QString("¿Eliminar \"%1\"?").arg(item->text())) != QMessageBox::Yes) return;
            if (!RestaurantRepository::removePrompt(item->data(Qt::UserRole).toInt(), SessionManager::instance().currentUser())) QMessageBox::critical(this, "Eliminar", "No se pudo eliminar.");
            refresh();
        });
    }
    layout->addLayout(columns, 1);
    refresh();
}

void PromptsWidget::refresh() {
    m_truths->clear();
    m_dares->clear();
    for (const GamePrompt &p : RestaurantRepository::prompts()) {
        auto *item = new QListWidgetItem(p.text, p.kind == "verdad" ? m_truths : m_dares);
        item->setData(Qt::UserRole, p.id);
    }
}

void PromptsWidget::edit(const QString &kind, QListWidget *list, bool add) {
    QListWidgetItem *item = add ? nullptr : list->currentItem();
    if (!add && !item) return;
    QString text = item ? item->text() : QString();
    const QString title = kind == "verdad" ? (add ? "Nueva verdad" : "Editar verdad") : (add ? "Nuevo reto" : "Editar reto");
    for (;;) { // si hay un error, vuelve a pedirla con lo escrito
        bool ok = false;
        text = QInputDialog::getText(this, title, kind == "verdad" ? "Pregunta (hasta 200 letras):" : "Reto (hasta 200 letras):",
                                     QLineEdit::Normal, text, &ok);
        if (!ok) return;
        const QString error = RestaurantRepository::savePrompt(item ? item->data(Qt::UserRole).toInt() : -1, kind, text);
        if (error.isEmpty()) break;
        QMessageBox::warning(this, title, error);
    }
    refresh();
}
