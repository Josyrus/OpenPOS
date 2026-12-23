#pragma once
#include <QDeadlineTimer>

// Frena a quien intente adivinar desde la red: 5 fallos y espera 30 segundos. Solo en memoria.
class AttemptLock {
public:
    bool locked() const { return !until.hasExpired(); }
    void failed() {
        if (++failures < 5) return;
        failures = 0;
        until.setRemainingTime(30000);
    }
    void reset() { failures = 0; }
private:
    int failures = 0;
    QDeadlineTimer until; // sin plazo: ya vencido
};
