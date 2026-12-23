#include <gtest/gtest.h>

#include <QApplication>
#include <QQmlExtensionPlugin>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTemporaryDir>

Q_IMPORT_QML_PLUGIN(Kannu_ModelsPlugin)
Q_IMPORT_QML_PLUGIN(Kannu_ViewsPlugin)

int main(int argc, char** argv) {
    // The build runs this without ctest's environment, to list the tests.
    qputenv("QT_QPA_PLATFORM", "offscreen");
    // A theme such as gtk3 opens a display of its own.
    qunsetenv("QT_QPA_PLATFORMTHEME");
    // KDE's libraries read their settings here, and open a dialog where they may not write them.
    const QTemporaryDir home;
    for (const char* name : {"HOME", "XDG_CONFIG_HOME", "XDG_CACHE_HOME", "XDG_DATA_HOME"})
        qputenv(name, home.path().toUtf8());
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    if (!qEnvironmentVariableIsSet("QT_QUICK_CONTROLS_STYLE")) QQuickStyle::setStyle("Basic");
    // Widgets' own, since org.kde.desktop draws with their style.
    QApplication app(argc, argv);
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
