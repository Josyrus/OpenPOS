#include "include/SupplierRepository.h"
#include "include/DatabaseManager.h"
#include <QObject>
#include <QSqlQuery>
#include <QVariant>
#include <algorithm>

QVector<Supplier> SupplierRepository::all() {
    QVector<Supplier> result;
    QSqlQuery q("SELECT id, name, phone, notes, (SELECT COUNT(*) FROM products p WHERE p.supplier_id = suppliers.id AND p.active = TRUE) FROM suppliers",
                DatabaseManager::instance().db());
    while (q.next()) result.append({q.value(0).toInt(), q.value(1).toString(), q.value(2).toString(), q.value(3).toString(), q.value(4).toInt()});
    std::sort(result.begin(), result.end(), [](const Supplier &a, const Supplier &b) { return a.name.localeAwareCompare(b.name) < 0; });
    return result;
}

bool SupplierRepository::save(Supplier &s, QString *error) {
    s.name = s.name.simplified();
    *error = QObject::tr("suppliers_name_required");
    if (s.name.isEmpty()) return false;
    *error = QObject::tr("suppliers_name_taken").arg(s.name);
    for (const Supplier &other : all())
        if (other.id != s.id && other.name.compare(s.name, Qt::CaseInsensitive) == 0) return false;
    *error = QObject::tr("suppliers_could_not_save");
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare(s.id < 0 ? "INSERT INTO suppliers (name, phone, notes) VALUES (:n, :p, :o) RETURNING id"
                       : "UPDATE suppliers SET name = :n, phone = :p, notes = :o WHERE id = :id");
    q.bindValue(":n", s.name);
    q.bindValue(":p", s.phone.isNull() ? QString("") : s.phone); // QString nula = NULL, y la columna es NOT NULL
    q.bindValue(":o", s.notes.isNull() ? QString("") : s.notes);
    if (s.id >= 0) {
        q.bindValue(":id", s.id);
        return q.exec() && q.numRowsAffected() == 1;
    }
    s.id = DatabaseManager::insertReturningId(q);
    return s.id >= 0;
}

bool SupplierRepository::remove(int id, const User &by) {
    return DatabaseManager::instance().removeLogged("suppliers", "name", id, by, {"UPDATE products SET supplier_id = NULL WHERE supplier_id = ?"});
}

bool SupplierRepository::assign(const QSet<int> &productIds, int supplierId) {
    auto &mgr = DatabaseManager::instance();
    if (!mgr.begin()) return false;
    QSqlQuery q(mgr.db());
    q.prepare("UPDATE products SET supplier_id = ? WHERE id = ?");
    for (int id : productIds) {
        q.addBindValue(supplierId > 0 ? QVariant(supplierId) : QVariant(QMetaType::fromType<int>()));
        q.addBindValue(id);
        if (q.exec()) continue;
        mgr.rollback();
        return false;
    }
    q.finish();
    return mgr.commit();
}
