#define _POSIX_C_SOURCE 200809L
#include "precislide.h"

#include <stdarg.h>
#include <stdio.h>
#include <strings.h>
#include <time.h>

static PrecislideLogLevel g_log_level = PRECISLIDE_LOG_INFO;

void precislide_log_set_level(PrecislideLogLevel level) {
    g_log_level = level;
}

PrecislideLogLevel precislide_log_parse_level(const char *str) {
    if (!str) return PRECISLIDE_LOG_INFO;
    if (strcasecmp(str, "error") == 0) return PRECISLIDE_LOG_ERROR;
    if (strcasecmp(str, "warn") == 0 || strcasecmp(str, "warning") == 0) return PRECISLIDE_LOG_WARN;
    if (strcasecmp(str, "debug") == 0) return PRECISLIDE_LOG_DEBUG;
    return PRECISLIDE_LOG_INFO;
}

void precislide_log(PrecislideLogLevel level, const char *fmt, ...) {
    if (level > g_log_level) return;
    static const char *labels[] = {"ERROR", "WARN", "INFO", "DEBUG"};
    const char *tag = (level >= 0 && level <= PRECISLIDE_LOG_DEBUG) ? labels[level] : "INFO";

    fprintf(stderr, "[precislide][%s] ", tag);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
}

long long precislide_now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000LL + (long long)(ts.tv_nsec / 1000000LL);
}
