/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
/* Use the real server selection with an in-memory virtual-host configuration. */
#include "../src/statserv.c"
#include <yaz/test.h>
#include <yaz/diagbib1.h>
#if HAVE_SYS_SOCKET_H
#include <sys/socket.h>
#endif

#if YAZ_HAVE_XML2
static struct gfs_server servers[2];
static int inits[2], searches[2], closes[2];
static int use_handle;
static int auth_inits, auth_searches, auth_closes;
static const char *auth_user;
static char connection[20];
static const char *peer_address;

static int pipelined; /* requests that follow in the same read */
static int put_blocked; /* the client does not read its responses */

static char dirs[2][FILENAME_MAX+1];

static void check_dir(int n)
{
    char cwd[FILENAME_MAX+1];
    YAZ_CHECK(getcwd(cwd, FILENAME_MAX) && !strcmp(cwd, dirs[n]));
}

static int search_a(void *handle, bend_search_rr *rr)
{
    YAZ_CHECK(handle == (use_handle ? &servers[0] : 0));
    YAZ_CHECK(statserv_getcontrol() == &servers[0].cb);
    searches[0]++;
    rr->hits = 0;
    return 0;
}

static int search_b(void *handle, bend_search_rr *rr)
{
    YAZ_CHECK(handle == (use_handle ? &servers[1] : 0));
    YAZ_CHECK(statserv_getcontrol() == &servers[1].cb);
    searches[1]++;
    rr->hits = 0;
    return 0;
}

static bend_initresult *init(bend_initrequest *rr)
{
    static bend_initresult result;
    int n = statserv_getcontrol() == &servers[1].cb;
    check_dir(n);
    inits[n]++;
    YAZ_CHECK(rr->peer_name && !strcmp(rr->peer_name, peer_address ?
                                       peer_address : "unknown"));
    memset(&result, 0, sizeof(result));
    result.handle = use_handle ? &servers[n] : 0;
    rr->bend_search = n ? search_b : search_a;
    return &result;
}

static void close_backend(void *handle)
{
    int n = handle == &servers[1];
    YAZ_CHECK(handle != 0);
    YAZ_CHECK(statserv_getcontrol() == &servers[n].cb);
    check_dir(n); /* closed in its own directory, not that of the next host */
    closes[n]++;
}

#ifdef _WIN32
static SOCKET alive_fd;

/* Windows has no socketpair: connect two TCP sockets over loopback. */
static int alive_socket_pair(SOCKET fds[2])
{
    SOCKET listener = INVALID_SOCKET;
    struct sockaddr_in addr;
    int addr_len = sizeof(addr);

    fds[0] = fds[1] = INVALID_SOCKET;
    listener = socket(AF_INET, SOCK_STREAM, 0);
    if (listener == INVALID_SOCKET)
        goto fail;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    if (bind(listener, (struct sockaddr *) &addr, sizeof(addr)) == SOCKET_ERROR
        || getsockname(listener, (struct sockaddr *) &addr, &addr_len)
        == SOCKET_ERROR
        || listen(listener, 1) == SOCKET_ERROR)
        goto fail;
    fds[1] = socket(AF_INET, SOCK_STREAM, 0);
    if (fds[1] == INVALID_SOCKET
        || connect(fds[1], (struct sockaddr *) &addr, sizeof(addr))
        == SOCKET_ERROR)
        goto fail;
    fds[0] = accept(listener, 0, 0);
    if (fds[0] == INVALID_SOCKET)
        goto fail;
    closesocket(listener);
    return 0;

fail:
    if (listener != INVALID_SOCKET)
        closesocket(listener);
    if (fds[0] != INVALID_SOCKET)
        closesocket(fds[0]);
    if (fds[1] != INVALID_SOCKET)
        closesocket(fds[1]);
    return -1;
}
#else
static int alive_fd;
#endif

/* The first search has another request arrive while it is in progress. */
static int search_alive(void *handle, bend_search_rr *rr)
{
    if (searches[0]++ == 0)
    {
#ifdef _WIN32
        /* Wait for TCP delivery before the nonblocking liveness check. */
        fd_set read_fds;
        struct timeval timeout = {5, 0};
        YAZ_CHECK_EQ(send(alive_fd, "x", 1, 0), 1);
        FD_ZERO(&read_fds);
        FD_SET((SOCKET) iochan_getfd(rr->association->client_chan), &read_fds);
        YAZ_CHECK_EQ(select(0, &read_fds, 0, 0, &timeout), 1);
#else
        YAZ_CHECK_EQ(write(alive_fd, "x", 1), 1);
#endif
        YAZ_CHECK(bend_assoc_is_alive(rr->association));
        /* not decoded yet and the request in progress is intact */
        YAZ_CHECK(request_head(&rr->association->incoming) == 0);
        YAZ_CHECK(rr->num_bases == 1 && !strcmp(rr->basenames[0], "db"));
    }
    rr->hits = 0;
    return 0;
}

static bend_initresult *init_alive(bend_initrequest *rr)
{
    static bend_initresult result;
    memset(&result, 0, sizeof(result));
    rr->bend_search = search_alive;
    return &result;
}

/* The handle of a session is the name of the user that logged in. */
static int search_auth(void *handle, bend_search_rr *rr)
{
    auth_user = (const char *) handle;
    auth_searches++;
    rr->hits = 0;
    return 0;
}

static bend_initresult *init_auth(bend_initrequest *rr)
{
    static bend_initresult result;
    const char *open = rr->auth && rr->auth->which == Z_IdAuthentication_open
        ? rr->auth->u.open : "";
    auth_inits++;
    memset(&result, 0, sizeof(result));
    rr->bend_search = search_auth;
    if (!strcmp(open, "alice/wonderland"))
        result.handle = "alice";
    else if (!strcmp(open, "bob/builder"))
        result.handle = "bob";
    else
        result.errcode = YAZ_BIB1_INIT_AC_BAD_USERID_AND_OR_PASSWORD;
    return &result;
}

static void close_auth(void *handle)
{
    auth_closes++;
}

static int get(COMSTACK cs, char **buf, int *size)
{
    xfree(*buf);
    *buf = xstrdup((const char *) cs->user);
    *size = strlen(*buf);
    return *size;
}

static int more(COMSTACK cs)
{
    if (!pipelined)
        return 0;
    pipelined--;
    return 1;
}

static int put(COMSTACK cs, char *buf, int size)
{
    cs->io_pending = put_blocked ? CS_WANT_WRITE : 0;
    return put_blocked;
}

static const char *addrstr(COMSTACK cs)
{
    return peer_address;
}

static void send_get_headers(association *assoc, const char *path,
                             const char *host, const char *headers, int status)
{
    WRBUF wire = wrbuf_alloc();
    ODR dec = odr_createmem(ODR_DECODE);
    wrbuf_printf(wire, "GET %s HTTP/1.1\r\nHost: %s\r\n", path, host);
    wrbuf_puts(wire, headers);
    wrbuf_puts(wire, "\r\n");
    assoc->client_link->user = (void *) wrbuf_cstr(wire);
    assoc->cs_get_mask = EVENT_INPUT;
    ir_session(assoc->client_chan, EVENT_INPUT);
    request *response = request_deq(&assoc->outgoing);
    YAZ_CHECK(response != 0);
    if (response)
    {
        Z_GDU *reply = 0;
        odr_setbuf(dec, response->response, response->len_response, 0);
        YAZ_CHECK(z_GDU(dec, &reply, 0, 0));
        YAZ_CHECK(reply && reply->which == Z_GDU_HTTP_Response);
        *connection = '\0';
        if (reply && reply->which == Z_GDU_HTTP_Response)
        {
            const char *v = z_HTTP_header_lookup(
                reply->u.HTTP_Response->headers, "Connection");
            YAZ_CHECK_EQ(reply->u.HTTP_Response->code, status);
            if (v)
                yaz_snprintf(connection, sizeof connection, "%s", v);
        }
        request_release(response);
    }
    assoc->client_link->user = 0;
    odr_destroy(dec);
    wrbuf_destroy(wire);
}

static void send_search_args(association *assoc, const char *host,
                             const char *args, const char *headers, int status)
{
    WRBUF path = wrbuf_alloc();
    wrbuf_puts(path, "/db?version=1.2&operation=searchRetrieve&"
               "query=cql.allRecords%3D1");
    wrbuf_puts(path, args);
    send_get_headers(assoc, wrbuf_cstr(path), host, headers, status);
    wrbuf_destroy(path);
}

static void send_get(association *assoc, const char *path, const char *host,
                     int status)
{
    send_get_headers(assoc, path, host, "", status);
}

static void send_search(association *assoc, const char *host, int status)
{
    send_get(assoc, "/db?version=1.2&operation=searchRetrieve&"
             "query=cql.allRecords%3D1", host, status);
}

static void tst_switch(int nonnull)
{
    struct comstack cs;
    IOCHAN chan = iochan_create(-1, ir_session, EVENT_INPUT, 0);
    memset(servers, 0, sizeof(servers));
    memset(inits, 0, sizeof(inits));
    memset(searches, 0, sizeof(searches));
    memset(closes, 0, sizeof(closes));
    use_handle = nonnull;
    peer_address = "test";
    for (int i = 0; i < 2; i++)
    {
        servers[i].cb = control_block;
        servers[i].cb.bend_init = init;
        servers[i].cb.bend_close = close_backend;
    }
    servers[0].host = "a.example";
    servers[1].host = "b.example";
    servers[0].directory = ".";
    servers[1].directory = "..";
    for (int i = 0; i < 2; i++)
    {
        gfs_server_chdir(&servers[i]);
        YAZ_CHECK(getcwd(dirs[i], FILENAME_MAX) != 0);
    }
    YAZ_CHECK(strcmp(dirs[0], dirs[1]));
    servers[0].next = &servers[1];
    gfs_server_list = servers;
    strcpy(control_block.xml_config, "in-memory");
    memset(&cs, 0, sizeof(cs));
    cs.protocol = PROTO_HTTP;
    cs.f_get = get;
    cs.f_more = more;
    cs.f_addrstr = addrstr;
    association *assoc = create_association(chan, &cs, 0);
    iochan_setdata(chan, assoc);

    send_search(assoc, "a.example", 200);
    send_search(assoc, "a.example", 200);
    YAZ_CHECK_EQ(inits[0], 1); /* reuse on the same host */
    YAZ_CHECK_EQ(searches[0], 2);
    send_search(assoc, "b.example", 200);
    YAZ_CHECK_EQ(inits[1], 1);
    YAZ_CHECK_EQ(searches[0], 2);
    YAZ_CHECK_EQ(searches[1], 1);
    YAZ_CHECK_EQ(closes[0], nonnull);
    send_search(assoc, "a.example", 200);
    YAZ_CHECK_EQ(inits[0], 2);
    YAZ_CHECK_EQ(searches[0], 3);
    YAZ_CHECK_EQ(closes[1], nonnull);

    /* Forced reopening must also discard a stateless backend's callbacks. */
    YAZ_CHECK(control_association(assoc, "a.example", 1));
    YAZ_CHECK(assoc->init == 0);
    YAZ_CHECK(assoc->backend == 0);
    send_search(assoc, "a.example", 200);
    YAZ_CHECK_EQ(inits[0], 3);
    YAZ_CHECK_EQ(closes[0], 2 * nonnull);

    /* cs_addrstr returns NULL once the peer has reset the connection. */
    peer_address = 0;
    YAZ_CHECK(control_association(assoc, "a.example", 1));
    send_search(assoc, "a.example", 200);
    YAZ_CHECK_EQ(inits[0], 4);
    YAZ_CHECK_EQ(closes[0], 3 * nonnull);

    send_search(assoc, "unknown.example", 404);
    YAZ_CHECK(assoc->init == 0);
    YAZ_CHECK(assoc->backend == 0);
    YAZ_CHECK(assoc->last_control == 0);
    YAZ_CHECK_EQ(closes[0], 4 * nonnull);
    destroy_association(assoc);
    xfree(chan);
    gfs_server_list = 0;
    control_block.xml_config[0] = 0;
    statserv_setcontrol(&control_block);
}

/* bend_assoc_is_alive is called while a request is being processed. Input
   that arrives meanwhile must wait until that request is done and, if
   unsent is set, until its response is sent. */
static void tst_alive(int unsent)
{
    struct comstack cs;
#ifdef _WIN32
    SOCKET fds[2];
    WSADATA wsa_data;
#else
    int fds[2];
#endif
    int result;
    IOCHAN chan;
    association *assoc;
    request *response;

#ifdef _WIN32
    result = WSAStartup(MAKEWORD(1, 1), &wsa_data);
    YAZ_CHECK_EQ(result, 0);
    if (result)
        return;
    result = alive_socket_pair(fds);
#else
    result = socketpair(AF_UNIX, SOCK_STREAM, 0, fds);
#endif
    YAZ_CHECK_EQ(result, 0);
    if (result)
    {
#ifdef _WIN32
        WSACleanup();
#endif
        return;
    }
    chan = iochan_create((int) fds[0], ir_session, EVENT_INPUT, 0);
    alive_fd = fds[1];
    memset(servers, 0, sizeof(servers));
    memset(searches, 0, sizeof(searches));
    servers[0].cb = control_block;
    servers[0].cb.bend_init = init_alive;
    servers[0].cb.bend_close = close_backend;
    gfs_server_list = servers;
    strcpy(control_block.xml_config, "in-memory");
    memset(&cs, 0, sizeof(cs));
    cs.protocol = PROTO_HTTP;
    cs.f_get = get;
    cs.f_more = more;
    cs.f_addrstr = addrstr;
    cs.f_put = put;
    assoc = create_association(chan, &cs, 0);
    iochan_setdata(chan, assoc);

    if (unsent)
    {
        cs.user = "GET /db?version=1.2&operation=searchRetrieve&"
            "query=cql.allRecords%3D1 HTTP/1.1\r\nHost: a.example\r\n\r\n";
        assoc->cs_get_mask = EVENT_INPUT;
        put_blocked = 1;
        ir_session(chan, EVENT_INPUT);
        YAZ_CHECK_EQ(searches[0], 1);
        YAZ_CHECK_EQ(chan->force_event, EVENT_INPUT);
        chan->force_event = 0;
        ir_session(chan, EVENT_INPUT); /* too early */
        ir_session(chan, EVENT_OUTPUT);
        YAZ_CHECK_EQ(searches[0], 1);
        YAZ_CHECK_EQ(assoc->outgoing.num, 1);
        YAZ_CHECK_EQ(iochan_getflags(chan), EVENT_OUTPUT);
        put_blocked = 0;
        ir_session(chan, EVENT_OUTPUT);
    }
    else
        send_search(assoc, "a.example", 200);
    YAZ_CHECK_EQ(searches[0], 1);

    /* the request read during the search is left for the event loop */
    YAZ_CHECK_EQ(chan->force_event, EVENT_INPUT);
    if (chan->force_event == EVENT_INPUT)
        ir_session(chan, EVENT_INPUT);
    YAZ_CHECK_EQ(searches[0], 2);
    response = request_deq(&assoc->outgoing);
    YAZ_CHECK(response != 0);
    if (response)
        request_release(response);

    destroy_association(assoc);
    xfree(chan);
#ifdef _WIN32
    closesocket(fds[0]);
    closesocket(fds[1]);
    WSACleanup();
#else
    close(fds[0]);
    close(fds[1]);
#endif
    gfs_server_list = 0;
    control_block.xml_config[0] = 0;
    statserv_setcontrol(&control_block);
}

/* A request waits until the response to the one before it is sent. */
static void tst_pipeline(void)
{
    struct comstack cs;
    IOCHAN chan = iochan_create(-1, ir_session, EVENT_INPUT, 0);
    association *assoc;

    memset(servers, 0, sizeof(servers));
    memset(searches, 0, sizeof(searches));
    use_handle = 0;
    servers[0].cb = control_block;
    servers[0].cb.bend_init = init;
    gfs_server_list = servers;
    strcpy(control_block.xml_config, "in-memory");
    memset(&cs, 0, sizeof(cs));
    cs.protocol = PROTO_HTTP;
    cs.f_get = get;
    cs.f_more = more;
    cs.f_put = put;
    cs.f_addrstr = addrstr;
    cs.user = "GET /db?version=1.2&operation=searchRetrieve&"
        "query=cql.allRecords%3D1 HTTP/1.1\r\nHost: a.example\r\n\r\n";
    assoc = create_association(chan, &cs, 0);
    iochan_setdata(chan, assoc);
    assoc->cs_get_mask = EVENT_INPUT;

    pipelined = 2; /* three requests in one read */
    put_blocked = 1;
    ir_session(chan, EVENT_INPUT);
    ir_session(chan, EVENT_OUTPUT);
    /* one response is held and nothing is read before it is sent */
    YAZ_CHECK_EQ(searches[0], 1);
    YAZ_CHECK_EQ(assoc->outgoing.num, 1);
    YAZ_CHECK_EQ(assoc->incoming.num, 2);
    YAZ_CHECK_EQ(iochan_getflags(chan), EVENT_OUTPUT);

    put_blocked = 0;
    ir_session(chan, EVENT_OUTPUT);
    YAZ_CHECK_EQ(searches[0], 2);
    YAZ_CHECK_EQ(assoc->outgoing.num, 1);
    YAZ_CHECK_EQ(iochan_getflags(chan), EVENT_OUTPUT);
    ir_session(chan, EVENT_OUTPUT);
    YAZ_CHECK_EQ(searches[0], 3);
    ir_session(chan, EVENT_OUTPUT);
    YAZ_CHECK_EQ(searches[0], 3);
    YAZ_CHECK(request_head(&assoc->outgoing) == 0);
    YAZ_CHECK(request_head(&assoc->incoming) == 0);
    YAZ_CHECK_EQ(iochan_getflags(chan), EVENT_INPUT);
    YAZ_CHECK_EQ(chan->force_event, 0);

    /* a closing session does not poll for input that it will not read */
    cs.user = "GET /db?version=1.2&operation=searchRetrieve&"
        "query=cql.allRecords%3D1 HTTP/1.1\r\nHost: a.example\r\n"
        "Connection: close\r\n\r\n";
    put_blocked = 1;
    ir_session(chan, EVENT_INPUT);
    ir_session(chan, EVENT_OUTPUT);
    YAZ_CHECK_EQ(searches[0], 4);
    YAZ_CHECK_EQ(assoc->state, ASSOC_DEAD);
    YAZ_CHECK_EQ(iochan_getflags(chan), EVENT_OUTPUT);
    put_blocked = 0;
    ir_session(chan, EVENT_OUTPUT);
    YAZ_CHECK_EQ(chan->force_event, EVENT_TIMEOUT);

    destroy_association(assoc);
    xfree(chan);
    gfs_server_list = 0;
    control_block.xml_config[0] = 0;
    statserv_setcontrol(&control_block);
}

/* Requests of several users on one connection, as a reverse proxy that
   keeps its server connection open sends them. */
static void tst_auth(const char *intruder, const char *forwarded)
{
    const char *alice = "&x-username=alice&x-password=wonderland";
    const char *bob = "&x-username=bob&x-password=builder";
    struct comstack cs;
    IOCHAN chan = iochan_create(-1, ir_session, EVENT_INPUT, 0);
    association *assoc;
    statserv_options_block saved = control_block;

    auth_inits = auth_searches = auth_closes = 0;
    auth_user = 0;
    control_block.bend_init = init_auth;
    control_block.bend_close = close_auth;
    memset(&cs, 0, sizeof(cs));
    cs.protocol = PROTO_HTTP;
    cs.f_get = get;
    cs.f_more = more;
    cs.f_addrstr = addrstr;
    assoc = create_association(chan, &cs, 0);
    iochan_setdata(chan, assoc);

    send_search_args(assoc, "a.example", alice, "", 200);
    send_search_args(assoc, "a.example", alice, "", 200);
    YAZ_CHECK_EQ(auth_inits, 1); /* reuse for the same user */
    YAZ_CHECK_EQ(auth_searches, 2);
    YAZ_CHECK(auth_user && !strcmp(auth_user, "alice"));
    YAZ_CHECK(!strcmp(connection, "Keep-Alive"));

    send_search_args(assoc, "a.example", bob, "", 200);
    YAZ_CHECK_EQ(auth_inits, 2); /* another user gets a session of its own */
    YAZ_CHECK_EQ(auth_closes, 1);
    YAZ_CHECK_EQ(auth_searches, 3);
    YAZ_CHECK(auth_user && !strcmp(auth_user, "bob"));

    send_search_args(assoc, "a.example", bob, forwarded, 200);
    YAZ_CHECK_EQ(auth_inits, 3); /* and so does another forwarded client */
    YAZ_CHECK_EQ(auth_closes, 2);
    send_search_args(assoc, "a.example", bob, forwarded, 200);
    YAZ_CHECK_EQ(auth_inits, 3);
    YAZ_CHECK_EQ(auth_searches, 5);

    /* Bad or no credentials must not be served by the previous session. */
    send_search_args(assoc, "a.example", intruder, forwarded, 200);
    YAZ_CHECK_EQ(auth_inits, 4);
    YAZ_CHECK_EQ(auth_closes, 3);
    YAZ_CHECK_EQ(auth_searches, 5);
    YAZ_CHECK(assoc->init == 0);
    YAZ_CHECK(assoc->backend == 0);
    YAZ_CHECK_EQ(assoc->state, ASSOC_DEAD);
    YAZ_CHECK(!strcmp(connection, "close"));

    destroy_association(assoc);
    YAZ_CHECK_EQ(auth_closes, 3);
    xfree(chan);
    control_block = saved;
    statserv_setcontrol(&control_block);
}

/* A long X-Forwarded-For does not hide the credentials of a request. */
static void tst_auth_long_forwarded(void)
{
    WRBUF w = wrbuf_alloc();
    wrbuf_puts(w, "X-Forwarded-For: 192.0.2.1");
    while (wrbuf_len(w) < 5000)
        wrbuf_puts(w, ", 192.0.2.1");
    wrbuf_puts(w, "\r\n");
    tst_auth("", wrbuf_cstr(w));
    tst_auth("&x-username=alice&x-password=wrong", wrbuf_cstr(w));
    wrbuf_destroy(w);
}

/* docpath names a file or directory; it is not a prefix of other names. */
static void tst_docpath(void)
{
    struct comstack cs;
    IOCHAN chan = iochan_create(-1, ir_session, EVENT_INPUT, 0);
    association *assoc;
    memset(servers, 0, sizeof(servers));
    memset(searches, 0, sizeof(searches));
    use_handle = 0;
    servers[0].cb = control_block;
    servers[0].cb.bend_init = init;
    servers[0].host = "a.example";
    servers[0].docpath = "d";
    gfs_server_list = servers;
    strcpy(control_block.xml_config, "in-memory");
    memset(&cs, 0, sizeof(cs));
    cs.protocol = PROTO_HTTP;
    cs.f_get = get;
    cs.f_more = more;
    cs.f_addrstr = addrstr;
    assoc = create_association(chan, &cs, 0);
    iochan_setdata(chan, assoc);

    /* No such files, but these are file requests: not found. */
    send_get(assoc, "/d", "a.example", 404);
    send_get(assoc, "/d/none.txt", "a.example", 404);
    send_get(assoc, "/d?version=1.2&operation=searchRetrieve&"
             "query=cql.allRecords%3D1", "a.example", 404);
    YAZ_CHECK_EQ(searches[0], 0);
    /* /db is not below d and goes to SRU. */
    send_search(assoc, "a.example", 200);
    YAZ_CHECK_EQ(searches[0], 1);

    servers[0].docpath = "d/";
    send_get(assoc, "/d/none.txt", "a.example", 404);
    send_search(assoc, "a.example", 200);
    YAZ_CHECK_EQ(searches[0], 2);

    /* Only an absolute docpath serves a file named by an absolute path. */
    servers[0].docpath = "/d";
    send_get(assoc, "//d/none.txt", "a.example", 404);
    servers[0].docpath = "";
    send_get(assoc, "/d/none.txt", "a.example", 404);
    send_get(assoc, "//d/none.txt", "a.example", 403);
    servers[0].directory = ".";
    send_get(assoc, "/d/none.txt", "a.example", 404);
    send_get(assoc, "//d/none.txt", "a.example", 403);
    destroy_association(assoc);
    xfree(chan);
    gfs_server_list = 0;
    control_block.xml_config[0] = 0;
    statserv_setcontrol(&control_block);
}

/* The first message of a session is received before a server is selected. */
static void tst_recv_limit(void)
{
    static int listen_b[] = {2, -1};
    struct comstack cs;
    IOCHAN chan = iochan_create(-1, ir_session, EVENT_INPUT, 2);
    association *assoc;
    int i;

    memset(servers, 0, sizeof(servers));
    memset(&cs, 0, sizeof(cs));
    cs.protocol = PROTO_HTTP;
    assoc = create_association(chan, &cs, 0);
    YAZ_CHECK_EQ(cs.max_recv_bytes, control_block.maxrecordsize);
    destroy_association(assoc);

    for (i = 0; i < 2; i++)
        servers[i].cb = control_block;
    servers[0].cb.maxrecordsize = 1000;
    servers[1].cb.maxrecordsize = 5000;
    servers[1].listen_ref = listen_b;
    servers[0].next = &servers[1];
    gfs_server_list = servers;
    strcpy(control_block.xml_config, "in-memory");
    YAZ_CHECK_EQ(statserv_max_recv_bytes(1), 1000);
    YAZ_CHECK_EQ(statserv_max_recv_bytes(2), 5000);
    assoc = create_association(chan, &cs, 0);
    YAZ_CHECK_EQ(cs.max_recv_bytes, 5000);
    YAZ_CHECK(control_association(assoc, 0, 0));
    YAZ_CHECK_EQ(cs.max_recv_bytes, 1000);
    destroy_association(assoc);
    xfree(chan);
    gfs_server_list = 0;
    control_block.xml_config[0] = 0;
    statserv_setcontrol(&control_block);
}
#endif

int main(int argc, char **argv)
{
    YAZ_CHECK_INIT(argc, argv);
    YAZ_CHECK_LOG();
#if YAZ_HAVE_XML2
    YAZ_CHECK_EQ(xml_config_open(), 0);
    statserv_setcontrol(&control_block);
    tst_switch(0);
    tst_switch(1);
    tst_alive(0);
    tst_alive(1);
    tst_pipeline();
    tst_auth("", "X-Forwarded-For: 192.0.2.1\r\n");
    tst_auth("&x-username=alice&x-password=wrong",
             "X-Forwarded-For: 192.0.2.1\r\n");
    tst_auth_long_forwarded();
    tst_docpath();
    tst_recv_limit();
    xml_config_close();
#endif
    YAZ_CHECK_TERM;
}
