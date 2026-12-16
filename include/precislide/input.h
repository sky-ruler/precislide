#ifndef PRECISLIDE_INPUT_H
#define PRECISLIDE_INPUT_H

#include "precislide/types.h"
#include "precislide/config.h"
#include <linux/input.h>

typedef enum {
    PS_INPUT_EV_NONE = 0,
    PS_INPUT_EV_FRAME,
    PS_INPUT_EV_DROP_RESET,
    PS_INPUT_EV_CLICK,
    PS_INPUT_EV_TOOL_LIFT
} PsInputEvKind;

typedef struct {
    int fd;
    char path[128];
    char name[128];
    int is_semi_mt;
    int is_buttonpad;
    int is_type_a;
    int is_bluetooth;
    int has_mono_ev_time;
    void *evdev_ctx;
    int min_x;
    int max_x;
    int raw_res_x;
    int res_x; /* sanitized or overridden units/mm (0 if pad-fraction mode) */
    int min_y;
    int max_y;
    int raw_res_y;
    int res_y;
    int swap_xy;
    int invert_x;
    int invert_y;
    double angle_offset_rad;
    double deadzone_left_mm;
    double deadzone_right_mm;

    int cur_slot;
    int slot_active[PRECISLIDE_MAX_SLOTS];
    int slot_x[PRECISLIDE_MAX_SLOTS];
    int slot_y[PRECISLIDE_MAX_SLOTS];
    int type_a_count;

    int tool_fingers; /* inferred from BTN_TOOL_FINGER/DOUBLETAP/TRIPLETAP/QUADTAP/QUINTTAP */
    int btn_left;
    long long last_btn_ms;
    long long last_frame_ms;

    int quad_down;
    int anchor_pending;
    int anchor_valid;
    double anchor_x;
    double anchor_y;
    long long anchor_ms;
    double last_x;
    double last_y;
    long long last_ms;
} PsTouchpadDevice;

typedef struct {
    int fd;
    char path[128];
} PsKeyboardDevice;

typedef struct {
    PsTouchpadDevice devs[PRECISLIDE_MAX_TOUCHPADS];
    int count;
    PsKeyboardDevice kbds[PRECISLIDE_MAX_TOUCHPADS];
    int kbd_count;
    int inotify_fd;
    int udev_fd;
    void *udev_ctx;
    void *udev_mon;
    char filter[128];
    long long last_typing_ms;
    uint32_t mod_mask; /* bit 0: CTRL, bit 1: SHIFT, bit 2: ALT, bit 3: SUPER */
} PsInputManager;

#define PS_MOD_CTRL  (1u << 0)
#define PS_MOD_SHIFT (1u << 1)
#define PS_MOD_ALT   (1u << 2)
#define PS_MOD_SUPER (1u << 3)

typedef struct {
    PsInputEvKind kind;
    int dev_index;
    int finger_count;
    int active_slots;
    double cx_mm;
    double cy_mm;
    double pad_w_mm;
    double pad_h_mm;
    double spread_mm;
    double angle_rad;
    int valid_spread;
    int btn_left;
    long long timestamp_ms;
} PsInputFrame;

int ps_input_init(PsInputManager *im, const PrecislideConfig *cfg);
void ps_input_destroy(PsInputManager *im);
int ps_input_rescan(PsInputManager *im, const PrecislideConfig *cfg);
int ps_input_handle_inotify(PsInputManager *im, const PrecislideConfig *cfg);
int ps_input_handle_udev(PsInputManager *im, const PrecislideConfig *cfg);
int ps_input_list_devices(const char *filter);

void ps_input_apply_device_config(PsTouchpadDevice *tp, const PrecislideConfig *cfg);
int ps_input_compute_geometry(const PsTouchpadDevice *tp, double *cx_mm, double *cy_mm,
                              double *w_mm, double *h_mm, double *spread_mm,
                              double *angle_rad, int *valid_spread);
int ps_input_get_slot_mm(const PsTouchpadDevice *tp, int slot, double *x_mm, double *y_mm);
int ps_input_process_event(PsTouchpadDevice *tp, int dev_index, const struct input_event *ev,
                           long long ev_ms, PsInputFrame *out, int out_cap);
int ps_input_read_touchpad(PsInputManager *im, int dev_index, PsInputFrame *out, int out_cap);
void ps_input_read_keyboard(PsInputManager *im, int kbd_index);
void ps_input_reset_slots(PsTouchpadDevice *tp);

#endif
