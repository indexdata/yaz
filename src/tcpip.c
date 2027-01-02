/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
/**
 * \file tcpip.c
 * \brief Implements TCP/IP + SSL COMSTACK.
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <yaz/yconfig.h>

#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <stdlib.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#if HAVE_SYS_TYPES_H
#include <sys/types.h>
#endif
#if HAVE_SYS_TIME_H
#include <sys/time.h>
#endif
#if HAVE_UNISTD_H
#include <unistd.h>
#endif
#if YAZ_POSIX_THREADS
#include <pthread.h>
#endif
#include <yaz/thread_create.h>
#include <yaz/log.h>
#include <yaz/wrbuf.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#endif

#if HAVE_NETINET_IN_H
#include <netinet/in.h>
#endif
#if HAVE_NETDB_H
#include <netdb.h>
#endif
#if HAVE_ARPA_INET_H
#include <arpa/inet.h>
#endif
#if HAVE_NETINET_TCP_H
#include <netinet/tcp.h>
#endif
#if HAVE_SYS_SOCKET_H
#include <sys/socket.h>
#endif
#if HAVE_SYS_WAIT_H
#include <sys/wait.h>
#endif

#if HAVE_GNUTLS_H
#include <gnutls/x509.h>
#include <gnutls/gnutls.h>
#endif

#include <limits.h>

#include <yaz/base64.h>
#include "comstack-p.h"
#include <yaz/errno.h>
#include <yaz/tcpip.h>
#include <yaz/snprintf.h>
#include <yaz/zgdu.h>

#ifndef _WIN32
#define RESOLVER_THREAD 1
#endif

#if HAVE_GNUTLS_H
#if GNUTLS_VERSION_NUMBER >= 0x030109
#define SET_GNUTLS_SOCKET(ses, socket) gnutls_transport_set_int(ses, socket)
#else
#define SET_GNUTLS_SOCKET(ses, socket) \
    gnutls_transport_set_ptr(ses, (gnutls_transport_ptr_t) (size_t)  socket)
#endif
#endif

static void tcpip_close(COMSTACK h);
static int tcpip_put(COMSTACK h, char *buf, int size);
static int tcpip_get(COMSTACK h, char **buf, int *bufsize);
static int tcpip_connect(COMSTACK h, void *address);
static int tcpip_more(COMSTACK h);
static int tcpip_rcvconnect(COMSTACK h);
static int tcpip_bind(COMSTACK h, void *address, int mode);
static int tcpip_listen(COMSTACK h, char *raddr, int *addrlen,
                 int (*check_ip)(void *cd, const char *a, int len, int type),
                 void *cd);
static int tcpip_set_blocking(COMSTACK p, int blocking);

struct addrinfo *tcpip_getaddrinfo(const char *str, const char *port,
                                   int *ipv6_only);

static COMSTACK tcpip_accept(COMSTACK h);
static const char *tcpip_addrstr(COMSTACK h);
static void *tcpip_straddr(COMSTACK h, const char *str);

#ifndef YAZ_SOCKLEN_T
#define YAZ_SOCKLEN_T int
#endif

#if HAVE_GNUTLS_H
struct tcpip_cred_ptr {
    gnutls_certificate_credentials_t xcred;
    int ref; /* protected by tcpip_cred_mutex */
};
#if YAZ_POSIX_THREADS
/* a listener and the sessions it accepted may run in different threads */
static pthread_mutex_t tcpip_cred_mutex = PTHREAD_MUTEX_INITIALIZER;
#endif
static void tcpip_release_cred(struct tcpip_cred_ptr **ptr);

#endif
/* this state is used for both SSL and straight TCP/IP */
typedef struct tcpip_state
{
    char *altbuf; /* alternate buffer for surplus data */
    int altsize;  /* size as xmalloced */
    int altlen;   /* length of data or 0 if none */

    int written;  /* -1 if we aren't writing */
    int towrite;  /* to verify against user input */
    int head_only; /* HTTP message is complete without content */
    struct yaz_cs_complete_state complete_state;
    char *bind_host;
    char *host_port;
    struct addrinfo *ai;
    struct addrinfo *ai_connect;
    int cont_trying; /* cont_connect is trying an address */
    struct addrinfo *ai_bind; /* addresses that bind_host resolved to */
    int ipv6_only;
#if RESOLVER_THREAD
    int pipefd[2];
    const char *port;
    yaz_thread_t thread_id;
#endif
    char buf[128]; /* returned by cs_addrstr */
#if HAVE_GNUTLS_H
    struct tcpip_cred_ptr *cred_ptr;
    gnutls_session_t session;
    int yaz_pem_default;
    char cert_fname[256];
    char key_fname[256];
    char *cafile;
    int use_bye;
#endif
    char *connect_host;
    int connect_phase;
    WRBUF connect_request;
    char *connect_response_buf;
    int connect_response_len;
    WRBUF error_details; /* additional information for the current error */
} tcpip_state;

static int log_level = 0;

static int tcpip_init(void)
{
    static int log_level_set = 0;
#ifdef _WIN32
    static int initialized = 0;
#endif
    yaz_init_globals();
#ifdef _WIN32
    if (!initialized)
    {
        WORD requested;
        WSADATA wd;

        requested = MAKEWORD(1, 1);
        if (WSAStartup(requested, &wd))
            return 0;
        initialized = 1;
    }
#endif
    if (!log_level_set)
    {
        log_level = yaz_log_module_level("comstack");
        log_level_set = 1;
    }
    return 1;
}

static struct tcpip_state *tcpip_state_create(void)
{
    tcpip_state *sp = (struct tcpip_state *) xmalloc(sizeof(*sp));

    sp->altbuf = 0;
    sp->altsize = sp->altlen = 0;
    sp->towrite = sp->written = -1;
    sp->head_only = 0;
    yaz_cs_complete_reset(&sp->complete_state);
    sp->bind_host = 0;
    sp->host_port = 0;
    sp->ai = 0;
    sp->ai_connect = 0;
    sp->cont_trying = 0;
    sp->ai_bind = 0;
#if RESOLVER_THREAD
    sp->pipefd[0] = sp->pipefd[1] = -1;
    sp->port = 0;
#endif

#if HAVE_GNUTLS_H
    sp->cafile = 0;
    sp->cred_ptr = 0;
    sp->session = 0;
    sp->cert_fname[0] = '\0';
    sp->key_fname[0] = '\0';
    sp->use_bye = 0;
    sp->yaz_pem_default = 1;
#endif
    sp->connect_host = 0;
    sp->connect_phase = 0;
    sp->connect_request = 0;
    sp->connect_response_buf = 0;
    sp->connect_response_len = 0;
    sp->error_details = wrbuf_alloc();
    return sp;
}

static void tcpip_state_destroy(tcpip_state *sp)
{
#if HAVE_GNUTLS_H
    if (sp->session)
        gnutls_deinit(sp->session);
    tcpip_release_cred(&sp->cred_ptr);
    xfree(sp->cafile);
#endif
    if (sp->ai)
        freeaddrinfo(sp->ai);
    if (sp->ai_bind)
        freeaddrinfo(sp->ai_bind);
    xfree(sp->altbuf);
    xfree(sp->bind_host);
    xfree(sp->host_port);
    xfree(sp->connect_host);
    wrbuf_destroy(sp->connect_request);
    xfree(sp->connect_response_buf);
    wrbuf_destroy(sp->error_details);
    xfree(sp);
}

/*
 * This function is always called through the cs_create() macro.
 * s >= 0: socket has already been established for us.
 */
COMSTACK tcpip_type(int s, int flags, int protocol, void *vp)
{
    COMSTACK p;

    if (!tcpip_init())
        return 0;
    if (!(p = (struct comstack *)xmalloc(sizeof(struct comstack))))
        return 0;

    p->cprivate = tcpip_state_create();
    p->flags = flags;

    p->io_pending = 0;
    p->iofile = s;
    p->type = tcpip_type;
    p->protocol = (enum oid_proto) protocol;

    p->f_connect = tcpip_connect;
    p->f_rcvconnect = tcpip_rcvconnect;
    p->f_get = tcpip_get;
    p->f_put = tcpip_put;
    p->f_close = tcpip_close;
    p->f_more = tcpip_more;
    p->f_bind = tcpip_bind;
    p->f_listen = tcpip_listen;
    p->f_accept = tcpip_accept;
    p->f_addrstr = tcpip_addrstr;
    p->f_straddr = tcpip_straddr;
    p->f_set_blocking = tcpip_set_blocking;
    p->max_recv_bytes = 16777216;

    p->state = s < 0 ? CS_ST_UNBND : CS_ST_IDLE; /* state of line */
    p->event = CS_NONE;
    p->cerrno = 0;
    p->user = 0;

    yaz_log(log_level, "Created TCP/SSL comstack h=%p", p);

    return p;
}

static void cs_set_error(COMSTACK cs, int error, const char *details)
{
    struct tcpip_state *sp = (struct tcpip_state *) cs->cprivate;
    wrbuf_rewind(sp->error_details);
    if (details)
        wrbuf_puts(sp->error_details, details);
    cs->cerrno = error;
}

static void connect_and_bind(COMSTACK p,
                             const char *connect_host, const char *connect_auth,
                             const char *bind_host)
{
    if (bind_host)
    {
        tcpip_state *sp = (tcpip_state *) p->cprivate;
        sp->bind_host = xmalloc(strlen(bind_host) + 4);
        strcpy(sp->bind_host, bind_host);
        char *cp = strrchr(sp->bind_host, ':');

        if (!cp || cp[1] == '\0')
            strcat(sp->bind_host, ":0");
        else
            strcpy(cp, ":0");
    }
    if (connect_host)
    {
        tcpip_state *sp = (tcpip_state *) p->cprivate;
        sp->connect_host = xstrdup(connect_host);
        sp->connect_host[strcspn(sp->connect_host, "/?")] = '\0';
        sp->connect_request = wrbuf_alloc();
        wrbuf_printf(sp->connect_request, "CONNECT %s HTTP/1.0\r\n", sp->connect_host);
        if (connect_auth)
        {
            char *basic_auth = xmalloc(strlen(connect_auth) * 8/6 + 12);
            strcpy(basic_auth, "Basic ");
            yaz_base64encode(connect_auth, basic_auth + strlen(basic_auth));
            wrbuf_printf(sp->connect_request, "Proxy-Authorization: %s\r\n", basic_auth);
            xfree(basic_auth);
        }
        wrbuf_printf(sp->connect_request, "\r\n");
    }
}

static int valid_connect_host(const char *host)
{
    if (!host)
        return 1;
    if (!*host || *host == '/' || *host == '?')
        return 0;
    /* Match connect_and_bind: only the authority is sent in CONNECT.
       The HTTP encoder separately validates the request target. */
    for (; *host && *host != '/' && *host != '?'; host++)
        if ((unsigned char) *host <= 32 || (unsigned char) *host == 127)
            return 0;
    return 1;
}

COMSTACK yaz_tcpip_create3(int s, int flags, int protocol,
                           const char *connect_host,
                           const char *connect_auth,
                           const char *bind_host)
{
    if (!valid_connect_host(connect_host))
        return 0;
    COMSTACK p = tcpip_type(s, flags, protocol, 0);
    if (!p)
        return 0;
    connect_and_bind(p, connect_host, connect_auth, bind_host);
    return p;
}

COMSTACK yaz_tcpip_create2(int s, int flags, int protocol,
                           const char *connect_host,
                           const char *bind_host)
{
    return yaz_tcpip_create3(s, flags, protocol, connect_host, 0, bind_host);
}

COMSTACK yaz_tcpip_create(int s, int flags, int protocol,
                          const char *connect_host)
{
    return yaz_tcpip_create2(s, flags, protocol, connect_host, 0);
}

#if HAVE_GNUTLS_H
static struct tcpip_cred_ptr *tcpip_create_cred(void)
{
    struct tcpip_cred_ptr *cred_ptr;
    cred_ptr = (struct tcpip_cred_ptr *) xmalloc(sizeof(*cred_ptr));
    cred_ptr->ref = 1;
    gnutls_certificate_allocate_credentials(&cred_ptr->xcred);
    return cred_ptr;
}

static void tcpip_cred_lock(void)
{
#if YAZ_POSIX_THREADS
    pthread_mutex_lock(&tcpip_cred_mutex);
#endif
}

static void tcpip_cred_unlock(void)
{
#if YAZ_POSIX_THREADS
    pthread_mutex_unlock(&tcpip_cred_mutex);
#endif
}

static void tcpip_use_cred(struct tcpip_cred_ptr *ptr)
{
    tcpip_cred_lock();
    (ptr->ref)++;
    tcpip_cred_unlock();
}

static void tcpip_release_cred(struct tcpip_cred_ptr **ptr)
{
    if (*ptr)
    {
        int ref;

        tcpip_cred_lock();
        assert((*ptr)->ref > 0);
        ref = --((*ptr)->ref);
        tcpip_cred_unlock();

        if (ref == 0)
        {
            yaz_log(log_level, "tcpip_release_cred: removed credentials h=%p",
                    (*ptr)->xcred);
            gnutls_certificate_free_credentials((*ptr)->xcred);
            xfree(*ptr);
        }
        *ptr = 0;
    }
}
#endif

COMSTACK ssl_type(int s, int flags, int protocol, void *vp)
{
#if HAVE_GNUTLS_H

    COMSTACK p = tcpip_type(s, flags, protocol, 0);
    if (!p)
        return 0;
    p->type = ssl_type;
    tcpip_state *sp = (tcpip_state *) p->cprivate;

    sp->session = (gnutls_session_t) vp;
    /* note: we don't handle already opened socket in SSL mode - yet */

    return p;
#else
    return 0;
#endif
}

COMSTACK yaz_ssl_create(int s, int flags, int protocol,
                        const char *connect_host,
                        const char *connect_auth,
                        const char *bind_host)
{
    if (!valid_connect_host(connect_host))
        return 0;
    COMSTACK p = ssl_type(s, flags, protocol, 0);
    if (!p)
        return 0;
    connect_and_bind(p, connect_host, connect_auth, bind_host);
    return p;
}

#if HAVE_GNUTLS_H
static int ssl_check_again(COMSTACK h, tcpip_state *sp, int res)
{
    yaz_log(log_level, "ssl_check_again error=%d fatal=%d msg=%s",
            res,
            gnutls_error_is_fatal(res),
            gnutls_strerror(res));
    if (res == GNUTLS_E_AGAIN || res == GNUTLS_E_INTERRUPTED)
    {
        int dir = gnutls_record_get_direction(sp->session);
        yaz_log(log_level, " -> incomplete dir=%d", dir);
        h->io_pending = dir ? CS_WANT_WRITE : CS_WANT_READ;
        return 1;
    }
    cs_set_error(h, CSERRORSSL, gnutls_strerror(res));
    return 0;
}
#endif

static void parse_host_port(const char *host_port, char *tmp, size_t tmp_sz,
                            const char **host, const char **port)
{
    char *cp = tmp;

    *host = 0;
    strncpy(tmp, host_port, tmp_sz-1);
    tmp[tmp_sz-1] = 0;

    if (*cp != '[')
        *host = cp;
    else
    {
        *host = ++cp;
        while (*cp)
        {
            if (*cp == ']')
            {
                *cp++ = '\0';
                break;
            }
            cp++;
        }
    }
    char *cp1 = strchr(cp, '/');
    if (cp1)
        *cp1 = '\0';
    cp1 = strchr(cp, '?');
    if (cp1)
        *cp1 = '\0';
    cp1 = strrchr(cp, ':');
    if (cp1)
    {
        *port = cp1 + 1;
        *cp1 = '\0';
    }
}

struct addrinfo *tcpip_getaddrinfo(const char *host_and_port,
                                   const char *port,
                                   int *ipv6_only)
{
    struct addrinfo hints, *res;
    int error;
    char tmp[YAZ_TCPIP_HOST_PORT_BUFSIZE];
    const char *host;

    hints.ai_flags = 0;
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = 0;
    hints.ai_addrlen        = 0;
    hints.ai_addr           = NULL;
    hints.ai_canonname      = NULL;
    hints.ai_next           = NULL;

    /* default port, might be changed below */
    parse_host_port(host_and_port, tmp, sizeof tmp, &host, &port);

    if (!strcmp("@", host))
    {
        hints.ai_flags = AI_PASSIVE;
        hints.ai_family = AF_UNSPEC;
        error = getaddrinfo(0, port, &hints, &res);
        *ipv6_only = 0;
    }
    else if (!strcmp("@4", host))
    {
        hints.ai_flags = AI_PASSIVE;
        hints.ai_family = AF_INET;
        error = getaddrinfo(0, port, &hints, &res);
        *ipv6_only = -1;
    }
    else if (!strcmp("@6", host))
    {
        hints.ai_flags = AI_PASSIVE;
        hints.ai_family = AF_INET6;
        error = getaddrinfo(0, port, &hints, &res);
        *ipv6_only = 1;
    }
    else
    {
        error = getaddrinfo(host, port, &hints, &res);
        *ipv6_only = -1;
    }
    if (error)
        return 0;
    return res;
}

static int bind_source(int s, struct addrinfo *ai)
{
    int r = -1;

#ifndef _WIN32
    int one = 1;
    if (setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (char*)
                   &one, sizeof(one)) < 0)
        return -1;
#endif
    for (struct addrinfo *a = ai; a; a = a->ai_next)
    {
        r = bind(s, a->ai_addr, a->ai_addrlen);
        if (!r)
            break;
    }
    return r;
}

/* Returns a new socket for ai. It is bound to the local address to connect
   from, if there is one. Returns -1 on failure, for example if one address
   is IPv4 and the other is IPv6. The next address may still work then. */
static int create_socket(COMSTACK h, struct addrinfo *ai, int ipv6_only)
{
    tcpip_state *sp = (tcpip_state *)h->cprivate;
    int s = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);

    if (s == -1)
        return -1;
    if ((ai->ai_family == AF_INET6 && ipv6_only >= 0 &&
         setsockopt(s,
                    IPPROTO_IPV6,
                    IPV6_V6ONLY, &ipv6_only, sizeof(ipv6_only)))
        || (sp->bind_host && bind_source(s, sp->ai_bind)))
    {
#ifdef _WIN32
        closesocket(s);
#else
        close(s);
#endif
        return -1;
    }
    return s;
}

static struct addrinfo *create_net_socket(COMSTACK h)
{
    tcpip_state *sp = (tcpip_state *)h->cprivate;
    int s = -1;
    struct addrinfo *ai = 0;
    if (sp->bind_host)
    {
        int ipv6_only = 0;

        if (sp->ai_bind)
            freeaddrinfo(sp->ai_bind);
        sp->ai_bind = tcpip_getaddrinfo(sp->bind_host, "0", &ipv6_only);
        if (!sp->ai_bind)
            return 0;
    }
    if (sp->ipv6_only >= 0)
    {
        for (ai = sp->ai; ai; ai = ai->ai_next)
        {
            if (ai->ai_family == AF_INET6)
            {
                s = create_socket(h, ai, sp->ipv6_only);
                if (s != -1)
                    break;
            }
        }
    }
    if (s == -1)
    {
        for (ai = sp->ai; ai; ai = ai->ai_next)
        {
            s = create_socket(h, ai, sp->ipv6_only);
            if (s != -1)
                break;
        }
    }
    if (s == -1)
    {
        if (sp->ai)
            cs_set_error(h, CSYSERR, 0);
        return 0;
    }
    yaz_log(log_level, "First socket fd=%d", s);
    assert(ai);
    h->iofile = s;
    if (!tcpip_set_blocking(h, h->flags))
        return 0;
    return ai;
}

#if RESOLVER_THREAD

void *resolver_thread(void *arg)
{
    COMSTACK h = (COMSTACK) arg;
    tcpip_state *sp = (tcpip_state *)h->cprivate;

    sp->ipv6_only = 0;
    if (sp->ai)
        freeaddrinfo(sp->ai);
    sp->ai = tcpip_getaddrinfo(sp->host_port, sp->port, &sp->ipv6_only);
    if (write(sp->pipefd[1], "1", 1) != 1)
        yaz_log(YLOG_WARN, "tcpip.c: resolver_thread: write error");

    return 0;
}

static struct addrinfo *wait_resolver_thread(COMSTACK h)
{
    tcpip_state *sp = (tcpip_state *)h->cprivate;
    char buf;

    if (read(sp->pipefd[0], &buf, 1) == (ssize_t) -1)
        return 0;
    yaz_thread_join(&sp->thread_id, 0);
    close(sp->pipefd[0]);
    close(sp->pipefd[1]);
    sp->pipefd[0] = -1;
    h->iofile = -1;
    return create_net_socket(h);
}

#endif

void *tcpip_straddr(COMSTACK h, const char *str)
{
    tcpip_state *sp = (tcpip_state *)h->cprivate;
    const char *port = "210";

    if (!tcpip_init())
        return 0;

    if (h->protocol == PROTO_HTTP)
    {
        if (h->type == ssl_type)
            port = "443";
        else
            port = "80";
    }
    xfree(sp->host_port);
    sp->host_port = xstrdup(str);
#if RESOLVER_THREAD
    if (h->flags & CS_FLAGS_DNS_NO_BLOCK)
    {
        if (sp->pipefd[0] != -1)
            return 0;
        if (pipe(sp->pipefd) == -1)
            return 0;

        sp->port = port;
        sp->thread_id = yaz_thread_create(resolver_thread, h);
        return sp->host_port;
    }
#endif
    if (sp->ai)
        freeaddrinfo(sp->ai);
    sp->ai = tcpip_getaddrinfo(sp->host_port, port, &sp->ipv6_only);
    if (sp->ai && h->state == CS_ST_UNBND)
    {
        return create_net_socket(h);
    }
    return sp->ai;
}

int tcpip_more(COMSTACK h)
{
    tcpip_state *sp = (tcpip_state *)h->cprivate;

    return sp->altlen && yaz_cs_complete(sp->altbuf, sp->altlen, sp->head_only,
                                         &sp->complete_state) != 0;
}

static int cont_connect(COMSTACK h)
{
    tcpip_state *sp = (tcpip_state *)h->cprivate;
    struct addrinfo *ai = sp->ai_connect;
    if (sp->cont_trying)
    {
        /* The address tried in the loop below failed. Let that loop go on,
           as a call for each address could use up the stack */
        sp->cont_trying = 0;
        return -1;
    }
    while (ai && (ai = ai->ai_next))
    {
        int s = create_socket(h, ai, -1);
        if (s != -1)
        {
#if HAVE_GNUTLS_H
            if (h->type == ssl_type && sp->session)
            {
                gnutls_bye(sp->session, GNUTLS_SHUT_WR);
                gnutls_deinit(sp->session);
                sp->session = 0;
            }
#endif
#ifdef _WIN32
            closesocket(h->iofile);
#else
            close(h->iofile);
#endif
            yaz_log(log_level, "Other socket call fd=%d", s);
            h->state = CS_ST_UNBND;
            h->iofile = s;
            tcpip_set_blocking(h, h->flags);
            sp->cont_trying = 1;
            int r = tcpip_connect(h, ai);
            if (sp->cont_trying)
            {   /* connected, pending or an error that is final */
                sp->cont_trying = 0;
                return r;
            }
            ai = sp->ai_connect; /* tcpip_put clears it once data is sent */
        }
    }
    cs_set_error(h, CSYSERR, 0);
    return -1;
}


/*
 * connect(2) will block (sometimes) - nothing we can do short of doing
 * weird things like spawning subprocesses or threading or some weird junk
 * like that.
 */
int tcpip_connect(COMSTACK h, void *address)
{
    struct addrinfo *ai = (struct addrinfo *) address;
    tcpip_state *sp = (tcpip_state *)h->cprivate;
    yaz_log(log_level, "tcpip_connect h=%p", h);
    h->io_pending = 0;
    if (h->state != CS_ST_UNBND)
    {
        cs_set_error(h, CSOUTSTATE, 0);
        return -1;
    }
#if RESOLVER_THREAD
    if (sp->pipefd[0] != -1)
    {
        if (h->flags & CS_FLAGS_BLOCKING)
        {
            ai = wait_resolver_thread(h);
            if (!ai)
                return -1;
        }
        else
        {
            h->event = CS_CONNECT;
            h->state = CS_ST_CONNECTING;
            h->io_pending = CS_WANT_READ;
            h->iofile = sp->pipefd[0];
            return 1;
        }
    }
#endif
    int r = connect(h->iofile, ai->ai_addr, ai->ai_addrlen);
    sp->ai_connect = ai;
    if (r < 0)
    {
#ifdef _WIN32
        if (WSAGetLastError() == WSAEWOULDBLOCK)
        {
            h->event = CS_CONNECT;
            h->state = CS_ST_CONNECTING;
            /* Winsock only reports a failed connect as an exception */
            h->io_pending = CS_WANT_WRITE|CS_WANT_EXCEPT;
            return 1;
        }
#else
        if (yaz_errno() == EINPROGRESS)
        {
            yaz_log(log_level, "Pending fd=%d", h->iofile);
            h->event = CS_CONNECT;
            h->state = CS_ST_CONNECTING;
            h->io_pending = CS_WANT_WRITE|CS_WANT_READ;
            return 1;
        }
#endif
        return cont_connect(h);
    }
    h->event = CS_CONNECT;
    h->state = CS_ST_CONNECTING;

    return tcpip_rcvconnect(h);
}

#if HAVE_GNUTLS_H
static int check_cert(COMSTACK h, tcpip_state *sp)
{
    if (h->flags & CS_FLAGS_CHECK_CERT)
    {
        unsigned int status = 0;
        const char *vhost = 0;
        const char *vport = 0;
        char vtmp[YAZ_TCPIP_HOST_PORT_BUFSIZE];
        const char *check_host = sp->connect_host ? sp->connect_host : sp->host_port;
        parse_host_port(check_host, vtmp, sizeof vtmp, &vhost, &vport);
        gnutls_typed_vdata_st data[2];
        memset(data, 0, sizeof(data));
        data[0].type = GNUTLS_DT_DNS_HOSTNAME;
        data[0].data = (unsigned char *) vhost;
        data[1].type = GNUTLS_DT_KEY_PURPOSE_OID;
        data[1].data = (unsigned char *) GNUTLS_KP_TLS_WWW_SERVER;
        int vr = gnutls_certificate_verify_peers(sp->session, data, 2, &status);
        if (vr < 0)
        {
            yaz_log(log_level, "TLS certificate verification error: %s",
                    gnutls_strerror(vr));
            cs_set_error(h, CSERRORSSL, gnutls_strerror(vr));
            return -1;
        }
        if (status != 0)
        {
            char details[600];

            yaz_log(log_level, "TLS certificate verification failed:"
                               " status=%u host=%s",
                    status, vhost ? vhost : "");
            yaz_snprintf(details, sizeof(details),
                         "TLS certificate verification failed:"
                         " status=%u host=%s",
                         status, vhost ? vhost : "");
            cs_set_error(h, CSERRORSSL, details);
            return -1;
        }
    }
    return 0;
}

/* Called by gnutls_handshake when it has the certificate of the server, and
   before the certificate of the client is sent */
static int verify_cert_cb(gnutls_session_t session)
{
    COMSTACK h = (COMSTACK) gnutls_session_get_ptr(session);

    if (check_cert(h, (tcpip_state *) h->cprivate))
        return GNUTLS_E_CERTIFICATE_ERROR;
    return 0;
}
#endif

int tcpip_rcvconnect(COMSTACK h)
{
    tcpip_state *sp = (tcpip_state *)h->cprivate;
    yaz_log(log_level, "tcpip_rcvconnect h=%p", h);

    if (h->state == CS_ST_DATAXFER)
        return 0;
#if RESOLVER_THREAD
    if (sp->pipefd[0] != -1)
    {
        struct addrinfo *ai = wait_resolver_thread(h);
        if (!ai)
            return -1;
        h->state = CS_ST_UNBND;
        return tcpip_connect(h, ai);
    }
#endif
    if (h->state != CS_ST_CONNECTING)
    {
        cs_set_error(h, CSOUTSTATE, 0);
        return -1;
    }
    if (sp->connect_host)
    {
        int r;

        if (sp->connect_phase == 0)
        {
            size_t connect_request_len = wrbuf_len(sp->connect_request);
            if (connect_request_len > INT_MAX)
            {
                cs_set_error(h, CSBUFSIZE, 0);
                return -1;
            }
            r = tcpip_put(h, wrbuf_buf(sp->connect_request), (int) connect_request_len);
            yaz_log(log_level, "tcpip_rcvconnect connect put r=%ld", (long) r);
            h->event = CS_CONNECT; /* because tcpip_put sets it */
            if (r) /* < 0 is error, 1 is in-complete */
                return r;
            yaz_log(log_level, "tcpip_rcvconnect connect complete");
            sp->connect_phase = 1;
        }
        if (sp->connect_phase == 1)
        {
            int code;
            int head_only = sp->head_only;
            /* reply from proxy has no content, whatever the caller has set */
            sp->head_only = 1;
            r = tcpip_get(h, &sp->connect_response_buf, &sp->connect_response_len);
            sp->head_only = head_only;
            yaz_log(log_level, "tcpip_rcvconnect connect get r=%ld", (long) r);
            if (r == 1)
                return r;
            if (r == 0)
                cs_set_error(h, CSPROTERR, "connection closed by proxy");
            if (r <= 0)
                return -1;
            /* only r bytes are received; connect_response_len is the size
               of the buffer */
            if (!yaz_decode_http_response_first(sp->connect_response_buf, r, &code, 0, 0, 0, 0))
            {
                yaz_log(log_level, "tcpip_rcvconnect connect failed: bad response");
                cs_set_error(h, CSPROTERR, 0);
                return -1;
            }
            if (code != 200)
            {
                yaz_log(log_level, "tcpip_rcvconnect connect failed: status %d", code);
                cs_set_error(h, CSDENY, 0);
                return -1;
            }
            sp->connect_phase = 2;
        }
    }
#if HAVE_GNUTLS_H
    if (h->type == ssl_type) {
        yaz_log(log_level, "tcpip_rcvconnect SSL handshake");
    }
    if (h->type == ssl_type && !sp->session)
    {
        const char *host = 0;
        const char *port = 0;
        const char *check_host = sp->connect_host ? sp->connect_host : sp->host_port;
        char tmp[YAZ_TCPIP_HOST_PORT_BUFSIZE];
        int r;

        if (sp->altlen)
        {
            /* Data read in the clear (following the proxy's CONNECT response)
               must not be returned by tcpip_get as if the TLS peer sent it */
            yaz_log(log_level, "tcpip_rcvconnect %d bytes before SSL handshake",
                    sp->altlen);
            cs_set_error(h, CSPROTERR, "unexpected data before TLS handshake");
            return -1;
        }
        /* an earlier attempt (address fallback) may have left credentials */
        tcpip_release_cred(&sp->cred_ptr);
        sp->cred_ptr = tcpip_create_cred();
        if (h->flags & CS_FLAGS_CHECK_CERT)
        {
            if (sp->cafile)
                r = gnutls_certificate_set_x509_trust_file(sp->cred_ptr->xcred,
                                                         sp->cafile,
                                                         GNUTLS_X509_FMT_PEM);
            else
                r = gnutls_certificate_set_x509_system_trust(sp->cred_ptr->xcred);
            if (r < 0 || (sp->cafile && r == 0))
            {
                char details[1024];
                yaz_snprintf(details, sizeof(details),
                             "TLS trust loading failed (%s): %s",
                             sp->cafile ? sp->cafile : "system trust",
                             r < 0 ? gnutls_strerror(r) : "no CA certificates found");
                yaz_log(log_level, "%s", details);
                cs_set_error(h, CSERRORSSL, details);
                tcpip_release_cred(&sp->cred_ptr);
                return -1;
            }
        }
        if (sp->cert_fname[0])
        {
            int res = gnutls_certificate_set_x509_key_file(
                sp->cred_ptr->xcred, sp->cert_fname,
                sp->key_fname[0] ? sp->key_fname : sp->cert_fname,
                GNUTLS_X509_FMT_PEM);
            if (res != GNUTLS_E_SUCCESS)
            {
                yaz_log(log_level, "gnutls_certificate_set_x509_key_file r=%d fatal=%d msg=%s",
                        res,
                        gnutls_error_is_fatal(res),
                        gnutls_strerror(res));
                cs_set_error(h, CSERRORSSL, gnutls_strerror(res));
                return -1;
            }
        }
        gnutls_certificate_set_verify_function(sp->cred_ptr->xcred,
                                               verify_cert_cb);
        gnutls_init(&sp->session, GNUTLS_CLIENT);
        gnutls_session_set_ptr(sp->session, h);
        sp->use_bye = 1; /* only say goodbye in client */
        gnutls_set_default_priority(sp->session);
        gnutls_credentials_set(sp->session, GNUTLS_CRD_CERTIFICATE, sp->cred_ptr->xcred);
        parse_host_port(check_host, tmp, sizeof tmp, &host, &port);
        /* raw IPV6 seems to be rejected on the server */
        if (!strchr(host, ':'))
            gnutls_server_name_set(sp->session, GNUTLS_NAME_DNS,
                                   host, strlen(host));
        SET_GNUTLS_SOCKET(sp->session, h->iofile);
    }
    while (sp->session)
    {
        cs_set_error(h, CSNONE, 0); /* set by verify_cert_cb if it fails */
        int res = gnutls_handshake(sp->session);
        if (res == GNUTLS_E_SUCCESS)
        {
            int ret = check_cert(h, sp);
            if (ret == 0)
                break;
            return ret;
        }
        if (h->cerrno != CSNONE)
            return -1; /* certificate of server refused */
        if (ssl_check_again(h, sp, res))
        {
            if (!(h->flags & CS_FLAGS_BLOCKING))
                return 1;
        }
        else
        {
            return cont_connect(h);
        }
    }
#endif
    h->event = CS_DATA;
    h->state = CS_ST_DATAXFER;
    return 0;
}

static int tcpip_bind(COMSTACK h, void *address, int mode)
{
    tcpip_state *sp = (tcpip_state *)h->cprivate;
    struct addrinfo *ai = (struct addrinfo *) address;
#ifdef _WIN32
    BOOL one = 1;
#else
    int one = 1;
#endif

    yaz_log(log_level, "tcpip_bind h=%p", h);
#if RESOLVER_THREAD
    if (sp->pipefd[0] != -1)
    {
        ai = wait_resolver_thread(h);
        if (!ai)
            return -1;
    }
#endif
#if HAVE_GNUTLS_H
    if (h->type == ssl_type && !sp->session)
    {
        /* yaz.pem is the default for server */
        if (sp->yaz_pem_default)
            strcpy(sp->cert_fname, "yaz.pem");

        /* may still hold credentials of a previous attempt (cont_connect) */
        tcpip_release_cred(&sp->cred_ptr);
        sp->cred_ptr = tcpip_create_cred();
        int res = gnutls_certificate_set_x509_key_file(
            sp->cred_ptr->xcred, sp->cert_fname,
            sp->key_fname[0] ? sp->key_fname : sp->cert_fname,
            GNUTLS_X509_FMT_PEM);
        if (res != GNUTLS_E_SUCCESS)
        {
            yaz_log(log_level, "gnutls_certificate_set_x509_key_file r=%d fatal=%d msg=%s",
                    res,
                    gnutls_error_is_fatal(res),
                    gnutls_strerror(res));
            cs_set_error(h, CSERRORSSL, gnutls_strerror(res));
            return -1;
        }
    }
#endif
#ifndef _WIN32
    if (setsockopt(h->iofile, SOL_SOCKET, SO_REUSEADDR, (char*)
        &one, sizeof(one)) < 0)
    {
        cs_set_error(h, CSYSERR, 0);
        return -1;
    }
#endif
    int r = bind(h->iofile, ai->ai_addr, ai->ai_addrlen);
    freeaddrinfo(sp->ai);
    sp->ai = 0;
    if (r)
    {
        cs_set_error(h, CSYSERR, 0);
        return -1;
    }
    /* Allow a maximum-sized backlog of waiting-to-connect clients */
    if (mode == CS_SERVER && listen(h->iofile, SOMAXCONN) < 0)
    {
        cs_set_error(h, CSYSERR, 0);
        return -1;
    }
    h->state = CS_ST_IDLE;
    h->event = CS_LISTEN;
    return 0;
}

int tcpip_listen(COMSTACK h, char *raddr, int *addrlen,
                 int (*check_ip)(void *cd, const char *a, int len, int t),
                 void *cd)
{
#ifdef _WIN32
    /* we don't get peer address on Windows (via accept) */
#else
    /* the listener may be IPv6 (and "@" accepts both IPv6 and IPv4) */
    struct sockaddr_storage addr;
    YAZ_SOCKLEN_T len = sizeof(addr);
#endif

    yaz_log(log_level, "tcpip_listen h=%p", h);
    if (h->state != CS_ST_IDLE)
    {
        cs_set_error(h, CSOUTSTATE, 0);
        return -1;
    }
#ifdef _WIN32
    h->newfd = accept(h->iofile, 0, 0);
#else
    h->newfd = accept(h->iofile, (struct sockaddr*)&addr, &len);
#endif
    if (h->newfd < 0)
    {
        if (
#ifdef _WIN32
            WSAGetLastError() == WSAEWOULDBLOCK
#else
            yaz_errno() == EWOULDBLOCK
#ifdef EAGAIN
#if EAGAIN != EWOULDBLOCK
            || yaz_errno() == EAGAIN
#endif
#endif
#endif
            )
            cs_set_error(h, CSNODATA, 0);
        else
        {
            shutdown(h->iofile, 0); /* SHUT_RD/SHUT_RECEIVE */
            listen(h->iofile, SOMAXCONN);
            cs_set_error(h, CSYSERR, 0);
        }
        return -1;
    }
#ifdef _WIN32
    if (addrlen)
        *addrlen = 0;
#else
    if (addr.ss_family == AF_INET6)
    {
        /* IPv4 client on a listener for both: present it as IPv4 */
        const struct sockaddr_in6 *in6 = (const struct sockaddr_in6 *) &addr;

        if (IN6_IS_ADDR_V4MAPPED(&in6->sin6_addr))
        {
            struct sockaddr_in in4;

            memset(&in4, 0, sizeof(in4));
            in4.sin_family = AF_INET;
            in4.sin_port = in6->sin6_port;
            memcpy(&in4.sin_addr, in6->sin6_addr.s6_addr + 12,
                   sizeof(in4.sin_addr));
            len = sizeof(in4);
            memcpy(&addr, &in4, len);
        }
    }
    if (addrlen && *addrlen >= (int) len)
        memcpy(raddr, &addr, *addrlen = (int) len);
    else if (addrlen)
        *addrlen = 0;
    if (check_ip && (*check_ip)(cd, (const char *) &addr,
                                (int) len, addr.ss_family))
    {
        cs_set_error(h, CSDENY, 0);
#ifdef _WIN32
        closesocket(h->newfd);
#else
        close(h->newfd);
#endif
        h->newfd = -1;
        return -1;
    }
#endif
    h->state = CS_ST_INCON;
    return 0;
}

COMSTACK tcpip_accept(COMSTACK h)
{
    COMSTACK cnew;
#ifdef _WIN32
    unsigned long tru = 1;
#endif

    yaz_log(log_level, "tcpip_accept h=%p", h);
    if (h->state == CS_ST_INCON)
    {
#if HAVE_GNUTLS_H
        tcpip_state *st = (tcpip_state *)h->cprivate;
#endif
        tcpip_state *state = tcpip_state_create();
        cnew = (COMSTACK) xmalloc(sizeof(*cnew));

        memcpy(cnew, h, sizeof(*h));
        cnew->iofile = h->newfd;
        cnew->io_pending = 0;
        cnew->cprivate = state;

        if (!tcpip_set_blocking(cnew, cnew->flags))
        {
            cs_set_error(h, CSYSERR, 0);
            if (h->newfd != -1)
            {
#ifdef _WIN32
                closesocket(h->newfd);
#else
                close(h->newfd);
#endif
                h->newfd = -1;
            }
            tcpip_state_destroy(state);
            xfree(cnew);
            return 0;
        }
        h->newfd = -1;
        cnew->state = CS_ST_ACCEPT;
        h->state = CS_ST_IDLE;

#if HAVE_GNUTLS_H
        state->cred_ptr = st->cred_ptr;
        if (st->cred_ptr)
        {
            tcpip_use_cred(state->cred_ptr);
            gnutls_init(&state->session, GNUTLS_SERVER);
            if (!state->session)
            {
                tcpip_close(cnew);
                return 0;
            }
            int res = gnutls_set_default_priority(state->session);
            if (res != GNUTLS_E_SUCCESS)
            {
                tcpip_close(cnew);
                return 0;
            }
            res = gnutls_credentials_set(state->session,
                                         GNUTLS_CRD_CERTIFICATE,
                                         st->cred_ptr->xcred);
            if (res != GNUTLS_E_SUCCESS)
            {
                tcpip_close(cnew);
                return 0;
            }
            SET_GNUTLS_SOCKET(state->session, cnew->iofile);
        }
#endif
        h = cnew;
    }
    if (h->state == CS_ST_ACCEPT)
    {
#if HAVE_GNUTLS_H
        tcpip_state *state = (tcpip_state *)h->cprivate;
        if (state->session)
        {
            int res = gnutls_handshake(state->session);
            if (res != GNUTLS_E_SUCCESS)
            {
                if (ssl_check_again(h, state, res))
                {
                    yaz_log(log_level, "tcpip_accept gnutls_handshake interrupted");
                    return h;
                }
                yaz_log(log_level, "tcpip_accept gnutls_handshake failed");
                cs_close(h);
                return 0;
            }
        }
#endif
    }
    else
    {
        cs_set_error(h, CSOUTSTATE, 0);
        return 0;
    }
    h->io_pending = 0;
    h->state = CS_ST_DATAXFER;
    h->event = CS_DATA;
    return h;
}

#define CS_TCPIP_BUFCHUNK 4096

/*
 * Return: -1 error, >1 good, len of buffer, ==1 incomplete buffer,
 * 0=connection closed.
 */
int tcpip_get(COMSTACK h, char **buf, int *bufsize)
{
    tcpip_state *sp = (tcpip_state *)h->cprivate;
    char *tmpc;
    int tmpi, berlen, rest, req, tomove;
    int hasread = 0;
#ifdef _WIN32
    int res;
#else
    ssize_t res;
#endif

    yaz_log(log_level, "tcpip_get h=%p bufsize=%d", h, *bufsize);
    if (sp->altlen) /* switch buffers */
    {
        yaz_log(log_level, "  %d bytes in altbuf (%p)", sp->altlen, sp->altbuf);
        tmpc = *buf;
        tmpi = *bufsize;
        *buf = sp->altbuf;
        *bufsize = sp->altsize;
        hasread = sp->altlen;
        sp->altlen = 0;
        sp->altbuf = tmpc;
        sp->altsize = tmpi;
    }
    else /* nothing buffered: a new message starts here */
        yaz_cs_complete_reset(&sp->complete_state);
    h->io_pending = 0;
    while ((berlen = yaz_cs_complete(*buf, hasread, sp->head_only,
                                     &sp->complete_state)) == 0)
    {
        if (!*bufsize)
        {
            if (!(*buf = (char *)xmalloc(*bufsize = CS_TCPIP_BUFCHUNK)))
            {
                cs_set_error(h, CSYSERR, 0);
                return -1;
            }
        }
        else if (*bufsize - hasread < CS_TCPIP_BUFCHUNK)
        {
            /* leave *bufsize as the allocated size of *buf on failure */
            int newsize;

            if (*bufsize > h->max_recv_bytes / 2)
                newsize = h->max_recv_bytes;
            else
                newsize = *bufsize * 2;
            if (newsize - hasread < CS_TCPIP_BUFCHUNK)
            {
                cs_set_error(h, CSBUFSIZE, 0);
                return -1;
            }
            if (!(*buf = (char *)xrealloc(*buf, newsize)))
            {
                cs_set_error(h, CSYSERR, 0);
                return -1;
            }
            *bufsize = newsize;
        }
#if HAVE_GNUTLS_H
        if (sp->session)
        {
            res = gnutls_record_recv(sp->session, *buf + hasread,
                                     CS_TCPIP_BUFCHUNK);
            if (res == 0)
            {
                yaz_log(log_level, "gnutls_record_recv returned 0");
                return 0;
            }
            else if (res < 0)
            {
                if (ssl_check_again(h, sp, (int) res))
                {
                    if (h->flags & CS_FLAGS_BLOCKING)
                        continue;
                    break;
                }
                return -1;
            }
        }
        else
#endif
        {
#ifdef __sun__
            yaz_set_errno(0);
            /* unfortunatly, sun sometimes forgets to set errno in recv
               when EWOULDBLOCK etc. would be required (res = -1) */
#endif
            res = recv(h->iofile, *buf + hasread, CS_TCPIP_BUFCHUNK, 0);
            yaz_log(log_level, "  recv res=%ld, hasread=%d", (long) res, hasread);
            if (res < 0)
            {
                yaz_log(log_level, "  recv errno=%d, (%s)", yaz_errno(),
                            strerror(yaz_errno()));
#ifdef _WIN32
                if (WSAGetLastError() == WSAEWOULDBLOCK)
                {
                    h->io_pending = CS_WANT_READ;
                    break;
                }
                else
                {
                    cs_set_error(h, CSYSERR, 0);
                    return -1;
                }
#else
                if (yaz_errno() == EWOULDBLOCK
#ifdef EAGAIN
#if EAGAIN != EWOULDBLOCK
                    || yaz_errno() == EAGAIN
#endif
#endif
                    || yaz_errno() == EINPROGRESS
#ifdef __sun__
                    || yaz_errno() == ENOENT /* Sun's sometimes set errno to this */
#endif
                    )
                {
                    h->io_pending = CS_WANT_READ;
                    break;
                }
                else if (yaz_errno() == 0)
                    continue;
                else
                {
                    cs_set_error(h, CSYSERR, 0);
                    return -1;
                }
#endif
            }
            else if (!res) /* closed. 1 would mean incomplete */
                return hasread > 1 ? hasread : 0;
        }
        hasread += res;
        if (hasread > h->max_recv_bytes)
        {
            cs_set_error(h, CSBUFSIZE, 0);
            return -1;
        }
    }
    if (berlen < 0)
    {
        cs_set_error(h, CSPROTERR, 0);
        return -1;
    }
    yaz_log(log_level, "  Out of read loop with hasread=%d, berlen=%d",
                hasread, berlen);
    if (!berlen)
    {   /* incomplete: keep it all, by switching buffers, not by copying */
        tmpc = *buf;
        tmpi = *bufsize;
        *buf = sp->altbuf;
        *bufsize = sp->altsize;
        sp->altbuf = tmpc;
        sp->altsize = tmpi;
        sp->altlen = hasread;
        return 1;
    }
    /* move surplus buffer */
    if (hasread > berlen)
    {
        tomove = req = hasread - berlen;
        rest = tomove % CS_TCPIP_BUFCHUNK;
        if (rest)
            req += CS_TCPIP_BUFCHUNK - rest;
        if (!sp->altbuf)
        {
            if (!(sp->altbuf = (char *)xmalloc(sp->altsize = req)))
            {
                cs_set_error(h, CSYSERR, 0);
                return -1;
            }
        } else if (sp->altsize < req)
            if (!(sp->altbuf =(char *)xrealloc(sp->altbuf, sp->altsize = req)))
            {
                cs_set_error(h, CSYSERR, 0);
                return -1;
            }
        yaz_log(log_level, "  Moving %d bytes to altbuf(%p)", tomove,
                sp->altbuf);
        memcpy(sp->altbuf, *buf + berlen, sp->altlen = tomove);
    }
    if (berlen < CS_TCPIP_BUFCHUNK - 1)
        *(*buf + berlen) = '\0';
    return berlen;
}


/*
 * Returns 1, 0 or -1
 * In nonblocking mode, you must call again with same buffer while
 * return value is 1.
 */
int tcpip_put(COMSTACK h, char *buf, int size)
{
#ifdef _WIN32
    int res;
#else
    ssize_t res;
#endif
    struct tcpip_state *state = (struct tcpip_state *)h->cprivate;

    yaz_log(log_level, "tcpip_put h=%p size=%d", h, size);
    h->io_pending = 0;
    h->event = CS_DATA;
#if HAVE_GNUTLS_H
    if (h->type == ssl_type && !state->session
        && !(state->connect_request && state->connect_phase == 0
             && buf == wrbuf_buf(state->connect_request)
             && (size_t) size == wrbuf_len(state->connect_request)))
    {   /* only the CONNECT request may be sent without TLS */
        cs_set_error(h, CSOUTSTATE, 0);
        return -1;
    }
#endif
    if (state->towrite < 0)
    {
        state->towrite = size;
        state->written = 0;
    }
    else if (state->towrite != size)
    {
        cs_set_error(h, CSWRONGBUF, 0);
        return -1;
    }
    while (state->towrite > state->written)
    {
#if HAVE_GNUTLS_H
        if (state->session)
        {
            res = gnutls_record_send(state->session, buf + state->written,
                                     size - state->written);
            if (res < 0)
            {
                if (ssl_check_again(h, state, (int) res))
                {
                    if (h->flags & CS_FLAGS_BLOCKING)
                        continue;
                    return 1;
                }
                return -1;
            }
        }
        else
#endif
        {
            if ((res =
                 send(h->iofile, buf + state->written, size -
                      state->written,
#ifdef MSG_NOSIGNAL
                      MSG_NOSIGNAL
#else
                      0
#endif
                     )) < 0)
            {
                if (
#ifdef _WIN32
                    WSAGetLastError() == WSAEWOULDBLOCK
#else
                    yaz_errno() == EWOULDBLOCK
#ifdef EAGAIN
#if EAGAIN != EWOULDBLOCK
                    || yaz_errno() == EAGAIN
#endif
#endif
#ifdef __sun__
                    || yaz_errno() == ENOENT /* Sun's sometimes set errno to this value! */
#endif
                    || yaz_errno() == EINPROGRESS
#endif
                    )
                {
                    yaz_log(log_level, "  Flow control stop");
                    h->io_pending = CS_WANT_WRITE;
                    return 1;
                }
                if (h->flags & CS_FLAGS_BLOCKING)
                {
                    cs_set_error(h, CSYSERR, 0);
                    return -1;
                }
                else
                    return cont_connect(h);
            }
        }
        state->written += res;
        /* connection is established and data has been sent on it. From
           now on a failure must not make cont_connect try another address
           as it would only get the remainder of what we are sending */
        state->ai_connect = 0;
        yaz_log(log_level, "  Wrote %ld, written=%d, nbytes=%d",
                (long) res, state->written, size);
    }
    state->towrite = state->written = -1;
    yaz_log(log_level, "  Ok");
    return 0;
}

void tcpip_close(COMSTACK h)
{
    tcpip_state *sp = (struct tcpip_state *)h->cprivate;

    yaz_log(log_level, "tcpip_close: h=%p", h);
#if RESOLVER_THREAD
    if (sp->pipefd[0] != -1)
    {
        yaz_thread_join(&sp->thread_id, 0);
        close(sp->pipefd[0]);
        close(sp->pipefd[1]);
        h->iofile = -1;
    }
#endif
    if (h->iofile != -1)
    {
#if HAVE_GNUTLS_H
        if (sp->session && sp->use_bye)
        {
            yaz_log(log_level, "tcpip_close: gnutls_bye");
            gnutls_bye(sp->session, GNUTLS_SHUT_WR);
        }
#endif
#ifdef _WIN32
        closesocket(h->iofile);
#else
        close(h->iofile);
#endif
    }
    tcpip_state_destroy(sp);
    xfree(h);
}

const char *tcpip_addrstr(COMSTACK h)
{
    tcpip_state *sp = (struct tcpip_state *)h->cprivate;
    char *r = 0;

    char host[120];
    struct sockaddr_storage addr;
    YAZ_SOCKLEN_T len = sizeof(addr);

    if (getpeername(h->iofile, (struct sockaddr *)&addr, &len) < 0)
    {
        cs_set_error(h, CSYSERR, 0);
        return 0;
    }
    if (getnameinfo((struct sockaddr *) &addr, len, host, sizeof(host)-1,
                    0, 0,
                    (h->flags & CS_FLAGS_NUMERICHOST) ? NI_NUMERICHOST : 0))
    {
        r = "unknown";
    }
    else
        r = host;

    if (h->protocol == PROTO_HTTP)
        yaz_snprintf(sp->buf, sizeof(sp->buf), "http:%s", r);
    else
        yaz_snprintf(sp->buf, sizeof(sp->buf), "tcp:%s", r);
#if HAVE_GNUTLS_H
    if (sp->session)
    {
        if (h->protocol == PROTO_HTTP)
            yaz_snprintf(sp->buf, sizeof(sp->buf), "https:%s", r);
        else
            yaz_snprintf(sp->buf, sizeof(sp->buf), "ssl:%s", r);
    }
#endif
    return sp->buf;
}

static int tcpip_set_blocking(COMSTACK p, int flags)
{
#ifdef _WIN32
    unsigned long flag = (flags & CS_FLAGS_BLOCKING) ? 0 : 1;
    if (ioctlsocket(p->iofile, FIONBIO, &flag) < 0)
        return 0;
#else
    unsigned long flag = fcntl(p->iofile, F_GETFL, 0);
    if (flags & CS_FLAGS_BLOCKING)
        flag = flag & ~O_NONBLOCK;  /* blocking */
    else
    {
        flag = flag | O_NONBLOCK;   /* non-blocking */
        signal(SIGPIPE, SIG_IGN);
    }
    if (fcntl(p->iofile, F_SETFL, flag) < 0)
        return 0;
#endif
    p->flags = flags;
    return 1;
}


#if HAVE_GNUTLS_H
/* gnutls_x509_crt_print appeared in 1.7.6. Memory leaks were fixed in 1.7.9.
   GNUTLS_CRT_PRINT_FULL appeared in 2.4.0. */
#if GNUTLS_VERSION_NUMBER >= 0x020400
#define USE_GNUTLS_X509_CRT_PRINT 1
#else
#define USE_GNUTLS_X509_CRT_PRINT 0
#endif


#if USE_GNUTLS_X509_CRT_PRINT
#else
static const char *bin2hex(const void *bin, size_t bin_size)
{
    static char printable[110];
    const unsigned char *_bin = bin;
    char *print;
    size_t i;
    if (bin_size > 50)
        bin_size = 50;
    print = printable;
    for (i = 0; i < bin_size; i++)
    {
        yaz_snprintf(print, 3, "%.2x", _bin[i]);
        print += 2;
    }
    return printable;
}

static void x509_crt_print(gnutls_x509_crt_t cert)
{
    time_t expiration_time, activation_time;
    size_t size;
    char serial[40];
    char dn[256];
    unsigned int algo, bits;

    expiration_time = gnutls_x509_crt_get_expiration_time(cert);
    activation_time = gnutls_x509_crt_get_activation_time(cert);

    printf("\tCertificate is valid since: %s", ctime(&activation_time));
    printf("\tCertificate expires: %s", ctime(&expiration_time));

    /* Print the serial number of the certificate. */
    size = sizeof(serial);
    gnutls_x509_crt_get_serial(cert, serial, &size);

    printf("\tCertificate serial number: %s\n", bin2hex(serial, size));

    /* Extract some of the public key algorithm's parameters
     */
    algo = gnutls_x509_crt_get_pk_algorithm(cert, &bits);

    printf("Certificate public key: %s", gnutls_pk_algorithm_get_name(algo));

    /* Print the version of the X.509 certificate. */
    printf("\tCertificate version: #%d\n", gnutls_x509_crt_get_version(cert));

    size = sizeof(dn);
    gnutls_x509_crt_get_dn(cert, dn, &size);
    printf("\tDN: %s\n", dn);

    size = sizeof(dn);
    gnutls_x509_crt_get_issuer_dn(cert, dn, &size);
    printf("\tIssuer's DN: %s\n", dn);
}
#endif
#endif

void cs_print_session_info(COMSTACK cs)
{
#if HAVE_GNUTLS_H
    struct tcpip_state *sp = (struct tcpip_state *) cs->cprivate;
    if (cs->type == ssl_type && sp->session)
    {
        unsigned i, cert_list_size;
        if (gnutls_certificate_type_get(sp->session) != GNUTLS_CRT_X509)
            return;
        printf("X509 certificate\n");
        const gnutls_datum_t *cert_list =
            gnutls_certificate_get_peers(sp->session, &cert_list_size);
        printf("Peer provided %u certificates\n", cert_list_size);
        for (i = 0; i < cert_list_size; i++)
        {
            gnutls_x509_crt_t cert;
#if USE_GNUTLS_X509_CRT_PRINT
            gnutls_datum_t cinfo;
#endif
            gnutls_x509_crt_init(&cert);
            gnutls_x509_crt_import(cert, &cert_list[i], GNUTLS_X509_FMT_DER);
            printf("Certificate info %u:\n", i + 1);
#if USE_GNUTLS_X509_CRT_PRINT
            int ret =
                gnutls_x509_crt_print(cert, GNUTLS_CRT_PRINT_FULL, &cinfo);
            if (ret == 0)
            {
                printf("\t%s\n", cinfo.data);
                gnutls_free(cinfo.data);
            }
#else
            x509_crt_print(cert);
#endif
            gnutls_x509_crt_deinit(cert);

        }
    }
#endif
}

void *cs_get_ssl(COMSTACK cs)
{
    /* doesn't do anything for GNUTLS */
    return 0;
}

int cs_set_ssl_ctx(COMSTACK cs, void *ctx)
{
#if HAVE_GNUTLS_H
    if (cs && cs->type == ssl_type)
    {
        /* doesn't do anything for GNUTLS */
        return 1;
    }
#endif
    return 0;
}

int cs_set_ssl_cafile(COMSTACK cs, const char *fname)
{
#if HAVE_GNUTLS_H
    if (cs && cs->type == ssl_type)
    {
        tcpip_state *sp = (tcpip_state *) cs->cprivate;
        if (sp->session)
            return 0;
        char *copy = fname && *fname ? xstrdup(fname) : 0;
        xfree(sp->cafile);
        sp->cafile = copy;
        if (copy)
            cs->flags |= CS_FLAGS_CHECK_CERT;
        return 1;
    }
#endif
    return 0;
}

int cs_set_ssl_certificate_file(COMSTACK cs, const char *fname)
{
#if HAVE_GNUTLS_H
    if (cs && cs->type == ssl_type)
    {
        struct tcpip_state *sp = (struct tcpip_state *) cs->cprivate;
        sp->yaz_pem_default = 0;
        if (fname == 0 || *fname == '\0')
            sp->cert_fname[0] = '\0';
        else
        {
            const char *comma = strchr(fname, ',');
            if (comma)
            {
                size_t clen = comma - fname;
                if (clen >= sizeof(sp->cert_fname))
                    clen = sizeof(sp->cert_fname) - 1;
                memcpy(sp->cert_fname, fname, clen);
                sp->cert_fname[clen] = '\0';
                strncpy(sp->key_fname, comma + 1, sizeof(sp->key_fname) - 1);
                sp->key_fname[sizeof(sp->key_fname) - 1] = '\0';
            }
            else
            {
                strncpy(sp->cert_fname, fname, sizeof(sp->cert_fname)-1);
                sp->cert_fname[sizeof(sp->cert_fname)-1] = '\0';
                sp->key_fname[0] = '\0';
            }
        }
        return 1;
    }
#endif
    return 0;
}

int cs_get_peer_certificate_x509(COMSTACK cs, char **buf, int *len)
{

#if HAVE_GNUTLS_H
#if USE_GNUTLS_X509_CRT_PRINT
    struct tcpip_state *sp = (struct tcpip_state *) cs->cprivate;
    if (cs->type == ssl_type && sp->session)
    {
        unsigned cert_list_size;
        if (gnutls_certificate_type_get(sp->session) != GNUTLS_CRT_X509)
            return 0;
        const gnutls_datum_t *cert_list =
            gnutls_certificate_get_peers(sp->session, &cert_list_size);
        if (cert_list_size > 0)
        {
            gnutls_x509_crt_t cert;
            gnutls_datum_t cinfo;

            gnutls_x509_crt_init(&cert);
            gnutls_x509_crt_import(cert, &cert_list[0], GNUTLS_X509_FMT_DER);

            int ret =
                gnutls_x509_crt_print(cert, GNUTLS_CRT_PRINT_FULL, &cinfo);
            if (ret == 0)
            {
                size_t clen = strlen((char*) cinfo.data);
                if (clen > INT_MAX)
                {
                    gnutls_free(cinfo.data);
                    gnutls_x509_crt_deinit(cert);
                    return 0;
                }
                *buf = xstrdup((char *) cinfo.data);
                *len = (int) clen;
                gnutls_free(cinfo.data);
                gnutls_x509_crt_deinit(cert);
                return 1;
            }
            gnutls_x509_crt_deinit(cert);
        }
    }
#endif
#endif
    return 0;
}

int yaz_tcpip_set_head_only(COMSTACK cs, int head_only)
{
    if (cs->type == tcpip_type || cs->type == ssl_type)
    {
        tcpip_state *sp = (tcpip_state *)cs->cprivate;
        sp->head_only = head_only;
        /* what is buffered must be examined again from the start */
        yaz_cs_complete_reset(&sp->complete_state);
        return 0;
    }
    cs->cerrno = CSOUTSTATE;
    return -1;
}

const char *yaz_tcpip_get_error_details(COMSTACK cs)
{
    if (cs->type == tcpip_type || cs->type == ssl_type)
    {
        tcpip_state *sp = (tcpip_state *)cs->cprivate;
        if (wrbuf_len(sp->error_details))
            return wrbuf_cstr(sp->error_details);
    }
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
