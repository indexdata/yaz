/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
/* Compile the real GFS startup path with only the daemon call replaced.
   A placeholder listener avoids opening sockets or running a service. */
#if HAVE_CONFIG_H
#include <config.h>
#endif
#include <time.h>
static time_t test_time(time_t *t);
#define time(t) test_time(t)
#define yaz_daemon test_startup_daemon
#include "../src/statserv.c"
#undef yaz_daemon
#undef time
#include <yaz/test.h>
#ifndef _WIN32
#include <arpa/inet.h>
#endif
#if HAVE_TCPD_H
#include <netdb.h>
/* Compile the check with names from this test instead of those from DNS */
static int test_getnameinfo(const struct sockaddr *sa, socklen_t len,
                            char *host, socklen_t host_len,
                            char *serv, socklen_t serv_len, int flags);
static int test_getaddrinfo(const char *node, const char *service,
                            const struct addrinfo *hints,
                            struct addrinfo **res);
static void test_freeaddrinfo(struct addrinfo *res);
#define getnameinfo test_getnameinfo
#define getaddrinfo test_getaddrinfo
#define freeaddrinfo test_freeaddrinfo
#include "../src/tcpdchk.c"
#undef getnameinfo
#undef getaddrinfo
#undef freeaddrinfo
#endif

static int daemon_status;
static int daemon_calls;
static int ip_checks;
static int time_passed; /* seconds that statserv.c sees on top of the time */
static int inetd_expired;
#ifndef _WIN32
static int server_port; /* of the inetd session; network byte order */

static int get_port(const struct sockaddr *sa)
{
    return sa->sa_family == AF_INET6 ?
        ((const struct sockaddr_in6 *) sa)->sin6_port :
        ((const struct sockaddr_in *) sa)->sin_port;
}
#endif

static time_t test_time(time_t *t)
{
    return time(t) + time_passed;
}

int test_startup_daemon(const char *name, unsigned int flags,
                        void (*work)(void *), void *data,
                        const char *pidfile, const char *user)
{
    daemon_calls++;
    YAZ_CHECK(user && !strcmp(user, "service"));
    if (control_block.inetd)
    {
        /* Nothing may have asked check_ip yet: the real yaz_daemon switches
           user first and only then calls work. */
        YAZ_CHECK_EQ(ip_checks, 0);
        if (inetd_expired)
            pListener->deadline = 1;
        work(data);
    }
    return daemon_status;
}

static int startup_options(int argc, char **argv)
{
    return 0;
}

static void check_status(int status)
{
    struct iochan listener;
    char *argv[] = { "test_statserv_startup", 0 };
    daemon_status = status;
    daemon_calls = 0;
    memset(&listener, 0, sizeof(listener));
    pListener = &listener;
    control_block.options_func = startup_options;
    control_block.dynamic = 0;
    strcpy(control_block.setuid, "service");
    YAZ_CHECK_EQ(statserv_sc_main(0, 1, argv), status);
    YAZ_CHECK_EQ(daemon_calls, 1);
    pListener = 0;
    xml_config_close();
}

#ifndef _WIN32
static int check_ip_own(void *cd, const char *addr, int len, int type)
{
    return 0;
}

static int listen_fd;
static int bend_stops;

/* binds a listener, as check_options does for an address argument */
static int listen_options(int argc, char **argv)
{
    listen_fd = -1;
    if (add_listener("tcp:127.0.0.1:0", 0) == 0)
        listen_fd = pListener->fd;
    return 0;
}

static void start_threads(statserv_options_block *p)
{
    p->threads = 1;
}

static void start_own_check(statserv_options_block *p)
{
    p->check_ip = check_ip_own;
}

static void count_stop(statserv_options_block *p)
{
    bend_stops++;
}

#if YAZ_HAVE_XML2 || HAVE_TCPD_H
static void write_file(const char *fname, const char *content)
{
    FILE *f = fopen(fname, "w");

    YAZ_CHECK(f);
    if (f)
    {
        fputs(content, f);
        fclose(f);
    }
}
#endif

#if YAZ_HAVE_XML2
/* A refused server can be started again. What its configuration has is
   freed each time, which the leak check of ASan verifies */
static void check_refused_xml(void)
{
    static const char xml[] = "test_statserv_startup.xml.log";
    static const char cql[] = "test_statserv_startup.cql.log";
    static const char ccl[] = "test_statserv_startup.ccl.log";
    char *argv[] = { "test_statserv_startup", 0 };
    int i;

    write_file(cql, "index.cql.serverChoice = 1=1016\n");
    write_file(ccl, "ti u=4 s=pw\n");
    write_file(xml,
               "<yazgfs>"
               "<server id=\"a\">"
               "<cql2rpn>test_statserv_startup.cql.log</cql2rpn>"
               "<ccl2rpn>test_statserv_startup.ccl.log</ccl2rpn>"
               "<retrievalinfo><retrieval syntax=\"usmarc\"/></retrievalinfo>"
               "</server>"
               "<server id=\"b\"/>"
               "</yazgfs>");
    strcpy(control_block.xml_config, xml);
    daemon_calls = 0;
    for (i = 0; i < 2; i++)
    {
        YAZ_CHECK_EQ(statserv_sc_main(0, 1, argv), 1);
        YAZ_CHECK(gfs_server_list == 0);
        YAZ_CHECK(statserv_getcontrol() == &control_block);
    }
    YAZ_CHECK_EQ(daemon_calls, 0);
    *control_block.xml_config = '\0';
}
#endif

/* Options -d and -T: libwrap's check is not safe in threaded mode */
static void check_threads_tcpd(void)
{
    char *argv[] = { "test_statserv_startup", 0 };
    int (*saved)(void *, const char *, int, int) = control_block.check_ip;

    control_block.options_func = startup_options;
    control_block.threads = 1;
    strcpy(control_block.daemon_name, "name");
    daemon_calls = 0;
    YAZ_CHECK_EQ(statserv_sc_main(0, 1, argv), 1);
    YAZ_CHECK_EQ(daemon_calls, 0);
#if YAZ_HAVE_XML2
    check_refused_xml();
#endif

    /* an application that makes the check itself */
    control_block.check_ip = check_ip_own;
    check_status(0);
    control_block.check_ip = saved;

    /* bend_start may change the options too */
    control_block.bend_start = start_own_check;
    check_status(0);
    control_block.check_ip = saved;

    control_block.bend_start = start_threads;
    control_block.bend_stop = count_stop;
    control_block.threads = 0;
    control_block.options_func = listen_options;
    daemon_calls = 0;
    bend_stops = 0;
    YAZ_CHECK_EQ(statserv_sc_main(0, 1, argv), 1);
    YAZ_CHECK_EQ(daemon_calls, 0);
    YAZ_CHECK_EQ(bend_stops, 1);
    YAZ_CHECK(pListener == 0);
    YAZ_CHECK(listen_fd == -1 || fcntl(listen_fd, F_GETFD) == -1);
    control_block.bend_start = 0;
    control_block.bend_stop = 0;

    *control_block.daemon_name = '\0';
    check_status(0); /* threads only */
    control_block.threads = 0;
    strcpy(control_block.daemon_name, "name");
    check_status(0); /* daemon name only */
    *control_block.daemon_name = '\0';
}

static int ip_refuse;

/* address of client and server; the last one is IPv4 on an IPv6 socket */
static const char *inetd_host = "127.0.0.1";
static const char ipv6_host[] = "::1";
static const char mapped_host[] = "::ffff:127.0.0.1";
static const char *client_host = 0; /* if the client has another address */

static YAZ_SOCKLEN_T mk_addr(const char *host, struct sockaddr_storage *addr)
{
    memset(addr, 0, sizeof(*addr));
    if (strchr(host, ':'))
    {
        struct sockaddr_in6 *sin6 = (struct sockaddr_in6 *) addr;
        sin6->sin6_family = AF_INET6;
        YAZ_CHECK_EQ(inet_pton(AF_INET6, host, &sin6->sin6_addr), 1);
        return sizeof(*sin6);
    }
    else
    {
        struct sockaddr_in *sin = (struct sockaddr_in *) addr;
        sin->sin_family = AF_INET;
        YAZ_CHECK_EQ(inet_pton(AF_INET, host, &sin->sin_addr), 1);
        return sizeof(*sin);
    }
}

static int check_ip(void *cd, const char *addr, int len, int type)
{
    ip_checks++;
    YAZ_CHECK_EQ(type, inetd_host == ipv6_host ? AF_INET6 : AF_INET);
    YAZ_CHECK_EQ(((const struct sockaddr *) addr)->sa_family, type);
    /* pretend that the check took 100 seconds and outlasted the deadline */
    time_passed = 100;
    pListener->deadline = time(0) - 50;
    return ip_refuse;
}

/* Connects client fd[0] to server fd[1], using listener fd[2]. addr is set to
   the address of the server. Returns 0 if OK; errno otherwise */
static int connect_inetd(int *fd, struct sockaddr_storage *addr)
{
    YAZ_SOCKLEN_T len = mk_addr(inetd_host, addr);
    int off = 0;

    fd[1] = fd[2] = -1;
    if ((fd[0] = socket(addr->ss_family, SOCK_STREAM, 0)) < 0
        || (fd[2] = socket(addr->ss_family, SOCK_STREAM, 0)) < 0)
        return errno;
    if (inetd_host == mapped_host
        && (setsockopt(fd[0], IPPROTO_IPV6, IPV6_V6ONLY, &off, sizeof(off))
            || setsockopt(fd[2], IPPROTO_IPV6, IPV6_V6ONLY, &off,
                          sizeof(off))))
        return errno;
    if (client_host)
    {
        struct sockaddr_storage client;
        YAZ_SOCKLEN_T client_len = mk_addr(client_host, &client);

        if (bind(fd[0], (struct sockaddr *) &client, client_len))
            return errno;
    }
    if (bind(fd[2], (struct sockaddr *) addr, len) || listen(fd[2], 1)
        || getsockname(fd[2], (struct sockaddr *) addr, &len)
        || connect(fd[0], (struct sockaddr *) addr, len)
        || (fd[1] = accept(fd[2], 0, 0)) < 0)
        return errno;
    return 0;
}

/* Whether the system does not have the address, or a sandbox denies it */
static int is_unavailable(int err)
{
    switch (err)
    {
    case EACCES:
    case EPERM:
    case EAFNOSUPPORT:
    case EPROTONOSUPPORT:
    case EADDRNOTAVAIL:
    case ENETDOWN:
    case ENETUNREACH:
    case EHOSTUNREACH:
        return 1;
    case EINVAL:
    case ENOPROTOOPT:
        return inetd_host == mapped_host;
    }
    return 0;
}

/* The socket that inetd hands over as fd 0 is subject to check_ip too.
   That must not wait for a silent client. The other clients send a request,
   so that they get a response if they are served by mistake */
static void check_inetd(int (*func)(void *, const char *, int, int),
                        int refuse, int silent)
{
    static const char req[] = "GET /\r\n\r\n"; /* answered with a 400 */
    char *argv[] = { "test_statserv_startup", 0 };
    char buf[16];
    struct sockaddr_storage addr;
    int fd[3];
    int saved = dup(0);
    int c, i, err = connect_inetd(fd, &addr);

    YAZ_CHECK(saved >= 0);
    c = fd[0];
    if (err)
    {
        fprintf(stderr, "%s inetd: no connection to %s: %s\n",
                is_unavailable(err) ? "Skipping" : "Failed", inetd_host,
                strerror(err));
        YAZ_CHECK(is_unavailable(err));
    }
    else if (saved >= 0)
    {
        server_port = get_port((struct sockaddr *) &addr);
        YAZ_CHECK_EQ(dup2(fd[1], 0), 0);
        close(fd[1]);
        fd[1] = -1;
        if (!silent)
            YAZ_CHECK_EQ(write(c, req, sizeof(req) - 1), sizeof(req) - 1);
        daemon_status = 0;
        ip_checks = 0;
        time_passed = 0;
        ip_refuse = refuse;
        control_block.check_ip = func;
        control_block.inetd = 1;
        YAZ_CHECK_EQ(statserv_sc_main(0, 1, argv), 0);
        YAZ_CHECK_EQ(ip_checks, func == check_ip && !inetd_expired);
        YAZ_CHECK(pListener == 0);
        /* closes the socket if the server did not, or read would hang */
        dup2(saved, 0);
        YAZ_CHECK_EQ(read(c, buf, sizeof(buf)) > 0,
                     !refuse && !inetd_expired);
        control_block.inetd = 0;
        xml_config_close();
    }
    if (saved >= 0)
        close(saved);
    for (i = 0; i < 3; i++)
        if (fd[i] >= 0)
            close(fd[i]);
}

#if HAVE_TCPD_H
/* of all names */
static const char *resolved_addr = "127.0.0.1";
static const char *resolved_addr6 = "::1";

/* Client and server have the same address, but not the same name */
static int test_getnameinfo(const struct sockaddr *sa, socklen_t len,
                            char *host, socklen_t host_len,
                            char *serv, socklen_t serv_len, int flags)
{
    if (!(flags & NI_NAMEREQD))
        return getnameinfo(sa, len, host, host_len, serv, serv_len, flags);
    if (len < (sa->sa_family == AF_INET6 ? sizeof(struct sockaddr_in6) :
               sizeof(struct sockaddr_in)))
        return EAI_FAMILY; /* as the real one */
    yaz_snprintf(host, host_len, "%s.example.org",
                 get_port(sa) == server_port ? "server" : "client");
    return 0;
}

static struct addrinfo test_ai;

static int test_getaddrinfo(const char *node, const char *service,
                            const struct addrinfo *hints,
                            struct addrinfo **res)
{
    static struct sockaddr_in addr;
    static struct sockaddr_in6 addr6;
    static char name[NI_MAXHOST];

    if (hints->ai_flags & AI_NUMERICHOST)
        return getaddrinfo(node, service, hints, res);
    yaz_snprintf(name, sizeof(name), "%s", node);
    memset(&test_ai, 0, sizeof(test_ai));
    test_ai.ai_family = hints->ai_family;
    if (hints->ai_family == AF_INET6)
    {
        memset(&addr6, 0, sizeof(addr6));
        addr6.sin6_family = AF_INET6;
        YAZ_CHECK_EQ(inet_pton(AF_INET6, resolved_addr6, &addr6.sin6_addr), 1);
        test_ai.ai_addr = (struct sockaddr *) &addr6;
        test_ai.ai_addrlen = sizeof(addr6);
    }
    else
    {
        memset(&addr, 0, sizeof(addr));
        addr.sin_family = AF_INET;
        YAZ_CHECK_EQ(inet_pton(AF_INET, resolved_addr, &addr.sin_addr), 1);
        test_ai.ai_addr = (struct sockaddr *) &addr;
        test_ai.ai_addrlen = sizeof(addr);
    }
    test_ai.ai_canonname = name;
    *res = &test_ai;
    return 0;
}

static void test_freeaddrinfo(struct addrinfo *res)
{
    if (res != &test_ai)
        freeaddrinfo(res);
}

/* The server has address inetd_host; the client too, unless client_host */
static void check_rules(const char *allow, const char *deny, int refuse)
{
    static char allow_fname[] = "test_statserv_startup.allow.log";
    static char deny_fname[] = "test_statserv_startup.deny.log";
    char *saved_allow = hosts_allow_table, *saved_deny = hosts_deny_table;

    write_file(allow_fname, allow);
    write_file(deny_fname, deny);
    hosts_allow_table = allow_fname;
    hosts_deny_table = deny_fname;
    strcpy(control_block.daemon_name, "name");
    check_inetd(check_ip_tcpd, refuse, 0);
    *control_block.daemon_name = '\0';
    hosts_allow_table = saved_allow;
    hosts_deny_table = saved_deny;
}

/* also for IPv4 on an IPv6 socket, where rules have the IPv4 address */
static void check_tcpd_ipv4(void)
{
    check_rules("", "", 0);
    check_rules("", "name: 127.0.0.1\n", 1);
    check_rules("", "name: 127.0.0.2\n", 0);
    check_rules("", "other: ALL\n", 0);
    /* rules with address of the server */
    check_rules("", "name@127.0.0.1: ALL\n", 1);
    check_rules("", "name@127.0.0.2: ALL\n", 0);
    check_rules("name@127.0.0.1: ALL\n", "ALL: ALL\n", 0);
    check_rules("name@127.0.0.2: ALL\n", "ALL: ALL\n", 1);
}

/* The client has address 127.0.0.2, which not all systems have */
static void check_tcpd_two_hosts(const char *client)
{
    client_host = client;
    check_rules("", "name: 127.0.0.2\n", 1);
    check_rules("", "name: 127.0.0.1\n", 0);
    check_rules("", "name@127.0.0.1: ALL\n", 1);
    check_rules("", "name@127.0.0.2: ALL\n", 0);
    check_rules("name@127.0.0.1: 127.0.0.2\n", "ALL: ALL\n", 0);
    check_rules("name@127.0.0.2: 127.0.0.1\n", "ALL: ALL\n", 1);
    client_host = 0;
}

static void check_tcpd_ipv6(void)
{
    check_rules("", "", 0);
    check_rules("", "name: [::1]\n", 1);
    check_rules("", "name: [::2]\n", 0);
    check_rules("", "name@[::1]: ALL\n", 1);
    check_rules("", "name@[::2]: ALL\n", 0);
    check_rules("name@[::1]: ALL\n", "ALL: ALL\n", 0);
    check_rules("name@[::2]: ALL\n", "ALL: ALL\n", 1);
}

static void check_tcpd_names(void)
{
    check_rules("", "name@server.example.org: ALL\n", 1);
    check_rules("", "name@.example.org: ALL\n", 1);
    check_rules("", "name@client.example.org: ALL\n", 0);
    check_rules("name@server.example.org: ALL\n", "ALL: ALL\n", 0);
    check_rules("name@client.example.org: ALL\n", "ALL: ALL\n", 1);
    check_rules("", "name: client.example.org\n", 1);
    check_rules("", "name: server.example.org\n", 0);
    /* names that do not resolve back to the address are not trusted */
    resolved_addr = "127.0.0.9";
    resolved_addr6 = "::9";
    check_rules("name@server.example.org: ALL\n", "ALL: ALL\n", 1);
    check_rules("name: client.example.org\n", "ALL: ALL\n", 1);
    resolved_addr = "127.0.0.1";
    resolved_addr6 = "::1";
}

static void check_tcpd(void)
{
    check_tcpd_ipv4();
    check_tcpd_two_hosts("127.0.0.2");
    check_tcpd_names();
    inetd_host = mapped_host;
    check_tcpd_ipv4();
    check_tcpd_two_hosts("::ffff:127.0.0.2");
    check_tcpd_names();
    inetd_host = ipv6_host;
    check_tcpd_ipv6();
    check_tcpd_names();
    inetd_host = "127.0.0.1";
}
#endif
#endif

int main(int argc, char **argv)
{
#ifndef _WIN32
    /* the inetd tests need fd 0. Do not let another file get it */
    if (fcntl(0, F_GETFD) == -1 && open("/dev/null", O_RDWR) != 0)
        return 1;
#endif
    YAZ_CHECK_INIT(argc, argv);
    YAZ_CHECK_LOG();
    check_status(0);
    check_status(1);
    check_status(7);
#ifndef _WIN32
    check_threads_tcpd();
    check_inetd(check_ip, 0, 0);
    check_inetd(check_ip, 1, 0);
    check_inetd(check_ip, 1, 1);
    inetd_expired = 1; /* the time was up before the check */
    check_inetd(check_ip, 0, 0);
    inetd_expired = 0;
    inetd_host = ipv6_host;
    check_inetd(check_ip, 0, 0);
    check_inetd(check_ip, 1, 0);
    inetd_host = mapped_host;
    check_inetd(check_ip, 0, 0);
    check_inetd(check_ip, 1, 0);
    inetd_host = "127.0.0.1";
#if HAVE_TCPD_H
    check_tcpd();
#endif
#endif
    YAZ_CHECK_TERM;
}
