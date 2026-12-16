#define _POSIX_C_SOURCE 200809L
#include "precislide/worker.h"

#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/eventfd.h>
#include <unistd.h>

#define WORKER_SLOTS 8

struct PsAsyncWorker {
    int efd;
    pthread_t thread;
    pthread_mutex_t mu;
    int stop;
    int pending[WORKER_SLOTS];
    int values[WORKER_SLOTS];
    uint64_t executed;
    PsWorkerApplyFn fn;
    void *fn_ctx;
};

static void *worker_main(void *arg) {
    PsAsyncWorker *w = (PsAsyncWorker *)arg;
    while (1) {
        uint64_t cnt = 0;
        ssize_t n = read(w->efd, &cnt, sizeof(cnt));
        if (n < 0) continue;

        int local_pending[WORKER_SLOTS] = {0};
        int local_values[WORKER_SLOTS] = {0};
        int should_stop = 0;

        pthread_mutex_lock(&w->mu);
        should_stop = w->stop;
        for (int i = 0; i < WORKER_SLOTS; i++) {
            if (w->pending[i]) {
                local_pending[i] = 1;
                local_values[i] = w->values[i];
                w->pending[i] = 0;
            }
        }
        pthread_mutex_unlock(&w->mu);

        for (int i = 0; i < WORKER_SLOTS; i++) {
            if (local_pending[i] && w->fn) {
                w->fn(w->fn_ctx, i, local_values[i]);
                pthread_mutex_lock(&w->mu);
                w->executed++;
                pthread_mutex_unlock(&w->mu);
            }
        }

        if (should_stop) break;
    }
    return NULL;
}

PsAsyncWorker *ps_worker_create(PsWorkerApplyFn fn, void *ctx) {
    PsAsyncWorker *w = calloc(1, sizeof(*w));
    if (!w) return NULL;
    w->efd = eventfd(0, EFD_CLOEXEC);
    if (w->efd < 0) {
        free(w);
        return NULL;
    }
    pthread_mutex_init(&w->mu, NULL);
    w->fn = fn;
    w->fn_ctx = ctx;
    if (pthread_create(&w->thread, NULL, worker_main, w) != 0) {
        pthread_mutex_destroy(&w->mu);
        close(w->efd);
        free(w);
        return NULL;
    }
    return w;
}

void ps_worker_destroy(PsAsyncWorker *w) {
    if (!w) return;
    pthread_mutex_lock(&w->mu);
    w->stop = 1;
    pthread_mutex_unlock(&w->mu);

    uint64_t one = 1;
    ssize_t unused = write(w->efd, &one, sizeof(one));
    (void)unused;

    pthread_join(w->thread, NULL);
    pthread_mutex_destroy(&w->mu);
    close(w->efd);
    free(w);
}

int ps_worker_submit(PsAsyncWorker *w, int job_type, int value) {
    if (!w || job_type < 0 || job_type >= WORKER_SLOTS) return -1;
    pthread_mutex_lock(&w->mu);
    w->pending[job_type] = 1;
    w->values[job_type] = value;
    pthread_mutex_unlock(&w->mu);

    uint64_t one = 1;
    ssize_t n = write(w->efd, &one, sizeof(one));
    return n == sizeof(one) ? 0 : -1;
}

uint64_t ps_worker_executed_count(PsAsyncWorker *w) {
    if (!w) return 0;
    pthread_mutex_lock(&w->mu);
    uint64_t out = w->executed;
    pthread_mutex_unlock(&w->mu);
    return out;
}
