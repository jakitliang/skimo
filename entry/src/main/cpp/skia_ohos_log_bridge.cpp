#ifdef __OHOS__

#include "include/private/base/SkLog.h"

#include <cstdarg>
#include <cstdio>

#include <hilog/log.h>

namespace {
constexpr unsigned int kSkiaLogDomain = 0xA000;
constexpr const char* kSkiaLogTag = "Skia";

LogLevel ToHiLogLevel(SkLogPriority priority) {
    switch (priority) {
        case SkLogPriority::kError:
            return LOG_ERROR;
        case SkLogPriority::kWarning:
            return LOG_WARN;
        case SkLogPriority::kInfo:
            return LOG_INFO;
        case SkLogPriority::kDebug:
        default:
            return LOG_DEBUG;
    }
}
}

void SkLogVAList(SkLogPriority priority, const char format[], va_list args) {
    char buffer[2048];
    const int written = vsnprintf(buffer, sizeof(buffer), format, args);
    if (written < 0) {
        return;
    }
    OH_LOG_Print(LOG_APP, ToHiLogLevel(priority), kSkiaLogDomain, kSkiaLogTag, "%{public}s", buffer);
}

void SkLog(SkLogPriority priority, const char format[], ...) {
    va_list args;
    va_start(args, format);
    SkLogVAList(priority, format, args);
    va_end(args);
}

#endif
