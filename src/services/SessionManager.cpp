#include "include/SessionManager.h"

SessionManager &SessionManager::instance() {
    static SessionManager mgr;
    return mgr;
}
