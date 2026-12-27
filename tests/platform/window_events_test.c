#include "platform/window_events.h"
#include "core/play_session.h"

#include <stdio.h>
#include <stdlib.h>

static int order, close_pending;
#define CHECK(ok) do { if (!(ok)) { fprintf(stderr, "line %d, step %d\n", __LINE__, order); exit(1); } } while (0)

void fc_session_pump(void) {
    CHECK(order == 0);
    order = 1;
}
int fc_window_drain(void) {
    CHECK(order == 1);
    order = 2;
    return close_pending;
}
void fc_request_exit(void) {
    CHECK(order == 2 && close_pending);
    order = 3;
}

int main(void) {
    for (close_pending = 0; close_pending <= 1; ++close_pending) {
        order = 0;
        CHECK(fc_poll_quit() == close_pending && order == 2);
        order = 0;
        fc_process_events();
        CHECK(order == 2 + close_pending);
    }
    return 0;
}
