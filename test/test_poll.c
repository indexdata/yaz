/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <yaz/test.h>
#include <yaz/poll.h>

#ifndef _WIN32
#include <unistd.h>
#include <sys/types.h>
#include <sys/time.h>
#include <sys/resource.h>
#include <sys/select.h>

/* No header declares it. yaz_poll would use poll on most systems. */
int yaz_poll_select(struct yaz_poll_fd *fds, int num_fds, int sec, int nsec);

static void check_pipe(int read_fd, int write_fd)
{
    struct yaz_poll_fd fds[3];
    int p[2];

    YAZ_CHECK_EQ(pipe(p), 0);
    YAZ_CHECK_EQ(dup2(p[0], read_fd), read_fd);
    YAZ_CHECK_EQ(dup2(p[1], write_fd), write_fd);

    fds[0].fd = read_fd;
    fds[0].input_mask = yaz_poll_read;
    fds[1].fd = -1;
    fds[1].input_mask = yaz_poll_none;
    fds[2].fd = write_fd;
    fds[2].input_mask = yaz_poll_write;

    YAZ_CHECK_EQ(yaz_poll_select(fds, 2, 0, 0), 0);
    YAZ_CHECK_EQ(fds[0].output_mask, yaz_poll_timeout);

    YAZ_CHECK_EQ(yaz_poll_select(fds, 3, 0, 0), 1);
    YAZ_CHECK_EQ(fds[0].output_mask, yaz_poll_none);
    YAZ_CHECK_EQ(fds[1].output_mask, yaz_poll_none);
    YAZ_CHECK_EQ(fds[2].output_mask, yaz_poll_write);

    YAZ_CHECK_EQ(write(p[1], "", 1), 1);
    YAZ_CHECK_EQ(yaz_poll_select(fds, 3, 0, 0), 2);
    YAZ_CHECK_EQ(fds[0].output_mask, yaz_poll_read);
    YAZ_CHECK_EQ(fds[2].output_mask, yaz_poll_write);

    close(p[0]);
    close(p[1]);
    close(read_fd);
    close(write_fd);
}

static int raise_fd_limit(rlim_t limit)
{
    struct rlimit rl;

    if (getrlimit(RLIMIT_NOFILE, &rl))
        return -1;
    if (rl.rlim_cur >= limit)
        return 0;
    rl.rlim_cur = limit;
    return setrlimit(RLIMIT_NOFILE, &rl);
}
#endif

int main(int argc, char **argv)
{
    YAZ_CHECK_INIT(argc, argv);
#ifndef _WIN32
    check_pipe(100, 101);
    if (raise_fd_limit(3 * FD_SETSIZE) == 0)
    {
        check_pipe(FD_SETSIZE - 1, FD_SETSIZE);
        check_pipe(FD_SETSIZE, FD_SETSIZE - 1);
        check_pipe(2 * FD_SETSIZE + 1, 100);
        check_pipe(100, 3 * FD_SETSIZE - 1);
    }
#endif
    YAZ_CHECK_TERM;
}

/*
 * Local variables:
 * c-basic-offset: 4
 * c-file-style: "Stroustrup"
 * indent-tabs-mode: nil
 * End:
 * vim: shiftwidth=4 tabstop=8 expandtab
 */
