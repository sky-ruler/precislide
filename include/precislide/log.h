#ifndef PRECISLIDE_LOG_H
#define PRECISLIDE_LOG_H

#include "precislide/types.h"

void ps_log_set_level(PsLogLevel level);
PsLogLevel ps_log_get_level(void);
PsLogLevel ps_log_parse_level(const char *str);
void ps_log(PsLogLevel level, const char *fmt, ...);
long long ps_now_ms(void);
uint64_t ps_now_ns(void);

#define PS_ERR(...)  ps_log(PS_LOG_ERROR, __VA_ARGS__)
#define PS_WARN(...) ps_log(PS_LOG_WARN,  __VA_ARGS__)
#define PS_INFO(...) ps_log(PS_LOG_INFO,  __VA_ARGS__)
#define PS_DBG(...)  ps_log(PS_LOG_DEBUG, __VA_ARGS__)

#endif
