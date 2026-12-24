#include "gate.h"
#include "rooms_window.h"

// What becomes of the window and of what was written in it as it is closed. ctest runs it once in
// each style.
namespace kannu {
namespace {

using test::eventually;

class Closing : public test::RoomsWindow {
protected:
    void write(const QString& text) {
        openChat("Family", "family");
        for (int i = 0; i < 40 && !isWriting(); ++i) press(Qt::Key_Tab);
        ASSERT_TRUE(isWriting());
        type(text);
        ASSERT_EQ(draft(), text);
    }
    std::string stored() { return service->draft("family", test::testAccount("alice")); }
};

TEST_F(Closing, theWindowClosesAtOnceWithNothingOnItsWay) {
    open();
    EXPECT_TRUE(window->close());
}

TEST_F(Closing, theWindowHidesUntilTheMessageIsSentAndTheRestStored) {
    test::Gate sending;
    open();
    bool isFinished = false;
    QObject::connect(session.get(), &models::SessionModel::finished, [&] { isFinished = true; });
    write("moi");
    sending.shut();
    service->onSendText([&] { sending.pass(); });
    press(Qt::Key_Return);
    ASSERT_TRUE(eventually([&] { return sending.holdsOne(); }));
    type("hei");
    EXPECT_FALSE(window->close());
    EXPECT_FALSE(window->isVisible());
    EXPECT_TRUE(eventually([&] { return stored() == "moi\nhei"; }));
    EXPECT_FALSE(isFinished);
    EXPECT_FALSE(window->close()) << "closed once more";
    sending.open();
    EXPECT_TRUE(eventually([&] { return isFinished; }));
    EXPECT_EQ(stored(), "hei");
}

}  // namespace
}  // namespace kannu
