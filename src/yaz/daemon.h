/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */

/**
 * \file daemon.h
 * \brief Unix daemon management
 */

#ifndef YAZ_DAEMON_H
#define YAZ_DAEMON_H

#include <stdio.h>
#include <yaz/yconfig.h>

YAZ_BEGIN_CDECL

#define YAZ_DAEMON_FORK 1
#define YAZ_DAEMON_DEBUG 2
#define YAZ_DAEMON_KEEPALIVE 4
#define YAZ_DAEMON_LOG_REOPEN 8

/** \brief daemon utility.
    \param progname program name for logging purposes.
    \param flags flags which is a bit-wise combination of YAZ_DAEMON_..
    \param work working handler (which may be running in different process)
    \param data opaque data to be passed to work handler
    \param pidfile filename with Process-ID (NULL for no file)
    \param uid account name for handler (NULL to keep the caller identity)
    \returns 0 for success, non-zero for failure.

    This function puts calls work handler which is supposed to carry
    out a daemon service with a possible changed User ID and in a
    child process. When uid is supplied outside debug mode, supplementary
    groups are initialized for that account, then its primary group ID and
    user ID are set, before invoking work. This normally requires root
    privileges, even when naming the current account. Failure to resolve
    the account or set any part of its identity prevents service startup.
    Platforms without the required APIs reject identity switching.

    Flag YAZ_DAEMON_FORK: Puts the service in the background on Unix.

    Flag YAZ_DAEMON_DEBUG: Puts the service in debug mode (no fork at all).
    The uid parameter is ignored in this mode; the caller identity is kept.

    Flag YAZ_DAEMON_KEEPALIVE: Repeatedly calls work handler if it makes a
    "fatal" error.

    Flag YAZ_DAEMON_LOG_REOPEN: Re-opens yaz log if SIGHUP is received
*/
YAZ_EXPORT
int yaz_daemon(const char *progname,
               unsigned int flags,
               void (*work)(void *data), void *data,
               const char *pidfile, const char *uid);

/** \brief stop daemon - stop parent process

    This function sends a signal to the parent keepalive process that
    makes it exit immediately - without waiting. If there's no parent
    keepalive process, this function does nothing. SHould be called
    when the child process has freed resources, such as listening socket.
    But the child process may continue running.
*/
YAZ_EXPORT
void yaz_daemon_stop(void);

YAZ_END_CDECL

#endif
/*
 * Local variables:
 * c-basic-offset: 4
 * c-file-style: "Stroustrup"
 * indent-tabs-mode: nil
 * End:
 * vim: shiftwidth=4 tabstop=8 expandtab
 */

