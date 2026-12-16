#ifndef PRECISLIDE_IPC_H
#define PRECISLIDE_IPC_H

#include "precislide/types.h"
#include <sys/socket.h>
#include <sys/un.h>

typedef enum {
    PS_IPC_NONE = 0,
    PS_IPC_START,
    PS_IPC_STOP,
    PS_IPC_STATUS,
    PS_IPC_RELOAD,
    PS_IPC_PING,
    PS_IPC_EXPLAIN,
    PS_IPC_PROFILE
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

int ps_ipc_acquire_lock(const char *lock_path);
void ps_ipc_release_lock(int lock_fd, const char *lock_path);

int ps_ipc_server_open(const char *socket_path);
void ps_ipc_server_close(int sfd, const char *socket_path);
int ps_ipc_server_recv(int sfd, PsIpcCommand *cmd);
int ps_ipc_server_reply(int sfd, const PsIpcCommand *cmd, const char *payload);
int ps_ipc_parse_message(const char *msg, PsIpcCommand *cmd);

#endif
