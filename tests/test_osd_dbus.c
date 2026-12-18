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

    printf("test_osd_dbus: all SwayOSD D-Bus wire assertions passed\n");
#else
    printf("test_osd_dbus: skipped (PRECISLIDE_HAVE_DBUS not enabled)\n");
#endif
    return 0;
}
