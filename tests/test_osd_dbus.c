#include "precislide/backends.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void) {
#ifdef PRECISLIDE_HAVE_DBUS
    DBusMessage *msg = ps_osd_swayosd_build_msg("audio-volume-high-symbolic", "Speaker", 64);
    assert(msg != NULL);
    assert(strcmp(dbus_message_get_signature(msg), "ssa(ss)") == 0);
    assert(strcmp(dbus_message_get_member(msg), "HandleAction") == 0);
    assert(strcmp(dbus_message_get_destination(msg), "org.erikreider.swayosd-server") == 0);
    assert(strcmp(dbus_message_get_path(msg), "/org/erikreider/swayosd") == 0);
    assert(strcmp(dbus_message_get_interface(msg), "org.erikreider.swayosd") == 0);

    DBusMessageIter it, arr, st;
    assert(dbus_message_iter_init(msg, &it));
    const char *s1 = NULL, *s2 = NULL;
    dbus_message_iter_get_basic(&it, &s1);
    assert(s1 && strcmp(s1, "CUSTOM-PROGRESS") == 0);
    assert(dbus_message_iter_next(&it));
    dbus_message_iter_get_basic(&it, &s2);
    assert(s2 && strcmp(s2, "0.640") == 0);
    assert(dbus_message_iter_next(&it));
    assert(dbus_message_iter_get_arg_type(&it) == DBUS_TYPE_ARRAY);
    dbus_message_iter_recurse(&it, &arr);

    const char *k = NULL, *v = NULL;
    dbus_message_iter_recurse(&arr, &st);
    dbus_message_iter_get_basic(&st, &k);
    dbus_message_iter_next(&st);
    dbus_message_iter_get_basic(&st, &v);
    assert(strcmp(k, "CUSTOM-ICON") == 0 && strcmp(v, "audio-volume-high-symbolic") == 0);

    assert(dbus_message_iter_next(&arr));
    dbus_message_iter_recurse(&arr, &st);
    dbus_message_iter_get_basic(&st, &k);
    dbus_message_iter_next(&st);
    dbus_message_iter_get_basic(&st, &v);
    assert(strcmp(k, "CUSTOM-PROGRESS-TEXT") == 0 && strcmp(v, "Speaker 64%") == 0);
    dbus_message_unref(msg);

    /* Over-amplification >100% clamps bar fraction cleanly to 1.000 while keeping text 135% */
    DBusMessage *over = ps_osd_swayosd_build_msg(NULL, NULL, 135);
    assert(over != NULL);
    dbus_message_iter_init(over, &it);
    dbus_message_iter_next(&it);
    dbus_message_iter_get_basic(&it, &s2);
    assert(strcmp(s2, "1.000") == 0);
    dbus_message_unref(over);

    /* GNOME 49/50 Mutter.DisplayConfig Backlight (uaa{sv}) parse + SetBacklight */
    DBusMessage *mutter_rep = dbus_message_new_method_call(
        "org.gnome.Mutter.DisplayConfig", "/org/gnome/Mutter/DisplayConfig",
        "org.freedesktop.DBus.Properties", "Get");
    assert(mutter_rep != NULL);
    DBusMessageIter mi, mvar, mst, marr, mdict, mentry, mv;
    dbus_message_iter_init_append(mutter_rep, &mi);
    dbus_message_iter_open_container(&mi, DBUS_TYPE_VARIANT, "(uaa{sv})", &mvar);
    dbus_message_iter_open_container(&mvar, DBUS_TYPE_STRUCT, NULL, &mst);
    dbus_uint32_t serial = 42;
    dbus_message_iter_append_basic(&mst, DBUS_TYPE_UINT32, &serial);
    dbus_message_iter_open_container(&mst, DBUS_TYPE_ARRAY, "a{sv}", &marr);

    dbus_message_iter_open_container(&marr, DBUS_TYPE_ARRAY, "{sv}", &mdict);
    const char *k_conn = "connector", *v_conn = "eDP-1";
    dbus_message_iter_open_container(&mdict, DBUS_TYPE_DICT_ENTRY, NULL, &mentry);
    dbus_message_iter_append_basic(&mentry, DBUS_TYPE_STRING, &k_conn);
    dbus_message_iter_open_container(&mentry, DBUS_TYPE_VARIANT, "s", &mv);
    dbus_message_iter_append_basic(&mv, DBUS_TYPE_STRING, &v_conn);
    dbus_message_iter_close_container(&mentry, &mv);
    dbus_message_iter_close_container(&mdict, &mentry);

    const char *k_act = "active";
    dbus_bool_t v_act = TRUE;
    dbus_message_iter_open_container(&mdict, DBUS_TYPE_DICT_ENTRY, NULL, &mentry);
    dbus_message_iter_append_basic(&mentry, DBUS_TYPE_STRING, &k_act);
    dbus_message_iter_open_container(&mentry, DBUS_TYPE_VARIANT, "b", &mv);
    dbus_message_iter_append_basic(&mv, DBUS_TYPE_BOOLEAN, &v_act);
    dbus_message_iter_close_container(&mentry, &mv);
    dbus_message_iter_close_container(&mdict, &mentry);

    const char *k_min = "min", *k_max = "max", *k_val = "value";
    dbus_int32_t v_min = 8, v_max = 800, v_val = 404;
    dbus_message_iter_open_container(&mdict, DBUS_TYPE_DICT_ENTRY, NULL, &mentry);
    dbus_message_iter_append_basic(&mentry, DBUS_TYPE_STRING, &k_min);
    dbus_message_iter_open_container(&mentry, DBUS_TYPE_VARIANT, "i", &mv);
    dbus_message_iter_append_basic(&mv, DBUS_TYPE_INT32, &v_min);
    dbus_message_iter_close_container(&mentry, &mv);
    dbus_message_iter_close_container(&mdict, &mentry);

    dbus_message_iter_open_container(&mdict, DBUS_TYPE_DICT_ENTRY, NULL, &mentry);
    dbus_message_iter_append_basic(&mentry, DBUS_TYPE_STRING, &k_max);
    dbus_message_iter_open_container(&mentry, DBUS_TYPE_VARIANT, "i", &mv);
    dbus_message_iter_append_basic(&mv, DBUS_TYPE_INT32, &v_max);
    dbus_message_iter_close_container(&mentry, &mv);
    dbus_message_iter_close_container(&mdict, &mentry);

    dbus_message_iter_open_container(&mdict, DBUS_TYPE_DICT_ENTRY, NULL, &mentry);
    dbus_message_iter_append_basic(&mentry, DBUS_TYPE_STRING, &k_val);
    dbus_message_iter_open_container(&mentry, DBUS_TYPE_VARIANT, "i", &mv);
    dbus_message_iter_append_basic(&mv, DBUS_TYPE_INT32, &v_val);
    dbus_message_iter_close_container(&mentry, &mv);
    dbus_message_iter_close_container(&mdict, &mentry);

    dbus_message_iter_close_container(&marr, &mdict);
    dbus_message_iter_close_container(&mst, &marr);
    dbus_message_iter_close_container(&mvar, &mst);
    dbus_message_iter_close_container(&mi, &mvar);

    PsMutterBacklightState mb;
    assert(ps_gnome_parse_mutter_backlight(mutter_rep, &mb) == 0);
    assert(mb.serial == 42);
    assert(strcmp(mb.connector, "eDP-1") == 0);
    assert(mb.min_val == 8 && mb.max_val == 800 && mb.value == 404);
    dbus_message_unref(mutter_rep);

    DBusMessage *mset = ps_gnome_mutter_set_msg(mb.serial, mb.connector, 600);
    assert(mset != NULL);
    assert(strcmp(dbus_message_get_signature(mset), "usi") == 0);
    assert(strcmp(dbus_message_get_member(mset), "SetBacklight") == 0);
    dbus_message_unref(mset);

    printf("test_osd_dbus: all SwayOSD + GNOME Mutter DisplayConfig D-Bus wire assertions passed\n");
#else
    printf("test_osd_dbus: skipped (PRECISLIDE_HAVE_DBUS not enabled)\n");
#endif
    return 0;
}
