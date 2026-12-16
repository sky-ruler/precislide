#ifndef PRECISLIDE_WORKER_H
#define PRECISLIDE_WORKER_H

#include <stdint.h>

typedef void (*PsWorkerApplyFn)(void *ctx, int job_type, int value);

typedef struct PsAsyncWorker PsAsyncWorker;

/* Start a lightweight async coalesce-latest worker thread woken via eventfd. */
PsAsyncWorker *ps_worker_create(PsWorkerApplyFn fn, void *ctx);
void ps_worker_destroy(PsAsyncWorker *w);

/* Submit latest value for slot/job_type cleanly without blocking caller (< 1 us). */
int ps_worker_submit(PsAsyncWorker *w, int job_type, int value);
uint64_t ps_worker_executed_count(PsAsyncWorker *w);

#endif
