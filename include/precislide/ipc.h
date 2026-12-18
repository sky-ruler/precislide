#ifndef PRECISLIDE_IPC_H
#define PRECISLIDE_IPC_H

#include "precislide/types.h"
#include <stddef.h>
#include <sys/socket.h>
#include <sys/un.h>

#define PS_IPC_STREAM_MAX_CLIENTS 8

typedef enum {
    PS_IPC_NONE = 0,
    PS_IPC_START,
    PS_IPC_STOP,
    PS_IPC_STATUS,
    PS_IPC_RELOAD,
    PS_IPC_PING,
    PS_IPC_EXPLAIN,
    PS_IPC_PROFILE,
    PS_IPC_TARGETS
} PsIpcCmdType;

typedef struct {
    PsIpcCmdType type;
    PsTargetKind target;
    int dir_override; /* 0 = default, +1 = normal, -1 = inverted */
    char arg[64];
    struct sockaddr_un peer;
    socklen_t peer_len;
    int has_peer;
} PsIpcCommand;

typedef struct {
    int fd;
    int subscribed_telemetry;
    int dry_run;
    char inbuf[1024];
    size_t inlen;
} PsIpcStreamClient;

typedef struct {
    int listen_fd;
    char path[108];
    PsIpcStreamClient clients[PS_IPC_STREAM_MAX_CLIENTS];
} PsIpcStreamHub;

typedef enum {
    PS_STREAM_NONE = 0,
    PS_STREAM_HELLO,
    PS_STREAM_PROBE_TARGETS,
    PS_STREAM_SUBSCRIBE,
    PS_STREAM_RELOAD
} PsIpcStreamOpKind;

typedef struct {
    PsIpcStreamOpKind kind;
    int telemetry;
    int dry_run;
} PsIpcStreamOp;

typedef void (*PsIpcStreamLineCb)(void *ctx, PsIpcStreamClient *cli, const char *line);

int ps_ipc_acquire_lock(const char *lock_path);
void ps_ipc_release_lock(int lock_fd, const char *lock_path);

int ps_ipc_server_open(const char *socket_path);
void ps_ipc_server_close(int sfd, const char *socket_path);
int ps_ipc_server_recv(int sfd, PsIpcCommand *cmd);
int ps_ipc_server_reply(int sfd, const PsIpcCommand *cmd, const char *payload);
int ps_ipc_parse_message(const char *msg, PsIpcCommand *cmd);
int ps_ipc_parse_stream_op(const char *line, PsIpcStreamOp *op);

void ps_ipc_derive_stream_path(const char *dgram_path, char *out, size_t cap);
int ps_ipc_stream_open(PsIpcStreamHub *hub, const char *stream_path);
void ps_ipc_stream_close(PsIpcStreamHub *hub);
void ps_ipc_stream_accept(PsIpcStreamHub *hub);
void ps_ipc_stream_read_client(PsIpcStreamHub *hub, int idx, PsIpcStreamLineCb cb, void *ctx);
int ps_ipc_stream_send_line(PsIpcStreamClient *cli, const char *line, size_t len);
void ps_ipc_stream_broadcast_telemetry(PsIpcStreamHub *hub, const char *line, size_t len, int *any_dry_run_out);
int ps_ipc_stream_has_telemetry_subscribers(const PsIpcStreamHub *hub, int *any_dry_run_out);

#endif
