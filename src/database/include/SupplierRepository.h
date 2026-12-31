#pragma once
#include "../models/Supplier.h"
#include "../models/User.h"
#include <QSet>
#include <QVector>

class SupplierRepository {
public:
    static QVector<Supplier> all(); // por nombre
    static bool save(Supplier &s, QString *error); // id < 0 = nuevo; no admite dos con el mismo nombre
    static bool remove(int id, const User &by); // sus productos quedan sin proveedor
    static bool assign(const QSet<int> &productIds, int supplierId); // -1 = quitarles el proveedor; todo o nada
};
