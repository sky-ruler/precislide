#define _POSIX_C_SOURCE 200809L
#include "precislide/actions.h"
#include "precislide/log.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/ioctl.h>
#include <unistd.h>

#ifdef __GLIBC__
#define PS_UIOCTL(fd, req, arg) ioctl((fd), (unsigned long)(req), (arg))
#else
#define PS_UIOCTL(fd, req, arg) ioctl((fd), (int)(unsigned int)(req), (arg))
#endif

static int emit_raw(int fd, uint16_t type, uint16_t code, int32_t val) {
    struct input_event ev = {0};
    ev.type = type;
    ev.code = code;
    ev.value = val;
    ssize_t n = write(fd, &ev, sizeof(ev));
    return (n == (ssize_t)sizeof(ev)) ? 0 : -1;
}

static int emit_syn(int fd) {
    return emit_raw(fd, EV_SYN, SYN_REPORT, 0);
}

int ps_actions_init(PsActionDispatcher *ad) {
    if (!ad) return -1;
    memset(ad, 0, sizeof(*ad));
    ad->uinput_fd = -1;

    int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        ad->last_err = errno;
        PS_WARN("Cannot open /dev/uinput (%s); virtual key/scroll gestures unavailable", strerror(errno));
        return -1;
    }

    PS_UIOCTL(fd, UI_SET_EVBIT, EV_KEY);
    PS_UIOCTL(fd, UI_SET_EVBIT, EV_SYN);
    PS_UIOCTL(fd, UI_SET_EVBIT, EV_REL);
    PS_UIOCTL(fd, UI_SET_EVBIT, EV_REP);

    for (int k = KEY_ESC; k <= KEY_MICMUTE; k++) {
        PS_UIOCTL(fd, UI_SET_KEYBIT, k);
    }
    PS_UIOCTL(fd, UI_SET_KEYBIT, KEY_LEFTMETA);
    PS_UIOCTL(fd, UI_SET_KEYBIT, KEY_RIGHTMETA);
    PS_UIOCTL(fd, UI_SET_KEYBIT, BTN_LEFT);
    PS_UIOCTL(fd, UI_SET_KEYBIT, BTN_RIGHT);
    PS_UIOCTL(fd, UI_SET_KEYBIT, BTN_MIDDLE);
    PS_UIOCTL(fd, UI_SET_KEYBIT, BTN_SIDE);
    PS_UIOCTL(fd, UI_SET_KEYBIT, BTN_EXTRA);

    PS_UIOCTL(fd, UI_SET_RELBIT, REL_WHEEL);
    PS_UIOCTL(fd, UI_SET_RELBIT, REL_HWHEEL);
#ifdef REL_WHEEL_HI_RES
    PS_UIOCTL(fd, UI_SET_RELBIT, REL_WHEEL_HI_RES);
    PS_UIOCTL(fd, UI_SET_RELBIT, REL_HWHEEL_HI_RES);
#endif

    struct uinput_setup usetup = {0};
    usetup.id.bustype = BUS_VIRTUAL;
    usetup.id.vendor = 0x1d6b;
    usetup.id.product = 0x5053;
    usetup.id.version = 1;
    snprintf(usetup.name, sizeof(usetup.name), "precislide Virtual Keyboard");

    if (PS_UIOCTL(fd, UI_DEV_SETUP, &usetup) < 0 || PS_UIOCTL(fd, UI_DEV_CREATE, 0) < 0) {
        ad->last_err = errno;
        PS_WARN("uinput setup failed: %s", strerror(errno));
        close(fd);
        return -1;
    }

    ad->uinput_fd = fd;
    ad->uinput_ready = 1;
    PS_INFO("Initialized virtual /dev/uinput dispatcher");
    return 0;
}

void ps_actions_release_all_keys(PsActionDispatcher *ad) {
    if (!ad || !ad->uinput_ready || ad->uinput_fd < 0 || ad->held_count <= 0) return;
    int n = ad->held_count;
    if (n > PRECISLIDE_MAX_KEYS) n = PRECISLIDE_MAX_KEYS;
    for (int i = n - 1; i >= 0; i--) {
        emit_raw(ad->uinput_fd, EV_KEY, ad->held_keys[i], 0);
    }
    emit_syn(ad->uinput_fd);
    ad->held_count = 0;
}

void ps_actions_destroy(PsActionDispatcher *ad) {
    if (!ad) return;
    ps_actions_release_all_keys(ad);
    if (ad->uinput_fd >= 0) {
        PS_UIOCTL(ad->uinput_fd, UI_DEV_DESTROY, 0);
        close(ad->uinput_fd);
        ad->uinput_fd = -1;
    }
    ad->uinput_ready = 0;
}

int ps_actions_press_combo(PsActionDispatcher *ad, const uint16_t *keys, int count) {
    if (!ad || !ad->uinput_ready || ad->uinput_fd < 0 || !keys || count <= 0) return -1;
    if (count > PRECISLIDE_MAX_KEYS) count = PRECISLIDE_MAX_KEYS;
    for (int i = 0; i < count; i++) {
        emit_raw(ad->uinput_fd, EV_KEY, keys[i], 1);
    }
    emit_syn(ad->uinput_fd);
    for (int i = count - 1; i >= 0; i--) {
        emit_raw(ad->uinput_fd, EV_KEY, keys[i], 0);
    }
    emit_syn(ad->uinput_fd);
    return 0;
}

int ps_actions_hold_keys(PsActionDispatcher *ad, const uint16_t *keys, int count) {
    if (!ad || !ad->uinput_ready || ad->uinput_fd < 0 || !keys || count <= 0) return -1;
    if (count > PRECISLIDE_MAX_KEYS) count = PRECISLIDE_MAX_KEYS;
    for (int i = 0; i < count; i++) {
        emit_raw(ad->uinput_fd, EV_KEY, keys[i], 1);
        if (ad->held_count < PRECISLIDE_MAX_KEYS) {
            ad->held_keys[ad->held_count++] = keys[i];
        }
    }
    emit_syn(ad->uinput_fd);
    return 0;
}

int ps_actions_rel_scroll(PsActionDispatcher *ad, int vertical, int hi_res_delta) {
    if (!ad || !ad->uinput_ready || ad->uinput_fd < 0 || hi_res_delta == 0) return -1;
#ifdef REL_WHEEL_HI_RES
    uint16_t code = vertical ? REL_WHEEL_HI_RES : REL_HWHEEL_HI_RES;
    emit_raw(ad->uinput_fd, EV_REL, code, (int32_t)hi_res_delta);
#else
    uint16_t code = vertical ? REL_WHEEL : REL_HWHEEL;
    int32_t step = (hi_res_delta > 0) ? 1 : -1;
    emit_raw(ad->uinput_fd, EV_REL, code, step);
#endif
    emit_syn(ad->uinput_fd);
    return 0;
}

uint16_t ps_actions_parse_key(const char *name) {
    if (!name || !*name) return 0;
    struct { const char *n; uint16_t k; } map[] = {
        {"SUPER", KEY_LEFTMETA}, {"META", KEY_LEFTMETA}, {"LEFTMETA", KEY_LEFTMETA},
        {"RIGHTMETA", KEY_RIGHTMETA},
        {"LEFTALT", KEY_LEFTALT}, {"ALT", KEY_LEFTALT}, {"RIGHTALT", KEY_RIGHTALT},
        {"LEFTCTRL", KEY_LEFTCTRL}, {"CTRL", KEY_LEFTCTRL}, {"RIGHTCTRL", KEY_RIGHTCTRL},
        {"LEFTSHIFT", KEY_LEFTSHIFT}, {"SHIFT", KEY_LEFTSHIFT}, {"RIGHTSHIFT", KEY_RIGHTSHIFT},
        {"TAB", KEY_TAB}, {"SPACE", KEY_SPACE}, {"ENTER", KEY_ENTER}, {"RETURN", KEY_ENTER},
        {"ESC", KEY_ESC}, {"BACKSPACE", KEY_BACKSPACE}, {"DELETE", KEY_DELETE},
        {"UP", KEY_UP}, {"DOWN", KEY_DOWN}, {"LEFT", KEY_LEFT}, {"RIGHT", KEY_RIGHT},
        {"HOME", KEY_HOME}, {"END", KEY_END}, {"PAGEUP", KEY_PAGEUP}, {"PAGEDOWN", KEY_PAGEDOWN},
        {"EQUAL", KEY_EQUAL}, {"MINUS", KEY_MINUS}, {"PLUS", KEY_EQUAL},
        {"F1", KEY_F1}, {"F2", KEY_F2}, {"F3", KEY_F3}, {"F4", KEY_F4},
        {"F5", KEY_F5}, {"F6", KEY_F6}, {"F7", KEY_F7}, {"F8", KEY_F8},
        {"F9", KEY_F9}, {"F10", KEY_F10}, {"F11", KEY_F11}, {"F12", KEY_F12},
        {"A", KEY_A}, {"B", KEY_B}, {"C", KEY_C}, {"D", KEY_D}, {"E", KEY_E},
        {"F", KEY_F}, {"G", KEY_G}, {"H", KEY_H}, {"I", KEY_I}, {"J", KEY_J},
        {"K", KEY_K}, {"L", KEY_L}, {"M", KEY_M}, {"N", KEY_N}, {"O", KEY_O},
        {"P", KEY_P}, {"Q", KEY_Q}, {"R", KEY_R}, {"S", KEY_S}, {"T", KEY_T},
        {"U", KEY_U}, {"V", KEY_V}, {"W", KEY_W}, {"X", KEY_X}, {"Y", KEY_Y},
        {"Z", KEY_Z},
        {"0", KEY_0}, {"1", KEY_1}, {"2", KEY_2}, {"3", KEY_3}, {"4", KEY_4},
        {"5", KEY_5}, {"6", KEY_6}, {"7", KEY_7}, {"8", KEY_8}, {"9", KEY_9},
        {"PLAYPAUSE", KEY_PLAYPAUSE}, {"NEXTSONG", KEY_NEXTSONG},
        {"PREVIOUSSONG", KEY_PREVIOUSSONG}, {"MUTE", KEY_MUTE},
        {"VOLUMEUP", KEY_VOLUMEUP}, {"VOLUMEDOWN", KEY_VOLUMEDOWN},
        {"BTN_LEFT", BTN_LEFT}, {"BTN_RIGHT", BTN_RIGHT}, {"BTN_MIDDLE", BTN_MIDDLE},
        {"MIDDLE", BTN_MIDDLE}, {"BTN_SIDE", BTN_SIDE}, {"BACK", BTN_SIDE}, {"SIDE", BTN_SIDE},
        {"BTN_EXTRA", BTN_EXTRA}, {"FORWARD", BTN_EXTRA}, {"EXTRA", BTN_EXTRA},
        {"VOLUMEMUTE", KEY_MUTE}, {"BRIGHTNESSUP", KEY_BRIGHTNESSUP}, {"BRIGHTNESSDOWN", KEY_BRIGHTNESSDOWN},
        {"PRINT", KEY_PRINT}, {"SYSRQ", KEY_SYSRQ}
    };
    const char *s = name;
    if (strncasecmp(s, "KEY_", 4) == 0) s += 4;
    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++) {
        if (strcasecmp(s, map[i].n) == 0) return map[i].k;
    }
    return 0;
}
