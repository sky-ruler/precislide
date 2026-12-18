#include "precislide/ipc.h"
#include "precislide/log.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    static int log_silenced = 0;
    if (!log_silenced) {
        ps_log_set_level(PS_LOG_ERROR);
        log_silenced = 1;
    }

    char buf[1024];
    size_t n = size < sizeof(buf) - 1 ? size : sizeof(buf) - 1;
    if (n > 0 && data) memcpy(buf, data, n);
    buf[n] = '\0';

    PsIpcCommand cmd;
    ps_ipc_parse_message(buf, &cmd);

    PsIpcStreamOp op;
    ps_ipc_parse_stream_op(buf, &op);

    char spath[108];
    ps_ipc_derive_stream_path(buf, spath, sizeof(spath));
    return 0;
}
