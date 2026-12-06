#pragma once

#include <functional>
#include <string_view>
#include <vector>

#include "concurrency_control/include/session.h"

#include "shirakami/scheme.h"

namespace shirakami::short_tx {

extern Status abort(session* ti);

extern Status commit(session* ti);

extern Status search_key(session* ti, Storage storage, std::string_view key,
                         std::string& value, bool read_value = true); // NOLINT

/**
 * @brief hook for tests. If set, it is called between the two verify steps
 * (wp verify and read verify) of the commit of a short tx. Tests use it to
 * make another tx run at that point. Not set in production.
 */
extern std::function<void()> test_hook_between_verifies; // NOLINT

} // namespace shirakami::short_tx
