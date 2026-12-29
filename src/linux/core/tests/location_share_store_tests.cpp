#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "kannu/location_share_store.h"
#include "kannu/models.h"

namespace kannu {
namespace {

OwnLocationShare whole() {
    OwnLocationShare share;
    share.groupId = "a \"group\"";
    share.share = "00112233445566778899aabbccddeeff";
    share.until = 1'766'500'000;
    share.current = {"secret", "key", 1'766'480'000, 1'766'480'001};
    share.replaced = {{"older", "its key", 5, 6}, {"oldest", "another", 0, 0}};
    share.at = 1'766'480'000'123;
    share.isAnnounced = true;
    share.epoch = 12;
    share.devices = {{"alice", 2}, {"bob", 1}};
    share.hasEnded = true;
    share.owesOff = true;
    return share;
}

TEST(OwnLocationShareJson, givesBackWhatItKept) {
    OwnLocationShare elsewhere;
    elsewhere.groupId = "group";
    elsewhere.share = "share";
    const std::vector<OwnLocationShare> shares{whole(), elsewhere};
    EXPECT_EQ(OwnLocationShare::fromJson(OwnLocationShare::json(shares)), shares);
    EXPECT_TRUE(OwnLocationShare::fromJson(OwnLocationShare::json({})).empty());
}

// A store read as empty would forget a share that others still see.
TEST(OwnLocationShareJson, refusesWhatItDidNotWrite) {
    const std::string kept = OwnLocationShare::json({whole()});
    ASSERT_NO_THROW(OwnLocationShare::fromJson(kept));
    const auto with = [&](const std::string& from, const std::string& to) {
        std::string changed = kept;
        const auto at = changed.find(from);
        EXPECT_NE(at, std::string::npos) << from;
        return changed.replace(at, from.size(), to);
    };
    for (const std::string& text :
         {std::string(), std::string("[]"), std::string("{}"), kept.substr(0, kept.size() - 1),
          with(R"("version":1)", R"("version":2)"), with(R"("group":)", R"("grup":)"),
          with(R"("isAnnounced":true)", R"("isAnnounced":1)"),
          with(R"("epoch":12)", R"("epoch":1.5)"),
          with(R"("until":1766500000)", R"("until":"soon")"),
          with(R"("bob":1)", R"("bob":null)")}) {
        try {
            OwnLocationShare::fromJson(text);
            ADD_FAILURE() << text;
        } catch (const Error& error) {
            // The text holds keys.
            EXPECT_STREQ(error.what(), "the kept location shares cannot be read");
        }
    }
}

}  // namespace
}  // namespace kannu
