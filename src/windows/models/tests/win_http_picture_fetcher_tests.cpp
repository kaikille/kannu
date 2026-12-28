#include "loopback_server.h"

#include <gtest/gtest.h>

#include <condition_variable>
#include <optional>

#include "kannu/win/win_http_picture_fetcher.h"
#include "transport_test_support.h"

namespace kannu::win {
namespace {

using namespace std::chrono_literals;
using test::eventually;
using test::LoopbackServer;
using test::readExactly;
using test::sendAll;

// Answers every request on 127.0.0.1 with the same bytes, or with none at all when empty.
class PictureServer {
public:
    void setAnswer(std::string answer) {
        std::lock_guard lock(mutex_);
        answer_ = std::move(answer);
    }
    std::string url() const { return server_.url("http") + "/7/72/36.png"; }
    int accepted() const { return server_.accepted(); }
    int ended() const { return server_.ended(); }
    std::vector<std::string> requests() {
        std::lock_guard lock(mutex_);
        return requests_;
    }

private:
    void serve(SOCKET client) {
        std::string request;
        while (!request.ends_with("\r\n\r\n")) {
            const std::string next = readExactly(client, 1);
            if (next.empty()) return;
            request += next;
        }
        std::string answer;
        {
            std::lock_guard lock(mutex_);
            requests_.push_back(request);
            answer = answer_;
        }
        if (!answer.empty()) {
            // So that the next request does not go to this connection as it closes.
            sendAll(client, answer.insert(answer.find("\r\n"), "\r\nConnection: close"));
            shutdown(client, SD_SEND);
        }
        readExactly(client, 1);
    }

    std::mutex mutex_;
    std::string answer_;
    std::vector<std::string> requests_;
    // Last, so that no connection is left once the rest goes.
    LoopbackServer server_{[this](SOCKET client) { serve(client); }};
};

// The answers of one request, which may still come once this is gone.
class Answers {
public:
    std::function<void(PictureAnswer)> onAnswer() const {
        return [state = state_](PictureAnswer answer) {
            {
                std::lock_guard lock(state->mutex);
                state->answers.push_back(std::move(answer));
            }
            state->changed.notify_all();
        };
    }
    // The first answer, or one with the status -1 when none came in time.
    PictureAnswer wait() const {
        std::unique_lock lock(state_->mutex);
        if (state_->changed.wait_for(lock, 15s, [&] { return !state_->answers.empty(); }))
            return state_->answers.front();
        PictureAnswer none;
        none.status = -1;
        return none;
    }
    std::size_t count() const {
        std::lock_guard lock(state_->mutex);
        return state_->answers.size();
    }

private:
    struct State {
        std::mutex mutex;
        std::condition_variable changed;
        std::vector<PictureAnswer> answers;
    };

    const std::shared_ptr<State> state_ = std::make_shared<State>();
};

PictureRequest request(const std::string& address) {
    PictureRequest request;
    request.address = address;
    request.answerLimit = 10s;
    return request;
}

PictureAnswer ask(PictureRequest request) {
    const Answers answers;
    const auto asked = winHttpPictureFetcher()(std::move(request), answers.onAnswer());
    return answers.wait();
}

std::string answerOf(const std::string& bytes, const std::string& headers = {}) {
    return "HTTP/1.1 200 OK\r\nContent-Length: " + std::to_string(bytes.size()) + "\r\n" + headers +
           "\r\n" + bytes;
}

TEST(WinHttpPictureFetcher, bringsAPictureWithWhatTheServerSaysOfIt) {
    PictureServer server;
    // Longer than one read, with bytes that would end a text.
    std::string bytes;
    for (int i = 0; i < 100000; ++i) bytes += static_cast<char>(i % 251);
    server.setAnswer(answerOf(bytes, "Cache-Control: max-age=600, public\r\nETag: \"abc\"\r\n"
                                     "Last-Modified: Mon, 28 Dec 2026 10:00:00 GMT\r\n"));
    const PictureAnswer answer = ask(request(server.url()));
    EXPECT_EQ(answer.status, 200);
    EXPECT_TRUE(answer.isWhole);
    EXPECT_FALSE(answer.isTooBig);
    EXPECT_EQ(answer.bytes, bytes);
    EXPECT_EQ(answer.headers.cacheControl, "max-age=600, public");
    EXPECT_EQ(answer.headers.etag, "\"abc\"");
    EXPECT_EQ(answer.headers.lastModified, "Mon, 28 Dec 2026 10:00:00 GMT");
    EXPECT_EQ(answer.retryAfter, 0);
}

TEST(WinHttpPictureFetcher, saysWhoAsksAndNothingElseOfThePerson) {
    PictureServer server;
    server.setAnswer(answerOf("a", "Set-Cookie: person=1; Path=/\r\n"));
    ask(request(server.url()));
    ask(request(server.url()));
    const auto requests = server.requests();
    ASSERT_EQ(requests.size(), 2u);
    for (const auto& each : requests) {
        EXPECT_TRUE(each.starts_with("GET /7/72/36.png HTTP/1.1\r\n")) << each;
        EXPECT_NE(each.find("User-Agent: " + std::string(MapPictures::userAgent) + "\r\n"),
                  std::string::npos)
            << each;
        for (const auto* other : {"Cookie", "Referer", "Accept-Language", "If-"})
            EXPECT_EQ(each.find(other), std::string::npos) << each;
    }
}

TEST(WinHttpPictureFetcher, asksWhetherAKeptPictureStillHolds) {
    PictureServer server;
    server.setAnswer("HTTP/1.1 304 Not Modified\r\nCache-Control: max-age=60\r\n"
                     "Content-Length: 5000\r\n\r\n");
    auto kept = request(server.url());
    kept.etag = "\"abc\"";
    kept.lastModified = "Mon, 28 Dec 2026 10:00:00 GMT";
    const PictureAnswer answer = ask(kept);
    EXPECT_EQ(answer.status, 304);
    EXPECT_TRUE(answer.isWhole);
    EXPECT_TRUE(answer.bytes.empty());
    EXPECT_EQ(answer.headers.cacheControl, "max-age=60");
    const std::string asked = server.requests().at(0);
    EXPECT_NE(asked.find("If-None-Match: \"abc\"\r\n"), std::string::npos) << asked;
    EXPECT_NE(asked.find("If-Modified-Since: Mon, 28 Dec 2026 10:00:00 GMT\r\n"),
              std::string::npos)
        << asked;
}

TEST(WinHttpPictureFetcher, tellsHowLongTheServerWantsToBeLeftAlone) {
    PictureServer server;
    const std::string head = "HTTP/1.1 429 Too Many Requests\r\nContent-Length: 0\r\nRetry-After: ";
    server.setAnswer(head + "120\r\n\r\n");
    EXPECT_EQ(ask(request(server.url())).status, 429);
    EXPECT_EQ(ask(request(server.url())).retryAfter, 120);
    server.setAnswer(head + "99999999999\r\n\r\n");
    EXPECT_EQ(ask(request(server.url())).retryAfter, 86'400);
    server.setAnswer(head + "Mon, 28 Dec 2026 10:00:00 GMT\r\n\r\n");
    EXPECT_EQ(ask(request(server.url())).retryAfter, 0);
}

TEST(WinHttpPictureFetcher, followsNoRedirect) {
    PictureServer server;
    PictureServer other;
    server.setAnswer("HTTP/1.1 302 Found\r\nLocation: " + other.url() +
                     "\r\nContent-Length: 0\r\n\r\n");
    EXPECT_EQ(ask(request(server.url())).status, 302);
    EXPECT_EQ(other.accepted(), 0);
}

TEST(WinHttpPictureFetcher, readsNoMoreThanAPictureMayHave) {
    PictureServer server;
    server.setAnswer(answerOf(std::string(MapPictures::maxBytes, 'a')));
    PictureAnswer answer = ask(request(server.url()));
    EXPECT_FALSE(answer.isTooBig);
    EXPECT_EQ(answer.bytes.size(), MapPictures::maxBytes);
    server.setAnswer(answerOf(std::string(MapPictures::maxBytes + 1, 'a')));
    answer = ask(request(server.url()));
    EXPECT_TRUE(answer.isTooBig);
    EXPECT_FALSE(answer.isWhole);
    EXPECT_TRUE(answer.bytes.empty());
}

TEST(WinHttpPictureFetcher, aPictureCutShortIsNotWhole) {
    PictureServer server;
    server.setAnswer("HTTP/1.1 200 OK\r\nContent-Length: 5000\r\n\r\nonly this");
    const PictureAnswer answer = ask(request(server.url()));
    EXPECT_NE(answer.status, -1);
    EXPECT_FALSE(answer.isWhole);
}

TEST(WinHttpPictureFetcher, givesUpOnAServerThatStaysSilent) {
    PictureServer server;
    auto impatient = request(server.url());
    impatient.answerLimit = 500ms;
    const auto start = std::chrono::steady_clock::now();
    EXPECT_EQ(ask(impatient).status, 0);
    EXPECT_LT(std::chrono::steady_clock::now() - start, 8s);
}

TEST(WinHttpPictureFetcher, saysThatNoAnswerCame) {
    // Nothing listens on port 1.
    EXPECT_EQ(ask(request("http://127.0.0.1:1/7/72/36.png")).status, 0);
    for (const auto* address : {"", "7/72/36.png", "ftp://127.0.0.1/7/72/36.png"})
        EXPECT_EQ(ask(request(address)).status, 0) << address;
}

TEST(WinHttpPictureFetcher, endsWithWhatItReturned) {
    PictureServer server;
    const Answers answers;
    auto asked = winHttpPictureFetcher()(request(server.url()), answers.onAnswer());
    ASSERT_TRUE(eventually([&] { return !server.requests().empty(); }));
    EXPECT_EQ(server.ended(), 0);
    asked.reset();
    EXPECT_TRUE(eventually([&] { return server.ended() == 1; }));
    EXPECT_EQ(answers.count(), 0u);
}

}  // namespace
}  // namespace kannu::win
