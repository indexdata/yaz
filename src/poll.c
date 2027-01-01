/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
/**
 * \file
 * \brief Select, poll wrapper
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif

/* makes select accept descriptors from FD_SETSIZE and up on macOS */
#ifndef _DARWIN_UNLIMITED_SELECT
#define _DARWIN_UNLIMITED_SELECT 1
#endif

#include <assert.h>
#include <string.h>
#include <errno.h>

#include <yaz/log.h>
#include <yaz/xmalloc.h>
#include <yaz/poll.h>

#if HAVE_SYS_TYPES_H
#include <sys/types.h>
#endif
#if HAVE_SYS_TIME_H
#include <sys/time.h>
#endif
#if HAVE_SYS_POLL_H
#include <sys/poll.h>
#endif
#if HAVE_SYS_SELECT_H
#include <sys/select.h>
#endif
#ifdef _WIN32
#if FD_SETSIZE < 512
#define FD_SETSIZE 512
#endif
#include <winsock.h>
#endif

/*
  On Unix, fd_set is a bitmap with room for descriptors below FD_SETSIZE,
  usually 1024. A process may have more than that, so yaz_poll_select uses
  arrays of fd_set that are long enough for the largest descriptor.
  On Windows, fd_set is a list of sockets and FD_SET checks its length. One
  is enough there.
*/
#ifdef _WIN32
#define FDS_INDEX(fd) 0
#define FDS_BIT(fd) (fd)
#else
#define FDS_INDEX(fd) ((fd) / FD_SETSIZE)
#define FDS_BIT(fd) ((fd) % FD_SETSIZE)
#endif

int yaz_poll_select(struct yaz_poll_fd *fds, int num_fds, int sec, int nsec)
{
    struct timeval tv;
    int i, r;
    int max_fd = 0;

    assert(num_fds >= 0);
    for (i = 0; i < num_fds; i++)
        if (max_fd < fds[i].fd)
            max_fd = fds[i].fd;

    size_t no_sets = FDS_INDEX(max_fd) + 1;
    fd_set *input = (fd_set *) xcalloc(3 * no_sets, sizeof(*input));
    fd_set *output = input + no_sets;
    fd_set *except = output + no_sets;

    for (i = 0; i < num_fds; i++)
    {
        enum yaz_poll_mask mask = fds[i].input_mask;
        int fd = fds[i].fd;

        /* Timeout events */
        if (fd < 0)
            continue;

        if (mask & yaz_poll_read)
            FD_SET(FDS_BIT(fd), &input[FDS_INDEX(fd)]);
        if (mask & yaz_poll_write)
            FD_SET(FDS_BIT(fd), &output[FDS_INDEX(fd)]);
        if (mask & yaz_poll_except)
            FD_SET(FDS_BIT(fd), &except[FDS_INDEX(fd)]);
    }
    tv.tv_sec = sec;
    tv.tv_usec = nsec / 1000;

#ifdef _WIN32
    if (!input->fd_count && !output->fd_count && !except->fd_count)
    {   /* Winsock select rejects three empty sets; wait as Unix does */
        Sleep(sec == -1 ? INFINITE : sec * 1000 + nsec / 1000000);
        r = 0;
    }
    else
        r = select(max_fd+1, input, output, except, (sec == -1 ? 0 : &tv));
#else
    r = select(max_fd+1, input, output, except, (sec == -1 ? 0 : &tv));
#endif
    if (r >= 0)
    {
        for (i = 0; i < num_fds; i++)
        {
            enum yaz_poll_mask mask = yaz_poll_none;
            int fd = fds[i].fd;
            if (!r)
                yaz_poll_add(mask, yaz_poll_timeout);
            else if (fd >= 0) {
                if (FD_ISSET(FDS_BIT(fd), &input[FDS_INDEX(fd)]))
                    yaz_poll_add(mask, yaz_poll_read);
                if (FD_ISSET(FDS_BIT(fd), &output[FDS_INDEX(fd)]))
                    yaz_poll_add(mask, yaz_poll_write);
                if (FD_ISSET(FDS_BIT(fd), &except[FDS_INDEX(fd)]))
                    yaz_poll_add(mask, yaz_poll_except);
            }
            fds[i].output_mask = mask;
        }
    }
    xfree(input);
    return r;
}

#if HAVE_SYS_POLL_H
int yaz_poll_poll(struct yaz_poll_fd *fds, int num_fds, int sec, int nsec)
{
    int i, r;
    struct pollfd *pollfds = 0;

    if (num_fds > 0)
        pollfds = (struct pollfd *) xmalloc(num_fds * sizeof *pollfds);

    assert(num_fds >= 0);
    for (i = 0; i < num_fds; i++)
    {
        enum yaz_poll_mask mask = fds[i].input_mask;
        int fd = fds[i].fd;
        short poll_events = 0;

        if (mask & yaz_poll_read)
            poll_events += POLLIN;
        if (mask & yaz_poll_write)
            poll_events += POLLOUT;
        if (mask & yaz_poll_except)
            poll_events += POLLERR;
        pollfds[i].fd = fd;
        pollfds[i].events = poll_events;
        pollfds[i].revents = 0;
    }
    r = poll(pollfds, num_fds, sec == -1 ? -1 : sec*1000 + nsec/1000000);
    if (r >= 0)
    {
        for (i = 0; i < num_fds; i++)
        {
            enum yaz_poll_mask mask = yaz_poll_none;
            if (!r)
                yaz_poll_add(mask, yaz_poll_timeout);
            else
            {
                if (pollfds[i].revents & POLLIN)
                    yaz_poll_add(mask, yaz_poll_read);
                if (pollfds[i].revents & POLLOUT)
                    yaz_poll_add(mask, yaz_poll_write);
                if (pollfds[i].revents & ~(POLLIN | POLLOUT))
                {
                    yaz_poll_add(mask, yaz_poll_except);
                }
            }
            fds[i].output_mask = mask;
        }
    }
    xfree(pollfds);
    return r;
}
#endif

int yaz_poll(struct yaz_poll_fd *fds, int num_fds, int sec, int nsec)
{
#if HAVE_SYS_POLL_H
    return yaz_poll_poll(fds, num_fds, sec, nsec);
#else
    return yaz_poll_select(fds, num_fds, sec, nsec);
#endif
}

/*
 * Local variables:
 * c-basic-offset: 4
 * c-file-style: "Stroustrup"
 * indent-tabs-mode: nil
 * End:
 * vim: shiftwidth=4 tabstop=8 expandtab
 */

