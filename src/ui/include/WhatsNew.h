#pragma once
class QWidget;

// Pantallas de novedades tras actualizar. Lo que se cuenta de cada versión está en la lista News de WhatsNew.cpp.
namespace WhatsNew {
// Al entrar: muestra lo que cambió desde la última versión usada en esta computadora, una sola vez. Con la instalación
// recién hecha (firstRun) no hay nada que comparar: solo anota la versión.
void showIfUpdated(QWidget *parent, bool firstRun);
void showAll(QWidget *parent); // Acerca de → Ver novedades
} // namespace WhatsNew
