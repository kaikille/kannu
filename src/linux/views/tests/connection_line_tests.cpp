#include "rooms_window.h"

// What the chat list and the open chat say while no relay can be reached. ctest runs it once in
// each style.
namespace kannu {
namespace {

using test::eventually;

const QString line = "No connection to a relay. Messages do not go out or come in.";

class ConnectionLine : public test::RoomsWindow {
protected:
    std::unique_ptr<models::SessionModel> makeSession() override {
        return std::make_unique<models::SessionModel>(
            [this] { return service; }, std::chrono::milliseconds(5),
            models::SessionModel::EngineFactory(), models::SessionModel::GuestRoomsFactory(),
            nullptr, nullptr, nullptr, std::chrono::milliseconds(5));
    }
    qsizetype lines() const { return texts().count(line); }
};

TEST_F(ConnectionLine, theListAndTheOpenChatSaySoUntilARelayIsThere) {
    open();
    openChat("Family", "family");
    EXPECT_EQ(lines(), 0);
    service->setIsConnected(false);
    EXPECT_TRUE(eventually([&] { return lines() == 2; }));
    service->setIsConnected(true);
    EXPECT_TRUE(eventually([&] { return lines() == 0; }));
}

TEST_F(ConnectionLine, aNarrowWindowSaysSoInTheListAndInTheChat) {
    service->setIsConnected(false);
    open({360, 640});
    EXPECT_TRUE(eventually([&] { return showsList() && lines() == 1; }));
    openChat("Family", "family");
    EXPECT_FALSE(showsList());
    EXPECT_EQ(lines(), 1);
}

}  // namespace
}  // namespace kannu
