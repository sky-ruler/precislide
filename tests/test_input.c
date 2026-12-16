#include "input.h"
#include "ipc.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>

static void push_ev(TouchpadDevice *tp, uint16_t type, uint16_t code, int32_t val,
                    long long ms, InputDispatchEvent *out, int *n_out) {
    struct input_event ev = {.type = type, .code = code, .value = val};
    int k = input_process_event(tp, 0, &ev, ms, out + *n_out, 16 - *n_out);
    *n_out += k;
}

int main(void) {
    TouchpadDevice tp = {0};
    InputDispatchEvent out[16];
    int n = 0;

    /*
     * Frame 1: BTN_TOOL_QUADTAP=1 arrives BEFORE slot 3 coordinates update.
     * Anchor must latch at SYN_REPORT using ALL 4 slots (1000, 1000).
     */
    push_ev(&tp, EV_ABS, ABS_MT_SLOT, 0, 100, out, &n);
    push_ev(&tp, EV_ABS, ABS_MT_TRACKING_ID, 10, 100, out, &n);
    push_ev(&tp, EV_ABS, ABS_MT_POSITION_X, 900, 100, out, &n);
    push_ev(&tp, EV_ABS, ABS_MT_POSITION_Y, 900, 100, out, &n);

    push_ev(&tp, EV_ABS, ABS_MT_SLOT, 1, 100, out, &n);
    push_ev(&tp, EV_ABS, ABS_MT_TRACKING_ID, 11, 100, out, &n);
    push_ev(&tp, EV_ABS, ABS_MT_POSITION_X, 1100, 100, out, &n);
    push_ev(&tp, EV_ABS, ABS_MT_POSITION_Y, 900, 100, out, &n);

    push_ev(&tp, EV_ABS, ABS_MT_SLOT, 2, 100, out, &n);
    push_ev(&tp, EV_ABS, ABS_MT_TRACKING_ID, 12, 100, out, &n);
    push_ev(&tp, EV_ABS, ABS_MT_POSITION_X, 900, 100, out, &n);
    push_ev(&tp, EV_ABS, ABS_MT_POSITION_Y, 1100, 100, out, &n);

    push_ev(&tp, EV_KEY, BTN_TOOL_QUADTAP, 1, 100, out, &n);

    push_ev(&tp, EV_ABS, ABS_MT_SLOT, 3, 100, out, &n);
    push_ev(&tp, EV_ABS, ABS_MT_TRACKING_ID, 13, 100, out, &n);
    push_ev(&tp, EV_ABS, ABS_MT_POSITION_X, 1100, 100, out, &n);
    push_ev(&tp, EV_ABS, ABS_MT_POSITION_Y, 1100, 100, out, &n);

    push_ev(&tp, EV_SYN, SYN_REPORT, 0, 100, out, &n);

    assert(n == 1);
    assert(out[0].kind == INPUT_EV_FRAME);
    assert(tp.anchor_valid == 1);
    assert(fabs(tp.anchor_x - 1000.0) < 1e-6);
    assert(fabs(tp.anchor_y - 1000.0) < 1e-6);

    /* Frame 2: Lift 4th finger */
    n = 0;
    push_ev(&tp, EV_KEY, BTN_TOOL_QUADTAP, 0, 120, out, &n);
    assert(n == 1);
    assert(out[0].kind == INPUT_EV_QUAD_LIFT);
    assert(tp.quad_down == 0);
    assert(tp.anchor_valid == 0);

    /* IPC parser checks */
    IpcCommand cmd;
    assert(ipc_parse_message("start vol", &cmd) == 0);
    assert(cmd.type == IPC_CMD_START && cmd.target == PRECISLIDE_TARGET_VOL && cmd.dir_override == 0);

    assert(ipc_parse_message("start target=bright dir=-1", &cmd) == 0);
    assert(cmd.type == IPC_CMD_START && cmd.target == PRECISLIDE_TARGET_BRIGHT && cmd.dir_override == -1);

    assert(ipc_parse_message("stop", &cmd) == 0 && cmd.type == IPC_CMD_STOP);
    assert(ipc_parse_message("status", &cmd) == 0 && cmd.type == IPC_CMD_STATUS);
    assert(ipc_parse_message("reload", &cmd) == 0 && cmd.type == IPC_CMD_RELOAD);
    assert(ipc_parse_message("ping", &cmd) == 0 && cmd.type == IPC_CMD_PING);
    assert(ipc_parse_message("garbage", &cmd) != 0);

    printf("test_input: all assertions passed\n");
    return 0;
}
