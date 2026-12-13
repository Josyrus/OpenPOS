#pragma once
#include "../models/User.h"

class SessionManager {
public:
    static SessionManager &instance();

    void login(const User &user) { m_currentUser = user; m_hasUser = true; }
    void logout() { m_hasUser = false; }
    bool isLoggedIn() const { return m_hasUser; }
    const User &currentUser() const { return m_currentUser; }

private:
    SessionManager() = default;
    User m_currentUser;
    bool m_hasUser = false;
};
