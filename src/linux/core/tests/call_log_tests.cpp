#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <regex>
#include <string>
#include <vector>

#include "kannu/call_log.h"
#include "temporary_folder.h"

namespace kannu {
namespace {

std::vector<std::string> linesOf(const std::filesystem::path& file) {
    std::vector<std::string> lines;
    std::ifstream stream(file);
    for (std::string line; std::getline(stream, line);) lines.push_back(line);
    return lines;
}

TEST(CallLog, addsStampedLinesToAFileOnlyItsUserReads) {
    const test::TemporaryFolder folder;
    const auto file = folder.path() / "kannu" / "voice.log";
    CallLog(file).note("first");
    CallLog(file).note("second");

    const auto lines = linesOf(file);
    ASSERT_EQ(lines.size(), 2u);
    const std::string stamp = "[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}Z ";
    EXPECT_TRUE(std::regex_match(lines[0], std::regex(stamp + "first"))) << lines[0];
    EXPECT_TRUE(std::regex_match(lines[1], std::regex(stamp + "second"))) << lines[1];
#ifndef _WIN32
    using std::filesystem::perms;
    EXPECT_EQ(std::filesystem::status(file).permissions(), perms::owner_read | perms::owner_write);
#endif
}

TEST(CallLog, aLongFileKeepsItsLastLines) {
    const test::TemporaryFolder folder;
    const auto file = folder.path() / "voice.log";
    std::ofstream(file, std::ios::binary) << "0123456789\nabcdefghij\nlast\n";
    CallLog(file, 27);
    EXPECT_EQ(linesOf(file).size(), 3u);
    CallLog(file, 26).note("new");
    const auto lines = linesOf(file);
    ASSERT_EQ(lines.size(), 2u);
    EXPECT_EQ(lines[0], "last");
    EXPECT_TRUE(lines[1].ends_with(" new")) << lines[1];
}

TEST(CallLog, whatIsForgottenIsGoneAndLaterLinesAreKept) {
    const test::TemporaryFolder folder;
    const auto file = folder.path() / "voice.log";
    const auto log = std::make_shared<CallLog>(file);
    // A Kannu that is closing may still write to it.
    CallLog closing(file);
    const auto lines = CallLog::lines(log);
    lines("of the account");
    log->forget();
    EXPECT_TRUE(linesOf(file).empty());
    closing.note("a last one");
    lines("later");
    EXPECT_EQ(linesOf(file).size(), 2u);
    EXPECT_FALSE(CallLog::lines(nullptr));
}

TEST(CallLog, aFileThatCannotBeWrittenStopsNothing) {
    const test::TemporaryFolder folder;
    std::ofstream(folder.path() / "taken") << "a file, not a folder";
    CallLog log(folder.path() / "taken" / "voice.log");
    EXPECT_NO_THROW(log.note("lost"));
    EXPECT_NO_THROW(log.forget());
}

}  // namespace
}  // namespace kannu
