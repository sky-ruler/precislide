#define _POSIX_C_SOURCE 200809L
#include "precislide/backends.h"
#include "precislide/ipc.h"

#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

static void test_callback(void *ctx, PsIpcStreamClient *cli, const char *line) {
    int *seen = (int *)ctx;
    if (strstr(line, "\"subscribe\"") != NULL) {
        cli->subscribed_telemetry = 1;
        cli->dry_run = (strstr(line, "\"dry_run\":true") != NULL) ? 1 : 0;
        (*seen)++;
    }
}

int main(void) {
    /* 1. Stream path derivation */
    char sp[108] = "";
    ps_ipc_derive_stream_path("/tmp/precislide-999.sock", sp, sizeof(sp));
    assert(strcmp(sp, "/tmp/precislide-999-ctl.sock") == 0);

    /* 2. IPC v2 DGRAM target commands */
    PsIpcCommand cmd;
    assert(ps_ipc_parse_message("start app_vol:spotify dir=-1", &cmd) == 0);
    assert(cmd.type == PS_IPC_START && cmd.target == PS_TARGET_APP_VOL);
    assert(strcmp(cmd.arg, "spotify") == 0 && cmd.dir_override == -1);

    assert(ps_ipc_parse_message("start media_scrub", &cmd) == 0);
    assert(cmd.type == PS_IPC_START && cmd.target == PS_TARGET_MEDIA_SCRUB);

    assert(ps_ipc_parse_message("targets", &cmd) == 0);
    assert(cmd.type == PS_IPC_TARGETS);
    assert(ps_ipc_parse_message("stopped", &cmd) == -1);

    PsIpcStreamOp op;
    assert(ps_ipc_parse_stream_op("{\"op\":\"hello\"}", &op) == 0 && op.kind == PS_STREAM_HELLO);
    assert(ps_ipc_parse_stream_op("{\"op\":\"probe_targets\"}", &op) == 0 && op.kind == PS_STREAM_PROBE_TARGETS);
    assert(ps_ipc_parse_stream_op("{\"op\":\"subscribe\",\"telemetry\":false,\"dry_run\":true}", &op) == 0 &&
           op.kind == PS_STREAM_SUBSCRIBE && op.telemetry == 0 && op.dry_run == 1);
    assert(ps_ipc_parse_stream_op("{\"op\":\"reload\"}", &op) == 0 && op.kind == PS_STREAM_RELOAD);
    assert(ps_ipc_parse_stream_op("{\"op\":\"unknown\"}", &op) == -1);

    /* 3. Per-app PipeWire/Pulse stream matching */
    PsAudioEntry se = {
        .id = 42, .pid = 4242, .pct = 75.0, .is_stream = 1,
        .app_name = "Spotify", .binary = "spotify", .media = "Track 1"
    };
    assert(ps_audio_match_entry(&se, "focused", 4242, NULL) == 1);
    assert(ps_audio_match_entry(&se, "focused", 9999, "spotify") == 1);
    assert(ps_audio_match_entry(&se, "focused", 9999, "konsole") == 0);
    assert(ps_audio_match_entry(&se, "spot", 0, NULL) == 1);

    /* 4. Non-blocking SOCK_STREAM hub accept + NDJSON subscribe + broadcast */
    const char *sock_path = "/tmp/precislide-test-ipc2-ctl.sock";
    PsIpcStreamHub hub;
    assert(ps_ipc_stream_open(&hub, sock_path) == 0);

    int cfd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    assert(cfd >= 0);
    struct sockaddr_un addr = {0};
    addr.sun_family = AF_UNIX;
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", sock_path);
    assert(connect(cfd, (const struct sockaddr *)&addr, sizeof(addr)) == 0);

    ps_ipc_stream_accept(&hub);
    const char *sub = "{\"op\":\"subscribe\",\"telemetry\":true,\"dry_run\":true}\n";
    assert(write(cfd, sub, strlen(sub)) == (ssize_t)strlen(sub));

    int seen = 0;
    for (int i = 0; i < PS_IPC_STREAM_MAX_CLIENTS; i++) {
        if (hub.clients[i].fd >= 0) ps_ipc_stream_read_client(&hub, i, test_callback, &seen);
    }
    assert(seen == 1);

    int dry = 0;
    assert(ps_ipc_stream_has_telemetry_subscribers(&hub, &dry) == 1 && dry == 1);

    const char *frame = "{\"op\":\"frame\",\"cx\":50.0}\n";
    ps_ipc_stream_broadcast_telemetry(&hub, frame, strlen(frame), NULL);

    char rbuf[128] = {0};
    ssize_t rn = read(cfd, rbuf, sizeof(rbuf) - 1);
    assert(rn > 0 && strstr(rbuf, "\"cx\":50.0") != NULL);

    close(cfd);
    ps_ipc_stream_close(&hub);

    printf("test_ipc_v2: all assertions passed\n");
    return 0;
}
