#include <arpa/inet.h>
#include <gtest/gtest.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "kannu/webrtc_call_engine.h"

namespace kannu {
namespace {

using namespace std::chrono_literals;

// The server is a socket made here that takes every connection and answers none.
TEST(WebRTCAudioDeviceSource, aSoundServerThatDoesNotAnswerIsAnError) {
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t length = sizeof address;
    const int server = socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_EQ(bind(server, reinterpret_cast<const sockaddr*>(&address), length), 0);
    ASSERT_EQ(listen(server, 8), 0);
    ASSERT_EQ(getsockname(server, reinterpret_cast<sockaddr*>(&address), &length), 0);
    const auto name = "tcp:127.0.0.1:" + std::to_string(ntohs(address.sin_port));
    setenv("PULSE_SERVER", name.c_str(), 1);
    // libpulse writes a new cookie into the person's home where there is none.
    const std::string cookie = testing::TempDir() + "/kannu-pulse-cookie-" + std::to_string(getpid());
    setenv("PULSE_COOKIE", cookie.c_str(), 1);

    const auto began = std::chrono::steady_clock::now();
    try {
        WebRTCAudioDeviceSource().devices();
        ADD_FAILURE() << "a list came";
    } catch (const Error& error) {
        EXPECT_STREQ(error.what(), "the sound server does not answer");
    }
    EXPECT_LT(std::chrono::steady_clock::now() - began, 5s);
    close(server);
    std::remove(cookie.c_str());
}

}  // namespace
}  // namespace kannu
