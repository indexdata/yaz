/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
/**
 * \file tcpdchk.c
 * \brief Implements TCP WRAPPER check.
 */

#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <winsock.h>
#endif

#if HAVE_SYS_TYPES_H
#include <sys/types.h>
#endif

#if HAVE_NETINET_IN_H
#include <netinet/in.h>
#endif

#if HAVE_ARPA_INET_H
#include <arpa/inet.h>
#endif

#if HAVE_SYS_SOCKET_H
/* freebsd wants this for AF_INET */
#include <sys/socket.h>
#endif

#if HAVE_NETDB_H
/* _GNU_SOURCE: for musl's netdb.h to expose gethostbyaddr */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <netdb.h>
#endif

#include "comstack-p.h"
#include <yaz/statserv.h>
#include <yaz/log.h>
#include <yaz/matchstr.h>


#if HAVE_TCPD_H
#include <syslog.h>
#include <tcpd.h>
#if YAZ_POSIX_THREADS
#include <pthread.h>
/* libwrap is not reentrant. The lookup of the client is outside this lock */
static pthread_mutex_t tcpd_mutex = PTHREAD_MUTEX_INITIALIZER;
#endif

int allow_severity = LOG_INFO;  /* not YLOG !! */
int deny_severity = LOG_WARNING;

/* returns 0 only if getaddrinfo has to look the name up, i.e. if it is not
   an address in any notation (127.0.0.1, 2130706433, 0x7f000001, ::1, ..) */
static int is_numeric_host(const char *name)
{
    struct addrinfo hints, *addresses = 0;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_NUMERICHOST;
    int r = getaddrinfo(name, 0, &hints, &addresses);
    if (!r)
        freeaddrinfo(addresses);
    return r != EAI_NONAME;
}

/* returns 1 if the lookup of name was for that very name, rather than for
   one from a search domain or the target of an alias */
static int is_canonical_host(const char *name, const struct addrinfo *ai)
{
    return !yaz_strcasecmp(name, "localhost") ||
        (ai->ai_canonname && !yaz_strcasecmp(name, ai->ai_canonname));
}

/* Returns name of the address, or STRING_UNKNOWN or STRING_PARANOID.
   Never trust a PTR name unless it resolves back to the address.
   libwrap does not verify a name that it is given, so make the
   same checks as its sock_hostname: the name must not be numeric,
   must be canonical and must fit, as libwrap truncates it. */
static const char *verified_name(const struct sockaddr *sa, int len,
                                 char *host_name, size_t size)
{
    struct addrinfo hints, *addresses = 0, *ai;
    int type = sa->sa_family;
    const char *name = STRING_PARANOID;

    if (getnameinfo(sa, len, host_name, size, 0, 0, NI_NAMEREQD))
        return STRING_UNKNOWN;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = type;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_CANONNAME;
    if (strlen(host_name) < STRING_LENGTH &&
        !is_numeric_host(host_name) &&
        !getaddrinfo(host_name, 0, &hints, &addresses))
    {
        ai = is_canonical_host(host_name, addresses) ? addresses : 0;
        for (; ai; ai = ai->ai_next)
        {
            if (ai->ai_family == AF_INET && type == AF_INET &&
                ai->ai_addrlen >= sizeof(struct sockaddr_in) &&
                !memcmp(&((const struct sockaddr_in *) sa)->sin_addr,
                        &((struct sockaddr_in *) ai->ai_addr)->sin_addr,
                        sizeof(struct in_addr)))
                name = host_name;
            else if (ai->ai_family == AF_INET6 && type == AF_INET6 &&
                     ai->ai_addrlen >= sizeof(struct sockaddr_in6) &&
                     !memcmp(&((const struct sockaddr_in6 *) sa)->sin6_addr,
                             &((struct sockaddr_in6 *) ai->ai_addr)->sin6_addr,
                             sizeof(struct in6_addr)))
                name = host_name;
        }
        freeaddrinfo(addresses);
    }
    return name;
}

/* libwrap calls this when a rule has the name of the server */
static void server_hostname(struct host_info *host)
{
    const struct sockaddr *sa =
        (const struct sockaddr *) host->request->server->sin;
    char host_name[NI_MAXHOST];

    request_set(host->request, RQ_SERVER_NAME,
                verified_name(sa, sa->sa_family == AF_INET ?
                              sizeof(struct sockaddr_in) :
                              sizeof(struct sockaddr_in6),
                              host_name, sizeof(host_name)), 0);
}

/* makes numeric host of an IPv4 or IPv6 address. Returns 0 if it is bad */
static int get_numeric_host(const char *addr, int len, int type,
                            char *host, size_t size)
{
    const struct sockaddr *sa = (const struct sockaddr *) addr;

    return addr && len >= (int) (type == AF_INET ?
                                 sizeof(struct sockaddr_in) :
                                 sizeof(struct sockaddr_in6)) &&
        sa->sa_family == type &&
        !getnameinfo(sa, len, host, size, 0, 0, NI_NUMERICHOST);
}

#endif

int check_ip_tcpd(void *cd, const char *addr, int len, int type)
{
    return yaz_check_ip_tcpd((const char *) cd, addr, len, type, 0, 0);
}

int yaz_check_ip_tcpd(const char *daemon_name,
                      const char *addr, int len, int type,
                      const char *local, int local_len)
{
#if HAVE_TCPD_H
    if ((type == AF_INET || type == AF_INET6) && daemon_name && *daemon_name)
    {
        struct request_info request_info;
        char host_name[NI_MAXHOST], host_addr[NI_MAXHOST];
        char local_addr[NI_MAXHOST];
        const char *name;
        int allowed;

        if (!get_numeric_host(addr, len, type, host_addr, sizeof(host_addr))
            || (local && !get_numeric_host(local, local_len, type,
                                           local_addr, sizeof(local_addr))))
        {
            yaz_log(YLOG_DEBUG, "access denied: bad address");
            return 1;
        }
        name = verified_name((const struct sockaddr *) addr, len,
                             host_name, sizeof(host_name));
#if YAZ_POSIX_THREADS
        pthread_mutex_lock(&tcpd_mutex);
#endif
        request_init(&request_info, RQ_DAEMON, daemon_name,
                     RQ_CLIENT_ADDR, host_addr, RQ_CLIENT_NAME, name, 0);
        if (type == AF_INET)
            request_set(&request_info, RQ_CLIENT_SIN,
                        (struct sockaddr_in *) addr, 0);
        if (local)
        {
            /* libwrap makes an ident query when it has both addresses and a
               rule has a user. Give the user, as it never did that here */
            request_set(&request_info, RQ_SERVER_ADDR, local_addr,
                        RQ_SERVER_SIN, (struct sockaddr_in *) local,
                        RQ_USER, STRING_UNKNOWN, 0);
            request_info.hostname = server_hostname;
        }
        allowed = hosts_access(&request_info);
#if YAZ_POSIX_THREADS
        pthread_mutex_unlock(&tcpd_mutex);
#endif
        yaz_log(YLOG_DEBUG, "access %s from %s",
                allowed ? "granted" : "denied",
                name == host_name ? host_name : host_addr);
        return allowed ? 0 : 1;
    }
#endif
    return 0;
}

/*
 * Local variables:
 * c-basic-offset: 4
 * c-file-style: "Stroustrup"
 * indent-tabs-mode: nil
 * End:
 * vim: shiftwidth=4 tabstop=8 expandtab
 */

