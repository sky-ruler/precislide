#ifndef PRECISLIDE_ACTIONS_H
#define PRECISLIDE_ACTIONS_H

#include "precislide/types.h"
#include "precislide/config.h"

typedef struct {
    int uinput_fd;
    int uinput_ready;
    uint16_t held_keys[PRECISLIDE_MAX_KEYS];
    int held_count;
    int last_err;
} PsActionDispatcher;

int ps_actions_init(PsActionDispatcher *ad);
void ps_actions_destroy(PsActionDispatcher *ad);

/* Async-signal-safe emergency release of held uinput keys; also callable normally. */
void ps_actions_release_all_keys(PsActionDispatcher *ad);

int ps_actions_press_combo(PsActionDispatcher *ad, const uint16_t *keys, int count);
int ps_actions_hold_keys(PsActionDispatcher *ad, const uint16_t *keys, int count);
int ps_actions_rel_scroll(PsActionDispatcher *ad, int vertical, int hi_res_delta);
int ps_actions_mpris(const char *method);
int ps_actions_mpris_seek(long long offset_us);
int ps_actions_mpris_list(char *out_buf, size_t out_cap);
int ps_actions_exec_async(const char *command);
int ps_actions_write_custom_stream(PsTargetKind kind, const char *path, double value_0_1);

/* Parse key name strings like "LEFTALT", "SUPER", "TAB", "F4" -> Linux KEY_* code. */
uint16_t ps_actions_parse_key(const char *name);

#endif
