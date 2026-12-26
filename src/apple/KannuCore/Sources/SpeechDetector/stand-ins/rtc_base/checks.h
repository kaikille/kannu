// WebRTC's own needs Abseil and prints a message. Here a check that fails ends the app where it
// stands, and as in WebRTC, those named RTC_DCHECK are only in a debug build.
#pragma once

#include "rtc_base/numerics/safe_compare.h"

#ifdef NDEBUG
#define RTC_DCHECK_IS_ON 0
#else
#define RTC_DCHECK_IS_ON 1
#endif

namespace webrtc {
struct FailedCheck {
    template <typename T>
    const FailedCheck& operator<<(const T&) const {
        return *this;
    }
};
struct EndOfApp {
    [[noreturn]] void operator&(const FailedCheck&) const { __builtin_trap(); }
};
}  // namespace webrtc

#define RTC_CHECK(condition) \
    (condition) ? static_cast<void>(0) : ::webrtc::EndOfApp() & ::webrtc::FailedCheck()
#define RTC_CHECK_EQ(a, b) RTC_CHECK(::webrtc::SafeEq((a), (b)))
#define RTC_CHECK_NE(a, b) RTC_CHECK(::webrtc::SafeNe((a), (b)))
#define RTC_CHECK_LE(a, b) RTC_CHECK(::webrtc::SafeLe((a), (b)))
#define RTC_CHECK_LT(a, b) RTC_CHECK(::webrtc::SafeLt((a), (b)))
#define RTC_CHECK_GE(a, b) RTC_CHECK(::webrtc::SafeGe((a), (b)))
#define RTC_CHECK_GT(a, b) RTC_CHECK(::webrtc::SafeGt((a), (b)))
#define RTC_CHECK_NOTREACHED() __builtin_trap()

#define RTC_DCHECK(condition) RTC_CHECK(!RTC_DCHECK_IS_ON || (condition))
#define RTC_DCHECK_EQ(a, b) RTC_DCHECK(::webrtc::SafeEq((a), (b)))
#define RTC_DCHECK_NE(a, b) RTC_DCHECK(::webrtc::SafeNe((a), (b)))
#define RTC_DCHECK_LE(a, b) RTC_DCHECK(::webrtc::SafeLe((a), (b)))
#define RTC_DCHECK_LT(a, b) RTC_DCHECK(::webrtc::SafeLt((a), (b)))
#define RTC_DCHECK_GE(a, b) RTC_DCHECK(::webrtc::SafeGe((a), (b)))
#define RTC_DCHECK_GT(a, b) RTC_DCHECK(::webrtc::SafeGt((a), (b)))
#define RTC_DCHECK_NOTREACHED() RTC_DCHECK(false)

namespace webrtc {
template <typename T>
T CheckedDivExact(T a, T b) {
    RTC_CHECK_EQ(a % b, 0);
    return a / b;
}
}  // namespace webrtc
