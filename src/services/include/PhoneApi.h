#pragma once
#include "ScannerServer.h"
#include "../models/Restaurant.h"

// Lo que la app del teléfono hace además de mandar códigos a Ventas.
// El teléfono inicia sesión con su usuario del POS, y solo puede actuar si es el mismo que tiene la sesión
// abierta en esta computadora: así nadie escanea, devuelve o suma inventario a nombre de otro.
// Todas las rutas (salvo /login) llevan t=<token de /login>.
//   POST /login                  cuerpo user=&pass= (formulario); responde {"token","user"}
//   POST /logout                 olvida el token
//   GET  /session                {"user"} si coincide con la sesión de la computadora
//   GET  /product?code=          datos del producto (JSON)
//   POST /stock?code=&qty=       suma existencias y deja registro (cualquier rol)
//   POST /return?code=&qty=&reason=&sale=&type=   devolución, igual que la pantalla Devoluciones (sale obligatorio;
//                                                  type=politica sin falla, si no por falla)
//   POST /photo?code=            cuerpo = imagen; solo gerente o admin
// Modo restaurante: cada mesero usa su propio teléfono sin estar en la computadora, así que /session, /search
// y las rutas de mesa solo piden un token válido (y las de mesa, permiso de vender, de mesas o de cocina). Actúan a nombre de quien inició sesión en ese teléfono.
//   GET  /menu                   [{"code","title","price","category","thumb"}] lo que se puede pedir en mesa
//   GET  /mesas                  [{"id","name","seats","status","waiter","guests","total","mine","joinedTo","joinedToName"}]
//   Una mesa juntada (joinedTo >= 0) se atiende con la cuenta de la otra: las rutas de abajo usan esa.
//   GET  /mesa?id=               la mesa y sus "items" [{"title","qty","price","note"}]
//   POST /mesa/abrir?id=&guests= la mesa libre queda a cargo de quien la abre; avisa a cocina
//   POST /mesa/pedido?id=        cuerpo [{"code","qty","note"}]; se guarda y se imprime la comanda
//   POST /mesa/cuenta?id=        la mesa pide la cuenta (verde en el POS)
//   GET /mesa también trae "requests" [{"id","kind","note","lines"}]: lo que pidió el cliente desde el menú web.
//   POST /mesa/atender?id=&req=&ok=  preorden con ok=1: confirmada, va a cocina; si no, solo se marca atendida
// Pedir o pedir la cuenta: solo el mesero de la mesa, o un gerente/admin.
// Cocinero (solo en restaurante): ve /mesas ("kitchenPending" = platillos sin terminar) y las rutas de cocina; nada más.
//   GET  /cocina?id=             la mesa y todo lo pedido "items" [{"id","title","qty","note","done"}]
//   POST /cocina/listo?id=&item= marca el platillo terminado (cocinero, gerente o admin); se queda en el ticket
namespace PhoneApi {
// Imprime la comanda; la pone la ventana principal (las pruebas no imprimen). Devuelve si se imprimió.
void setKitchenPrinter(std::function<bool(const DiningTable &, const QVector<TableItem> &)> print);
// Antes de cualquier ruta: 401 sin sesión válida (o si ya cambió su contraseña), 409 si quien está en la computadora es otra persona.
std::optional<ScannerServer::Reply> guard(const QString &path, const QUrlQuery &query);
ScannerServer::Reply handle(const QString &method, const QString &path, const QUrlQuery &query, const QByteArray &body);
}
