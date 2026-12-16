#ifndef PRECISLIDE_INPUT_H
#define PRECISLIDE_INPUT_H

#include <linux/input.h>
#include <poll.h>
#include <stdint.h>

#define PS_MAX_TOUCHPADS 8
#define PS_MAX_SLOTS 10

typedef struct {
    int fd;
    char path[128];
    char name[128];
    int min_x;
    int max_x;
    int res_x;
    int min_y;
    int max_y;
    int res_y;
    int cur_slot;
    int slot_active[PS_MAX_SLOTS];
    int slot_x[PS_MAX_SLOTS];
    int slot_y[PS_MAX_SLOTS];
    int quad_down;
    int anchor_pending;
    int anchor_valid;
    double anchor_x;
    double anchor_y;
    long long anchor_ms;
    double last_x;
    double last_y;
    long long last_ms;
} TouchpadDevice;

typedef struct {
    TouchpadDevice devs[PS_MAX_TOUCHPADS];
    int count;
    int inotify_fd;
    char filter[128];
} InputManager;

typedef enum {
    INPUT_EV_NONE = 0,
    INPUT_EV_FRAME,
    INPUT_EV_QUAD_LIFT
} InputEventKind;

typedef struct {
    InputEventKind kind;
    int dev_index;
    double cx;
    double cy;
    long long timestamp_ms;
} InputDispatchEvent;

int input_manager_init(InputManager *im, const char *device_filter);
void input_manager_destroy(InputManager *im);
int input_manager_rescan(InputManager *im);
int input_manager_handle_inotify(InputManager *im);
int input_manager_list_devices(const char *filter);
int input_compute_centroid(const TouchpadDevice *tp, double *cx, double *cy);
int input_process_event(TouchpadDevice *tp, int dev_index, const struct input_event *ev,
                        long long ev_ms, InputDispatchEvent *out_events, int out_cap);
int input_device_read(InputManager *im, int dev_index, InputDispatchEvent *out_events, int max_events);

#endif
