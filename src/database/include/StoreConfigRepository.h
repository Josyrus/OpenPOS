#pragma once
#include "../models/StoreConfig.h"

class StoreConfigRepository {
public:
    static StoreConfig load();
    static bool save(const StoreConfig &config);
};
