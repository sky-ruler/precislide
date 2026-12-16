#ifndef PRECISLIDE_H
#define PRECISLIDE_H

#include <stdint.h>

#define PRECISLIDE_VERSION "0.2.0"

typedef enum {
    PRECISLIDE_TARGET_NONE = 0,
    PRECISLIDE_TARGET_VOL,
    PRECISLIDE_TARGET_BRIGHT
} PrecislideTarget;

typedef enum {
    PRECISLIDE_LOG_ERROR = 0,
    PRECISLIDE_LOG_WARN,
    PRECISLIDE_LOG_INFO,
    PRECISLIDE_LOG_DEBUG
} PrecislideLogLevel;

void precislide_log_set_level(PrecislideLogLevel level);
PrecislideLogLevel precislide_log_parse_level(const char *str);
void precislide_log(PrecislideLogLevel level, const char *fmt, ...);
long long precislide_now_ms(void);

#define PS_ERR(...)  precislide_log(PRECISLIDE_LOG_ERROR, __VA_ARGS__)
#define PS_WARN(...) precislide_log(PRECISLIDE_LOG_WARN,  __VA_ARGS__)
#define PS_INFO(...) precislide_log(PRECISLIDE_LOG_INFO,  __VA_ARGS__)
#define PS_DBG(...)  precislide_log(PRECISLIDE_LOG_DEBUG, __VA_ARGS__)

#endif
