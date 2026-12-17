#include "include/StoreConfigRepository.h"
#include "include/DatabaseManager.h"
#include <QSqlQuery>

StoreConfig StoreConfigRepository::load() {
    StoreConfig cfg;
    QSqlQuery q("SELECT * FROM store_config WHERE id = 1", DatabaseManager::instance().readDb());
    if (q.next()) {
        cfg.storeName = q.value("store_name").toString();
        cfg.contactInfo = q.value("contact_info").toString();
        cfg.ticketDescription = q.value("ticket_description").toString();
        cfg.logoPath = q.value("logo_path").toString();
        cfg.logoCorner = q.value("logo_corner").toBool();
        cfg.restaurant = q.value("business_type").toString() == "restaurante";
        cfg.wifiSsid = q.value("wifi_ssid").toString();
        cfg.wifiPassword = q.value("wifi_password").toString();
        cfg.menu3d = q.value("menu_3d").toBool();
        const QString design = q.value("menu_design").toString();
        if (StoreConfig::MenuDesigns.contains(design)) cfg.menuDesign = design; // otro valor: el predeterminado
        cfg.gameTruth = q.value("game_truth").toBool();
        cfg.gameGuess = q.value("game_guess").toBool();
        cfg.telegramEnabled = q.value("telegram_enabled").toBool();
        cfg.telegramBotToken = q.value("telegram_bot_token").toString();
        cfg.telegramChatId = q.value("telegram_chat_id").toString();
    }
    return cfg;
}

bool StoreConfigRepository::save(const StoreConfig &config) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare(R"(
        UPDATE store_config SET
            store_name = :sn,
            contact_info = :ci,
            ticket_description = :td,
            logo_path = :lp,
            logo_corner = :lc,
            business_type = :bt,
            wifi_ssid = :ws,
            wifi_password = :wp,
            menu_3d = :m3,
            menu_design = :md,
            game_truth = :gt,
            game_guess = :gg,
            telegram_enabled = :te,
            telegram_bot_token = :tt,
            telegram_chat_id = :tc
        WHERE id = 1
    )");
    q.bindValue(":sn", config.storeName);
    q.bindValue(":ci", config.contactInfo);
    q.bindValue(":td", config.ticketDescription);
    q.bindValue(":lp", config.logoPath);
    q.bindValue(":lc", config.logoCorner);
    q.bindValue(":bt", config.restaurant ? "restaurante" : "comercio");
    q.bindValue(":ws", config.wifiSsid);
    q.bindValue(":wp", config.wifiPassword);
    q.bindValue(":m3", config.menu3d);
    q.bindValue(":md", StoreConfig::MenuDesigns.contains(config.menuDesign) ? config.menuDesign : StoreConfig::MenuDesigns.first());
    q.bindValue(":gt", config.gameTruth);
    q.bindValue(":gg", config.gameGuess);
    q.bindValue(":te", config.telegramEnabled);
    q.bindValue(":tt", config.telegramBotToken);
    q.bindValue(":tc", config.telegramChatId);
    return q.exec();
}
