#pragma once
class QWidget;

// Elige dónde viven los datos: solo esta computadora (SQLite) o la base central que comparten las cajas.
// Devuelve true si se guardó un cambio; se aplica al volver a abrir OpenPOS.
bool editDatabaseConnection(QWidget *parent);
