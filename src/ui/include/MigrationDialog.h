#pragma once
#include <QString>

class QWidget;

// Pasos para sacar los productos de eleventa o Soft Restaurant, y elegir el CSV o ZIP que resulta. Vacío = canceló.
QString chooseMigrationFile(QWidget *parent);
// Si el ZIP de Soft Restaurant trae ventas, las importa (pregunta antes) y avisa. false = trae productos: no hizo nada.
bool importSoftSales(QWidget *parent, const QString &path);
