#include "include/StoreConfigRepository.h"
#include "include/DatabaseManager.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QSqlQuery>
#include <QDebug>
#include <QSqlError>

StoreConfig StoreConfigRepository::load() {
    StoreConfig cfg;
    QSqlQuery q("SELECT * FROM store_config WHERE id = 1", DatabaseManager::instance().readDb());
    if (q.next()) {
        cfg.storeName = q.value("store_name").toString();
        cfg.taxId = q.value("tax_id").toString();
        cfg.address = q.value("address").toString();
        cfg.contactInfo = q.value("contact_info").toString();
        cfg.ticketDescription = q.value("ticket_description").toString();
        cfg.logoPath = q.value("logo_path").toString();
        cfg.logoCorner = q.value("logo_corner").toBool();
        cfg.restaurant = q.value("business_type").toString() == "restaurante";
        cfg.wifiSsid = q.value("wifi_ssid").toString();
        cfg.wifiPassword = q.value("wifi_password").toString();
        cfg.transferInfo = q.value("transfer_qr").toString();
        cfg.transferHolder = q.value("transfer_holder").toString();
        cfg.transferBank = q.value("transfer_bank").toString();
        // De cuando era un solo campo, "CLABE 0121… · Juan Pérez · BBVA": se reparte. Con otra forma se deja como está.
        if (const QStringList parts = cfg.transferInfo.split(QStringLiteral("·"));
            parts.size() == 3 && cfg.transferHolder.isEmpty() && cfg.transferBank.isEmpty()) {
            cfg.transferInfo = parts[0].trimmed();
            if (cfg.transferInfo.startsWith("CLABE", Qt::CaseInsensitive)) cfg.transferInfo = cfg.transferInfo.mid(5).remove(':').trimmed();
            cfg.transferHolder = parts[1].trimmed();
            cfg.transferBank = parts[2].trimmed();
        }
        cfg.codiPayload = q.value("codi_payload").toString();
        cfg.tableMenu = q.value("table_menu").toBool();
        cfg.menu3d = q.value("menu_3d").toBool();
        const QString design = q.value("menu_design").toString();
        if (StoreConfig::MenuDesigns.contains(design)) cfg.menuDesign = design; // otro valor: el predeterminado
        const auto names = [&q](const char *column) {
            QStringList result;
            for (const QJsonValue &c : QJsonDocument::fromJson(q.value(column).toString().toUtf8()).array()) result << c.toString();
            return result;
        };
        cfg.menuCategories = names("menu_categories");
        cfg.prepCategories = names("prep_categories");
        cfg.gameTruth = q.value("game_truth").toBool();
        cfg.gameGuess = q.value("game_guess").toBool();
        cfg.blindCut = q.value("blind_cut").toBool();
        cfg.paymentCopy = q.value("payment_copy").toBool();
        cfg.returnDays = qMax(0, q.value("return_days").toInt());
        cfg.notifyReturns = q.value("notify_returns").toBool();
        for (const QString &s : q.value("hidden_sections").toString().split(',', Qt::SkipEmptyParts))
            if (StoreConfig::Sections.contains(s)) cfg.hiddenSections << s;
        cfg.telegramEnabled = q.value("telegram_enabled").toBool();
        cfg.telegramEvents.clear();
        for (const QString &e : q.value("telegram_events").toString().split(',', Qt::SkipEmptyParts))
            if (StoreConfig::TelegramEvents.contains(e)) cfg.telegramEvents << e;
        // El token va en el llavero de cada caja, no en la base compartida (ni en sus respaldos). Uno que quedó en la
        // base de una versión anterior se copia al llavero; la columna se vacía cuando el admin guarda la configuración.
        cfg.telegramBotToken = DatabaseManager::secret("telegram/token");
        const QString legacy = q.value("telegram_bot_token").toString();
        if (cfg.telegramBotToken.isEmpty() && !legacy.isEmpty()) DatabaseManager::setSecret("telegram/token", cfg.telegramBotToken = legacy);
        cfg.telegramChatId = q.value("telegram_chat_id").toString();
    }
    return cfg;
}

bool StoreConfigRepository::save(const StoreConfig &config) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare(R"(
        UPDATE store_config SET
            store_name = :sn,
            tax_id = :taxid,
            address = :addr,
            contact_info = :ci,
            ticket_description = :td,
            logo_path = :lp,
            logo_corner = :lc,
            business_type = :bt,
            wifi_ssid = :ws,
            wifi_password = :wp,
            transfer_qr = :tq,
            transfer_holder = :th,
            transfer_bank = :tb,
            codi_payload = :codi,
            table_menu = :tm,
            menu_3d = :m3,
            menu_design = :md,
            menu_categories = :mc,
            prep_categories = :prep,
            game_truth = :gt,
            game_guess = :gg,
            blind_cut = :bc,
            payment_copy = :pcopy,
            return_days = :rd,
            notify_returns = :nr,
            hidden_sections = :hs,
            telegram_enabled = :te,
            telegram_events = :tev,
            telegram_bot_token = :tt,
            telegram_chat_id = :tc
        WHERE id = 1
    )");
    q.bindValue(":sn", config.storeName);
    q.bindValue(":taxid", config.taxId);
    q.bindValue(":addr", config.address);
    q.bindValue(":ci", config.contactInfo);
    q.bindValue(":td", config.ticketDescription);
    q.bindValue(":lp", config.logoPath);
    q.bindValue(":lc", config.logoCorner);
    q.bindValue(":bt", config.restaurant ? "restaurante" : "comercio");
    q.bindValue(":ws", config.wifiSsid);
    q.bindValue(":wp", config.wifiPassword);
    q.bindValue(":tq", config.transferInfo);
    q.bindValue(":th", config.transferHolder);
    q.bindValue(":tb", config.transferBank);
    q.bindValue(":codi", config.codiPayload);
    q.bindValue(":tm", config.tableMenu);
    q.bindValue(":m3", config.menu3d);
    q.bindValue(":md", StoreConfig::MenuDesigns.contains(config.menuDesign) ? config.menuDesign : StoreConfig::MenuDesigns.first());
    // JSON y no separadas por comas: el nombre de una categoría puede llevar comas.
    const auto json = [](const QStringList &names) { return QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(names)).toJson(QJsonDocument::Compact)); };
    q.bindValue(":mc", json(config.menuCategories));
    q.bindValue(":prep", json(config.prepCategories));
    q.bindValue(":gt", config.gameTruth);
    q.bindValue(":gg", config.gameGuess);
    q.bindValue(":bc", config.blindCut);
    q.bindValue(":pcopy", config.paymentCopy);
    q.bindValue(":rd", qMax(0, config.returnDays));
    q.bindValue(":nr", config.notifyReturns);
    QStringList hidden;
    for (const QString &s : config.hiddenSections) if (StoreConfig::Sections.contains(s)) hidden << s;
    q.bindValue(":hs", hidden.isEmpty() ? QStringLiteral("") : hidden.join(',')); // vacío, no NULL
    q.bindValue(":te", config.telegramEnabled);
    q.bindValue(":tev", config.telegramEvents.isEmpty() ? QStringLiteral("") : config.telegramEvents.join(',')); // vacío, no NULL
    q.bindValue(":tt", QVariant(QMetaType(QMetaType::QString))); // va al llavero (ver load)
    q.bindValue(":tc", config.telegramChatId);
    if (!q.exec()) {
        qWarning() << "No se pudo guardar la configuración:" << q.lastError().text();
        return false;
    }
    DatabaseManager::setSecret("telegram/token", config.telegramBotToken);
    return true;
}
