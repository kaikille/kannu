#pragma once

#include <QSemaphore>
#include <QThreadPool>

namespace kannu::test {

// Keeps every thread of the application's pool busy until it is let go, so that what is put on
// the pool meanwhile has not run.
class HeldPool {
public:
    HeldPool() {
        for (int i = 0; i < count_; ++i)
            QThreadPool::globalInstance()->start([this] {
                busy_.release();
                held_.acquire();
                done_.release();
            });
        busy_.acquire(count_);
    }
    ~HeldPool() { letGo(); }

    void letGo() {
        if (!isHeld_) return;
        isHeld_ = false;
        held_.release(count_);
        done_.acquire(count_);
    }

private:
    const int count_ = QThreadPool::globalInstance()->maxThreadCount();
    QSemaphore busy_;
    QSemaphore held_;
    QSemaphore done_;
    bool isHeld_ = true;
};

}  // namespace kannu::test
