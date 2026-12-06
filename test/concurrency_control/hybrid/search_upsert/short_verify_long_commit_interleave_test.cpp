
#include <mutex>
#include <string>

#include "test_tool.h"

#include "concurrency_control/interface/short_tx/include/short_tx.h"

#include "shirakami/interface.h"

#include "glog/logging.h"
#include "gtest/gtest.h"

namespace shirakami::testing {

using namespace shirakami;

/**
 * A long tx commits while a short tx is in its commit verification.
 * short: r(x) w(y), long: r(y) w(x) with write preserve on the storage of x.
 * Both read 0 and write 1 to the other key, so committing both is write skew.
 */
class short_verify_long_commit_interleave : public ::testing::Test { // NOLINT
public:
    static void call_once_f() {
        google::InitGoogleLogging(
                "shirakami-test-concurrency_control-hybrid-search_upsert-"
                "short_verify_long_commit_interleave_test");
    }

    void SetUp() override {
        std::call_once(init_google_, call_once_f);
        init(); // NOLINT
    }

    void TearDown() override {
        short_tx::test_hook_between_verifies = {};
        fin();
    }

    enum class ltx_commit_point {
        // just before the commit of the short tx
        before_short_commit,
        // between the two verify steps of the commit of the short tx
        // (if the short tx reaches there)
        between_verifies,
    };

    /**
     * @param[in] point where the long tx commits.
     * @param[in] separate_storage put y on another storage without wp.
     */
    static void run(ltx_commit_point point, bool separate_storage) {
        Storage stx{};
        Storage sty{};
        ASSERT_OK(create_storage("stx", stx));
        if (separate_storage) {
            ASSERT_OK(create_storage("sty", sty));
        } else {
            sty = stx;
        }
        Token s0{};
        Token stx_token{};
        Token ltx_token{};
        ASSERT_OK(enter(s0));
        ASSERT_OK(enter(stx_token));
        ASSERT_OK(enter(ltx_token));

        // prepare x = 0, y = 0
        ASSERT_OK(tx_begin({s0, transaction_options::transaction_type::SHORT}));
        ASSERT_OK(upsert(s0, stx, "x", "0"));
        ASSERT_OK(upsert(s0, sty, "y", "0"));
        ASSERT_OK(commit(s0));
        wait_epoch_update();

        // short tx reads x before the long tx begins
        std::string buf{};
        ASSERT_OK(tx_begin(
                {stx_token, transaction_options::transaction_type::SHORT}));
        ASSERT_OK(search_key(stx_token, stx, "x", buf));
        ASSERT_EQ(buf, "0");

        // long tx begins with wp on the storage of x, reads y, writes x
        ASSERT_OK(tx_begin({ltx_token,
                            transaction_options::transaction_type::LONG,
                            {stx}}));
        ltx_begin_wait(ltx_token);
        ASSERT_OK(search_key(ltx_token, sty, "y", buf));
        ASSERT_EQ(buf, "0");
        ASSERT_OK(upsert(ltx_token, stx, "x", "1"));

        // short tx writes y
        ASSERT_OK(upsert(stx_token, sty, "y", "1"));

        // commit
        bool ltx_committed{false};
        Status ltx_rc{Status::ERR_FATAL};
        auto commit_ltx = [&ltx_committed, &ltx_rc, ltx_token]() {
            ltx_committed = true;
            ltx_rc = commit(ltx_token);
        };
        if (point == ltx_commit_point::before_short_commit) {
            commit_ltx();
        } else {
            short_tx::test_hook_between_verifies = commit_ltx;
        }
        Status stx_rc = commit(stx_token);
        short_tx::test_hook_between_verifies = {};
        // the short tx may abort before the hook.
        if (!ltx_committed) { commit_ltx(); }

        // verify
        EXPECT_FALSE(stx_rc == Status::OK && ltx_rc == Status::OK)
                << "write skew: both short tx and long tx committed";
        // the long tx has wp, so it must win.
        EXPECT_EQ(ltx_rc, Status::OK);
        EXPECT_EQ(stx_rc, Status::ERR_CC);

        wait_epoch_update();
        ASSERT_OK(tx_begin({s0, transaction_options::transaction_type::SHORT}));
        ASSERT_OK(search_key(s0, stx, "x", buf));
        EXPECT_EQ(buf, "1");
        ASSERT_OK(search_key(s0, sty, "y", buf));
        EXPECT_EQ(buf, "0");
        ASSERT_OK(commit(s0));

        ASSERT_OK(leave(s0));
        ASSERT_OK(leave(stx_token));
        ASSERT_OK(leave(ltx_token));
    }

private:
    static inline std::once_flag init_google_; // NOLINT
};

TEST_F(short_verify_long_commit_interleave, // NOLINT
       between_verifies_same_storage) {
    run(ltx_commit_point::between_verifies, false);
}

TEST_F(short_verify_long_commit_interleave, // NOLINT
       between_verifies_separate_storage) {
    run(ltx_commit_point::between_verifies, true);
}

TEST_F(short_verify_long_commit_interleave, // NOLINT
       before_short_commit_same_storage) {
    run(ltx_commit_point::before_short_commit, false);
}

TEST_F(short_verify_long_commit_interleave, // NOLINT
       before_short_commit_separate_storage) {
    run(ltx_commit_point::before_short_commit, true);
}

} // namespace shirakami::testing
