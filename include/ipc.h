#ifndef PRECISLIDE_IPC_H
#define PRECISLIDE_IPC_H

#include "precislide.h"
#include <sys/socket.h>
#include <sys/un.h>

typedef enum {
    IPC_CMD_NONE = 0,
    IPC_CMD_START,
    IPC_CMD_STOP,
    IPC_CMD_STATUS,
    IPC_CMD_RELOAD,
    IPC_CMD_PING
} IpcCommandType;

typedef struct {
    IpcCommandType type;
    PrecislideTarget target;
    int dir_override; /* 0 = default, +1 = normal, -1 = inverted */
    struct sockaddr_un peer;
    socklen_t peer_len;
    int has_peer;
} IpcCommand;

int ipc_server_open(const char *socket_path);
void ipc_server_close(int sfd, const char *socket_path);
int ipc_server_recv(int sfd, IpcCommand *cmd);
int ipc_server_reply(int sfd, const IpcCommand *cmd, const char *payload);
int ipc_parse_message(const char *msg, IpcCommand *cmd);

#endif
