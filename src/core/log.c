#define _POSIX_C_SOURCE 200809L
#include "precislide/log.h"

#include <stdarg.h>
#include <stdio.h>
#include <strings.h>
#include <time.h>

static PsLogLevel g_log_level = PS_LOG_INFO;

void ps_log_set_level(PsLogLevel level) {
    g_log_level = level;
}

PsLogLevel ps_log_get_level(void) {
    return g_log_level;
}

PsLogLevel ps_log_parse_level(const char *str) {
    if (!str) return PS_LOG_INFO;
    if (strcasecmp(str, "error") == 0) return PS_LOG_ERROR;
    if (strcasecmp(str, "warn") == 0 || strcasecmp(str, "warning") == 0) return PS_LOG_WARN;
    if (strcasecmp(str, "debug") == 0) return PS_LOG_DEBUG;
    return PS_LOG_INFO;
}

void ps_log(PsLogLevel level, const char *fmt, ...) {
    if (level > g_log_level) return;
    static const char *labels[] = {"ERROR", "WARN", "INFO", "DEBUG"};
    const char *tag = (level >= 0 && level <= PS_LOG_DEBUG) ? labels[level] : "INFO";

    fprintf(stderr, "[precislide][%s] ", tag);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
}

long long ps_now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000LL + (long long)(ts.tv_nsec / 1000000LL);
}

uint64_t ps_now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}
