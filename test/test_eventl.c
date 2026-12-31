/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <errno.h>
#include <time.h>
#include <yaz/errno.h>
#include <yaz/test.h>
#include <yaz/poll.h>
#include "../src/eventl.h"

/* The simulated clock and socket make the tests deterministic without sleep. */
static time_t clock_now;
static int ready;
static int scenario;
static int inputs;
static int outputs;
static int timeouts;
static int first_wait;
static int removals;
static int poll_errors;

/* Simulated channels are not registered with the server's thread list.
   In particular, its Windows critical section is not initialized here. */
static void test_eventl_remove(IOCHAN chan)
{
    YAZ_CHECK(chan->destroyed);
    removals++;
}

time_t test_eventl_time(time_t *result)
{
    if (result)
        *result = clock_now;
    return clock_now;
}

int test_eventl_poll(struct yaz_poll_fd *fds, int num_fds, int sec, int nsec)
{
    if (first_wait == -1)
        first_wait = sec;
    if (sec > 0)
        clock_now++;
    if (poll_errors > 0)
    {
        poll_errors--;
        yaz_set_errno(EINVAL);
        return -1;
    }
    for (int i = 0; i < num_fds; i++)
        fds[i].output_mask = ready ? fds[i].input_mask : yaz_poll_none;
    return ready ? num_fds : 0;
}

/* Rename calls after loading the system headers: on Windows, renaming time
   in <time.h> would declare the mock as an imported CRT function. Embed the
   event loop so the test also works without library symbol interposition. */
#undef HAVE_CONFIG_H
#define time test_eventl_time
#define yaz_poll test_eventl_poll
#define statserv_remove test_eventl_remove
#include "../src/eventl.c"

static void callback(IOCHAN chan, int event)
{
    if (event == EVENT_INPUT)
    {
        inputs++;
        if (scenario == 1 && clock_now == 102)
            chan->deadline = 0; /* first request completed */
        if (scenario == 1 && clock_now == 104)
            chan->deadline = clock_now + 3; /* next partial request */
    }
    else if (event == EVENT_OUTPUT)
        outputs++;
    else if (event == EVENT_TIMEOUT)
    {
        timeouts++;
        iochan_destroy(chan);
    }
}

static void run(int which, time_t deadline, int idle, int activity,
                time_t expected_time, int expected_inputs, int expected_wait)
{
    scenario = which;
    ready = activity;
    clock_now = 100;
    inputs = outputs = timeouts = removals = 0;
    first_wait = -1;
    IOCHAN chan = iochan_create(-1, callback, EVENT_INPUT | EVENT_OUTPUT, 0);
    iochan_settimeout(chan, idle);
    chan->deadline = deadline;
    iochan_event_loop(&chan, 0);
    YAZ_CHECK(chan == 0);
    YAZ_CHECK_EQ(clock_now, expected_time);
    YAZ_CHECK_EQ(inputs, expected_inputs);
    YAZ_CHECK_EQ(outputs, expected_inputs);
    YAZ_CHECK_EQ(timeouts, 1);
    YAZ_CHECK_EQ(removals, 1);
    YAZ_CHECK_EQ(first_wait, expected_wait);
}

static void run_poll_error(int force_event, int destroyed)
{
    scenario = ready = 0;
    inputs = outputs = timeouts = removals = 0;
    poll_errors = 10;
    IOCHAN chan = iochan_create(-1, callback, 0, 0);
    iochan_setevent(chan, force_event);
    chan->destroyed = destroyed;
    iochan_event_loop(&chan, 0);
    YAZ_CHECK(chan == 0);
    YAZ_CHECK_EQ(poll_errors, 9);
    YAZ_CHECK_EQ(inputs + outputs, 0);
    YAZ_CHECK_EQ(timeouts, !destroyed);
    YAZ_CHECK_EQ(removals, 1);
}

int main(int argc, char **argv)
{
    YAZ_CHECK_INIT(argc, argv);
    YAZ_CHECK_LOG();
    /* Continuous input and output must not extend a request deadline. */
    run(0, 103, 2, 1, 103, 2, 2);
    /* A completed request allows the next request a fresh deadline. */
    run(1, 103, 2, 1, 107, 6, 2);
    /* An idle handshake expires even without socket events. */
    run(0, 103, 60, 0, 103, 0, 3);
    /* An expired deadline takes precedence over readable/writable data. */
    run(0, 99, 60, 1, 100, 0, 0);
    /* Ordinary idle timeouts still work when no request is incomplete. */
    run(0, 0, 2, 0, 102, 0, 2);
    /* A deadline and an idle timeout are met although every poll fails. */
    poll_errors = 10;
    run(0, 103, 60, 1, 103, 0, 3);
    YAZ_CHECK_EQ(poll_errors, 7);
    poll_errors = 10;
    run(0, 0, 2, 0, 102, 0, 2);
    YAZ_CHECK_EQ(poll_errors, 8);
    /* One failed poll delays neither a forced timeout nor a removal. */
    run_poll_error(EVENT_TIMEOUT, 0);
    run_poll_error(0, 1);
    YAZ_CHECK_TERM;
}
