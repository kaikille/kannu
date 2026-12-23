#pragma once

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QThread>

#include <functional>

namespace kannu::test {

// Runs the event loop until the condition holds, without a fixed sleep. A busy computer can take
// seconds for what is due at once, such as a guest room's keys in a debug build.
inline bool eventually(const std::function<bool()>& condition) {
    QElapsedTimer timer;
    for (timer.start(); timer.elapsed() < 10000;) {
        if (condition()) return true;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        QThread::msleep(5);
    }
    return condition();
}

}  // namespace kannu::test
