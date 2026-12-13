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
            telegram_enabled = :te,
            telegram_bot_token = :tt,
            telegram_chat_id = :tc
        WHERE id = 1
    )");
    q.bindValue(":sn", config.storeName);
    q.bindValue(":ci", config.contactInfo);
    q.bindValue(":td", config.ticketDescription);
    q.bindValue(":lp", config.logoPath);
    q.bindValue(":te", config.telegramEnabled);
    q.bindValue(":tt", config.telegramBotToken);
    q.bindValue(":tc", config.telegramChatId);
    return q.exec();
}
