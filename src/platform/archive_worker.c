#include "archive_worker.h"
#include "resources/archive_io.h"
#include <SDL3/SDL_mutex.h>
#include <SDL3/SDL_thread.h>
#include <assert.h>

static struct {
    SDL_Thread *thread;
    SDL_Semaphore *request,*complete;
    void *destination;
    uint32_t offset,bytes,actual;
} worker;

/* Each signal transfers the request and its destination to the other
   thread. A null destination tells the idle worker to quit. */
static int SDLCALL read_archive(void *unused) {
    (void)unused;
    for (;;) {
        SDL_WaitSemaphore(worker.request);
        if (!worker.destination) return 0;
        worker.actual=fc_archive_read(worker.offset,worker.destination,worker.bytes);
        SDL_SignalSemaphore(worker.complete);
    }
}

void fc_archive_worker_start(void) {
    if (worker.thread) return;
    worker.request=SDL_CreateSemaphore(0);
    worker.complete=SDL_CreateSemaphore(0);
    if (worker.request && worker.complete)
        worker.thread=SDL_CreateThread(read_archive,"archive",NULL);
    /* If the OS cannot create the worker, the caller can still read
       local data synchronously using the same completion rules. */
    if (!worker.thread) fc_archive_worker_stop();
}

void fc_archive_worker_submit(uint32_t offset,void *destination,uint32_t bytes) {
    assert(destination && !worker.destination);
    worker.destination=destination;
    worker.offset=offset;
    worker.bytes=bytes;
    if (worker.thread) SDL_SignalSemaphore(worker.request);
    else worker.actual=fc_archive_read(offset,destination,bytes);
}

int fc_archive_worker_finish(int timeout,uint32_t *actual) {
    assert(worker.destination);
    if (worker.thread) {
        if (timeout<0) SDL_WaitSemaphore(worker.complete);
        else if (!SDL_WaitSemaphoreTimeout(worker.complete,timeout)) return 0;
    }
    *actual=worker.actual;
    worker.destination=NULL;
    return 1;
}

void fc_archive_worker_stop(void) {
    if (worker.thread) {
        uint32_t ignored;
        if (worker.destination) fc_archive_worker_finish(-1,&ignored);
        SDL_SignalSemaphore(worker.request);
        SDL_WaitThread(worker.thread,NULL);
    }
    if (worker.complete) SDL_DestroySemaphore(worker.complete);
    if (worker.request) SDL_DestroySemaphore(worker.request);
    worker.thread=NULL;
    worker.destination=NULL;
    worker.request=worker.complete=NULL;
}
