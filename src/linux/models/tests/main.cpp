#include <gtest/gtest.h>

#include <QGuiApplication>

// The view models need an application for their event loop and its clipboard: no window, and the
// offscreen platform, whose clipboard is this process's own.
int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
