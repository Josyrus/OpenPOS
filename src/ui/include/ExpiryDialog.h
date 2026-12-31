#pragma once

class QWidget;

// Lotes por fecha de caducidad: qué vence pronto, ponerle fecha a lo que no tiene, corregir un lote o darlo de baja.
void showExpirations(QWidget *parent);
// Una vez al día: por Telegram al administrador, y en pantalla a quien administra productos. Se puede llamar seguido.
void checkExpirations();
