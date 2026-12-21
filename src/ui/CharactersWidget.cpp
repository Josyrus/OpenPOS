#include "include/Theme.h"
#include "include/CharactersWidget.h"
#include "../services/include/SessionManager.h"
#include "../database/include/ProductRepository.h"
#include "../database/include/RestaurantRepository.h"
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QVBoxLayout>

CharactersWidget::CharactersWidget(QWidget *parent) : QWidget(parent) {
    auto *layout = new QVBoxLayout(this);
    auto *title = new QLabel(QObject::tr("Personajes del juego"));
    QFont f = title->font(); f.setBold(true); f.setPointSize(13); title->setFont(f);
    layout->addWidget(title);
    auto *help = new QLabel(QObject::tr("Personajes de \"Adivina el personaje\" en el menú de clientes. Con al menos uno, el juego usa "
                                    "estos en lugar de los dibujados. Elige fotos que se distingan (lentes, cabello, sombrero…) "
                                    "para que se puedan hacer preguntas. Máximo %1.").arg(RestaurantRepository::MaxCharacters));
    help->setWordWrap(true);
    layout->addWidget(help);

    m_list = new QListWidget();
    m_list->setViewMode(QListView::IconMode);
    m_list->setIconSize(QSize(96, 96));
    m_list->setGridSize(QSize(130, 140));
    m_list->setResizeMode(QListView::Adjust);
    m_list->setMovement(QListView::Static);
    m_list->setAccessibleName(QObject::tr("Personajes"));
    layout->addWidget(m_list, 1);

    auto *row = new QHBoxLayout();
    auto *add = new QPushButton(Theme::icon("plus"), QObject::tr("Agregar personaje"));
    auto *editBtn = new QPushButton(QObject::tr("Editar"));
    auto *remove = new QPushButton(Theme::icon("trash"), QObject::tr("Eliminar"));
    row->addWidget(add);
    row->addWidget(editBtn);
    Theme::makeDelete(remove, this);
    row->addWidget(remove);
    row->addStretch();
    layout->addLayout(row);

    connect(add, &QPushButton::clicked, this, [this] { edit(-1, QString()); });
    auto editSelected = [this] {
        if (QListWidgetItem *item = m_list->currentItem()) edit(item->data(Qt::UserRole).toInt(), item->text());
    };
    connect(editBtn, &QPushButton::clicked, this, editSelected);
    connect(m_list, &QListWidget::itemDoubleClicked, this, editSelected);
    connect(remove, &QPushButton::clicked, this, [this] {
        QListWidgetItem *item = m_list->currentItem();
        if (!item || !Theme::confirmDelete(this, QObject::tr("Eliminar"), QObject::tr("¿Eliminar a %1 del juego?").arg(item->text()))) return;
        if (!RestaurantRepository::removeCharacter(item->data(Qt::UserRole).toInt(), SessionManager::instance().currentUser()))
            QMessageBox::critical(this, QObject::tr("Eliminar"), QObject::tr("No se pudo eliminar."));
        refresh();
    });
    refresh();
}

void CharactersWidget::refresh() {
    m_list->clear();
    for (const GameCharacter &g : RestaurantRepository::characters()) {
        QPixmap photo;
        photo.loadFromData(RestaurantRepository::characterPhoto(g.id));
        auto *item = new QListWidgetItem(QIcon(photo), g.name);
        item->setData(Qt::UserRole, g.id);
        m_list->addItem(item);
    }
}

void CharactersWidget::edit(int id, const QString &name) {
    QDialog dlg(this);
    dlg.setWindowTitle(id < 0 ? QObject::tr("Nuevo personaje") : QObject::tr("Editar personaje"));
    auto *form = new QFormLayout(&dlg);
    auto *nameEdit = new QLineEdit(name);
    nameEdit->setMaxLength(30);
    auto *preview = new QLabel(id < 0 ? QObject::tr("Sin foto") : QString());
    preview->setFixedSize(140, 140);
    preview->setAlignment(Qt::AlignCenter);
    preview->setObjectName("imagePreview");
    if (id >= 0) {
        QPixmap current;
        current.loadFromData(RestaurantRepository::characterPhoto(id));
        preview->setPixmap(current.scaled(140, 140, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    }
    auto *choose = new QPushButton(Theme::icon("photo"), QObject::tr("Elegir foto…"));
    QByteArray photo; // vacía al editar = se queda la que tenía
    connect(choose, &QPushButton::clicked, &dlg, [&] {
        const QString path = QFileDialog::getOpenFileName(&dlg, QObject::tr("Foto del personaje"), QString(), QObject::tr("Imágenes (*.png *.jpg *.jpeg *.webp *.bmp)"));
        if (path.isEmpty()) return;
        QImage img(path);
        if (img.isNull()) return void(QMessageBox::warning(&dlg, QObject::tr("Foto"), QObject::tr("No es una imagen válida.")));
        photo = ProductRepository::encodeImage(img); // reducida a 400 px: la descarga cada teléfono
        preview->setPixmap(QPixmap::fromImage(img).scaled(140, 140, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    });
    form->addRow(QObject::tr("Nombre:"), nameEdit);
    form->addRow(preview, choose);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, [&] {
        const QString error = RestaurantRepository::saveCharacter(id, nameEdit->text(), photo);
        if (error.isEmpty()) dlg.accept();
        else QMessageBox::warning(&dlg, QObject::tr("Personaje"), error); // el diálogo sigue abierto: no se pierde lo escrito
    });
    form->addRow(buttons);
    if (dlg.exec() == QDialog::Accepted) refresh();
}
