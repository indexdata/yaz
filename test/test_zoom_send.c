/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif
#include <string.h>
#include <errno.h>
#if HAVE_SYS_TYPES_H
#include <sys/types.h>
#endif
#if HAVE_SYS_TIME_H
#include <sys/time.h>
#endif
#if HAVE_SYS_SOCKET_H
#include <sys/socket.h>
#endif
#if HAVE_NETINET_IN_H
#include <netinet/in.h>
#endif
#if HAVE_UNISTD_H
#include <unistd.h>
#endif
#include <yaz/test.h>
#include <yaz/diagbib1.h>
#include <yaz/wrbuf.h>
#include <yaz/xmalloc.h>
#include <yaz/snprintf.h>
#include <yaz/copy_types.h>
#include <yaz/sortspec.h>
#include <yaz/diagbib1.h>
#include "../src/zoom-p.h"

static int writes;

static int put_request(COMSTACK cs, char *buf, int len)
{
    const char expected[] = "POST /valid HTTP/1.1\r\n";
    writes++;
    YAZ_CHECK(len >= sizeof(expected) - 1);
    if (len >= sizeof(expected) - 1)
    {
        YAZ_CHECK(!memcmp(buf, expected, sizeof(expected) - 1));
    }
    return 0;
}

static void check_encoding_failure(int invalid_method)
{
    ZOOM_connection c = ZOOM_connection_create(0);
    struct comstack cs;
    const char *message = 0;
    int len;
    memset(&cs, 0, sizeof(cs));
    cs.f_put = put_request;
    c->cs = &cs;
    writes = 0;
    Z_GDU *gdu = z_get_HTTP_Request_uri(
        c->odr_out,
        invalid_method ? "http://example.org/valid"
                       : "http://example.org/database name",
        0, 0);
    if (invalid_method)
        gdu->u.HTTP_Request->method = "GET\r\nInjected: yes";
    YAZ_CHECK_EQ(ZOOM_send_GDU(c, gdu), zoom_complete);
    YAZ_CHECK_EQ(ZOOM_connection_error(c, &message, 0), ZOOM_ERROR_ENCODE);
    YAZ_CHECK(message && !strcmp(message, "Encoding failed"));
    YAZ_CHECK_EQ(writes, 0);
    YAZ_CHECK_EQ(odr_geterror(c->odr_out), 0);
    odr_getbuf(c->odr_out, &len, 0);
    YAZ_CHECK_EQ(len, 0);

    /* As for a new operation, clear the connection error. Do not reset
       odr_out here: the failed send must have left it ready for reuse. */
    ZOOM_set_error(c, ZOOM_ERROR_NONE, 0);
    gdu = z_get_HTTP_Request_uri(c->odr_out, "http://example.org/valid", 0, 0);
    YAZ_CHECK_EQ(ZOOM_send_GDU(c, gdu), zoom_pending);
    YAZ_CHECK_EQ(ZOOM_connection_error(c, 0, 0), 0);
    YAZ_CHECK_EQ(writes, 1);
    c->cs = 0; /* the test owns this in-memory transport */
    ZOOM_connection_destroy(c);
}

static int closes;

static int get_http_response(COMSTACK cs, char **buf, int *size)
{
    const char response[] =
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: text/xml\r\n"
        "Content-Length: 144\r\n"
        "\r\n"
        "<searchRetrieveResponse xmlns=\"http://www.loc.gov/zing/srw/\">"
        "<version>1.1</version><numberOfRecords>0</numberOfRecords>"
        "</searchRetrieveResponse>";
    int len = sizeof(response) - 1;

    xfree(*buf);
    *buf = (char *) xmalloc(len);
    *size = len;
    memcpy(*buf, response, len);
    return len;
}

static void close_comstack(COMSTACK cs)
{
    closes++;
}

/* a Z39.50 target answers Init with an SRU response */
static void check_http_response_on_z3950(void)
{
    ZOOM_connection c = ZOOM_connection_create(0);
    struct comstack cs;

    memset(&cs, 0, sizeof(cs));
    cs.f_get = get_http_response;
    cs.f_close = close_comstack;
    cs.event = CS_DATA;
    c->cs = &cs;
    closes = 0;
    ZOOM_connection_add_task(c, ZOOM_TASK_CONNECT);
    ZOOM_connection_set_mask(c, ZOOM_SELECT_READ);
    ZOOM_connection_fire_event_socket(c, ZOOM_SELECT_READ);
    YAZ_CHECK_EQ(ZOOM_connection_error(c, 0, 0), ZOOM_ERROR_DECODE);
    YAZ_CHECK(!c->reconnect_ok);
    YAZ_CHECK(!c->cs);
    YAZ_CHECK_EQ(closes, 1);
    c->cs = 0; /* the test owns this in-memory transport */
    ZOOM_connection_destroy(c);
}

static int sort_requests;

static int put_sort_request(COMSTACK cs, char *buf, int len)
{
    ODR odr = odr_createmem(ODR_DECODE);
    Z_APDU *apdu = 0;

    odr_setbuf(odr, buf, len, 0);
    YAZ_CHECK(z_APDU(odr, &apdu, 0, 0));
    YAZ_CHECK(apdu && apdu->which == Z_APDU_sortRequest);
    if (apdu && apdu->which == Z_APDU_sortRequest)
    {
        YAZ_CHECK(yaz_compare_z_SortKeySpecList(
                      apdu->u.sortRequest->sortSequence,
                      yaz_sort_spec(odr, "1=4 ia")));
        sort_requests++;
    }
    odr_destroy(odr);
    return 0;
}

static void check_sort_of_pending_search(void)
{
    ZOOM_connection c = ZOOM_connection_create(0);
    ZOOM_query q = ZOOM_query_create();
    ZOOM_resultset r;
    struct comstack cs;

    memset(&cs, 0, sizeof(cs));
    cs.f_put = put_sort_request;
    c->async = 1;
    ZOOM_connection_option_set(c, "setname", "1");
    YAZ_CHECK_EQ(ZOOM_query_prefix(q, "computer"), 0);
    YAZ_CHECK_EQ(ZOOM_query_sortby(q, "1=4 ia"), 0);
    r = ZOOM_connection_search(c, q);

    /* The search is pending. Reuse the query with another order. */
    YAZ_CHECK_EQ(ZOOM_query_sortby(q, "1=1003 ia"), 0);

    /* The sort request for the pending search must have its own order */
    c->cs = &cs;
    sort_requests = 0;
    YAZ_CHECK_EQ(send_Z3950_sort(c, r), zoom_pending);
    YAZ_CHECK_EQ(sort_requests, 1);
    c->cs = 0; /* the test owns this in-memory transport */
    ZOOM_resultset_destroy(r);
    ZOOM_query_destroy(q);
    ZOOM_connection_destroy(c);
}

static int put_any_request(COMSTACK cs, char *buf, int len)
{
    writes++;
    return 0;
}

static int search_fails;
static int search_status;

/* answers each request sent, as a target where every search has 2 hits */
static void check_requests(ZOOM_connection c, int expect_writes,
                           int expect_error)
{
    writes = 0;
    while (ZOOM_connection_exec_task(c))
    {
        while (c->request_sent)
        {
            /* in Z_APDU each response is numbered one above its request */
            Z_APDU *apdu = zget_APDU(c->odr_in, c->request_sent + 1);

            if (apdu->which == Z_APDU_searchResponse && search_fails)
            {
                Z_SearchResponse *res = apdu->u.searchResponse;

                *res->searchStatus = 0;
                if (search_status != -1)
                    res->resultSetStatus = odr_intdup(c->odr_in,
                                                      search_status);
                res->records = (Z_Records *)
                    odr_malloc(c->odr_in, sizeof(*res->records));
                res->records->which = Z_Records_NSD;
                res->records->u.nonSurrogateDiagnostic =
                    zget_DefaultDiagFormat(c->odr_in,
                                           YAZ_BIB1_DATABASE_UNAVAILABLE, 0);
            }
            else if (apdu->which == Z_APDU_searchResponse)
                *apdu->u.searchResponse->resultCount = 2;
            ZOOM_handle_Z3950_apdu(c, apdu);
            odr_reset(c->odr_in);
        }
    }
    YAZ_CHECK(ZOOM_connection_is_idle(c));
    YAZ_CHECK_EQ(writes, expect_writes);
    YAZ_CHECK_EQ(ZOOM_connection_error(c, 0, 0), expect_error);
}

/* When two result sets share a name on the target, the later search owns
   the set. The earlier one must neither present from it nor sort it. */
static void check_replaced_resultset(int named, const char *setname)
{
    ZOOM_connection c = ZOOM_connection_create(0);
    ZOOM_resultset a, b, d, e;
    struct comstack cs;
    int replaced = !named || setname;
    int error = replaced ? YAZ_BIB1_SPECIFIED_RESULT_SET_DOES_NOT_EXIST : 0;

    memset(&cs, 0, sizeof(cs));
    cs.f_put = put_any_request;
    c->cs = &cs;
    c->async = 1;
    c->support_named_resultsets = named;
    ZOOM_connection_option_set(c, "setname", setname);

    a = ZOOM_connection_search_pqf(c, "a");
    ZOOM_resultset_records(a, 0, 0, 1);
    b = ZOOM_connection_search_pqf(c, "b");
    check_requests(c, 3, 0);

    /* b was searched last and owns its set */
    ZOOM_resultset_records(b, 0, 0, 1);
    check_requests(c, 1, 0);

    /* already fetched: served from the cache, nothing is sent */
    ZOOM_resultset_records(a, 0, 0, 1);
    check_requests(c, 0, 0);
    YAZ_CHECK(ZOOM_resultset_record_immediate(a, 0));

    /* refused as if the target had said so: the fetch from b goes too */
    ZOOM_resultset_records(a, 0, 1, 1);
    ZOOM_resultset_records(b, 0, 1, 1);
    check_requests(c, replaced ? 0 : 2, error);

    ZOOM_resultset_sort(a, "yaz", "1=4 <");
    check_requests(c, replaced ? 0 : 1, error);
    ZOOM_resultset_sort(b, "yaz", "1=4 <");
    check_requests(c, 1, 0);

    /* b is released with a fetch queued, so that d may take its name */
    d = ZOOM_connection_search_pqf(c, "d");
    ZOOM_resultset_records(b, 0, 0, 1);
    e = ZOOM_connection_search_pqf(c, "e");
    ZOOM_resultset_release(b);
    check_requests(c, 1, YAZ_BIB1_SPECIFIED_RESULT_SET_DOES_NOT_EXIST);

    /* the search for e never went out: there is no set of e to sort */
    ZOOM_resultset_sort(e, "yaz", "1=4 <");
    check_requests(c, 0, YAZ_BIB1_SPECIFIED_RESULT_SET_DOES_NOT_EXIST);

    c->cs = 0; /* the test owns this in-memory transport */
    ZOOM_resultset_destroy(a);
    ZOOM_resultset_destroy(b);
    ZOOM_resultset_destroy(d);
    ZOOM_resultset_destroy(e);
    ZOOM_connection_destroy(c);
}

/* The search for b fails. status is its resultSetStatus, -1 if absent. If it
   made no set, the target may still have the set of a */
static void check_rejected_replacement(int status, int replaced)
{
    ZOOM_connection c = ZOOM_connection_create(0);
    ZOOM_resultset a, b, d;
    struct comstack cs;
    int error = YAZ_BIB1_SPECIFIED_RESULT_SET_DOES_NOT_EXIST;

    memset(&cs, 0, sizeof(cs));
    cs.f_put = put_any_request;
    c->cs = &cs;
    c->async = 1;
    a = ZOOM_connection_search_pqf(c, "a");
    check_requests(c, 1, 0);

    search_fails = 1;
    search_status = status;
    b = ZOOM_connection_search_pqf(c, "b");
    check_requests(c, 1, YAZ_BIB1_DATABASE_UNAVAILABLE);
    ZOOM_resultset_records(a, 0, 0, 1);
    check_requests(c, replaced ? 0 : 1, replaced ? error : 0);
    ZOOM_resultset_sort(a, "yaz", "1=4 <");
    check_requests(c, replaced ? 0 : 1, replaced ? error : 0);
    if (!replaced)
    {   /* b must not sort the set of a */
        ZOOM_resultset_sort(b, "yaz", "1=4 <");
        check_requests(c, 0, error);
    }

    /* not known what became of the set if there is no response */
    d = ZOOM_connection_search_pqf(c, "d");
    YAZ_CHECK(ZOOM_connection_exec_task(c));
    c->request_sent = 0;
    ZOOM_connection_remove_tasks(c);
    ZOOM_resultset_records(a, 0, 1, 1);
    check_requests(c, 0, error);
    ZOOM_resultset_destroy(d);
    d = ZOOM_connection_search_pqf(c, "d");
    check_requests(c, 1, YAZ_BIB1_DATABASE_UNAVAILABLE);
    ZOOM_resultset_records(a, 0, 1, 1);
    check_requests(c, 0, error);
    search_fails = 0;

    c->cs = 0; /* the test owns this in-memory transport */
    ZOOM_resultset_destroy(a);
    ZOOM_resultset_destroy(b);
    ZOOM_resultset_destroy(d);
    ZOOM_connection_destroy(c);
}

static int closes;

static int rcvconnect_ready(COMSTACK cs)
{
    return 0;
}

/* A result set whose search was never sent does not exist on the target,
   whether it is given a name or not. Sorting it must fail without sending
   anything. */
static void check_sort_without_search(const char *setname)
{
    ZOOM_connection c = ZOOM_connection_create(0);
    ZOOM_resultset r;
    struct comstack cs;

    memset(&cs, 0, sizeof(cs));
    cs.f_put = put_request;
    c->cs = &cs;
    writes = 0;
    ZOOM_connection_option_set(c, "setname", setname);
    r = ZOOM_connection_search_pqf(c, "@and x");
    YAZ_CHECK_EQ(ZOOM_connection_error(c, 0, 0), ZOOM_ERROR_INVALID_QUERY);
    ZOOM_resultset_sort(r, "yaz", "1=4 ia");
    YAZ_CHECK_EQ(ZOOM_connection_error(c, 0, 0),
                 YAZ_BIB1_SPECIFIED_RESULT_SET_DOES_NOT_EXIST);
    YAZ_CHECK_EQ(writes, 0);
    YAZ_CHECK(ZOOM_connection_is_idle(c));
    ZOOM_resultset_destroy(r);
    c->cs = 0; /* the test owns this in-memory transport */
    ZOOM_connection_destroy(c);
}

/* As above, but the search was dropped while pending: with the connection
   (with_cs = 0), or for a result set that may be searched later. */
static void check_sort_of_dropped_search(int with_cs)
{
    ZOOM_connection c = ZOOM_connection_create(0);
    ZOOM_query q = ZOOM_query_create();
    ZOOM_resultset r;
    struct comstack cs;

    memset(&cs, 0, sizeof(cs));
    cs.f_put = put_request;
    c->async = 1;
    writes = 0;
    YAZ_CHECK_EQ(ZOOM_query_prefix(q, "computer"), 0);
    YAZ_CHECK_EQ(ZOOM_query_sortby(q, "1=4 ia"), 0);
    r = ZOOM_connection_search(c, q);
    ZOOM_connection_remove_tasks(c);
    if (with_cs)
        c->cs = &cs;
    ZOOM_resultset_sort(r, "yaz", "1=1003 ia");
    ZOOM_connection_exec_task(c);
    YAZ_CHECK_EQ(ZOOM_connection_error(c, 0, 0),
                 YAZ_BIB1_SPECIFIED_RESULT_SET_DOES_NOT_EXIST);
    YAZ_CHECK_EQ(writes, 0);
    YAZ_CHECK(ZOOM_connection_is_idle(c));
    /* the order given with the query is kept */
    YAZ_CHECK(r->r_sort_spec);
    c->cs = 0; /* the test owns this in-memory transport */
    ZOOM_resultset_destroy(r);
    ZOOM_query_destroy(q);
    ZOOM_connection_destroy(c);
}

static void close_connection(COMSTACK cs)
{
    closes++;
}

/* The connection for a redirect is ready, but the request for the redirect
   can not be encoded. That must end the task and close the connection,
   rather than leave it waiting for I/O without a request. */
static void check_redirect_encoding_failure(void)
{
    ZOOM_connection c = ZOOM_connection_create(0);
    ZOOM_resultset r;
    struct comstack cs;

    c->async = 1;
    r = ZOOM_connection_search_pqf(c, "a");
    c->tasks->running = 1;
    memset(&cs, 0, sizeof(cs));
    cs.event = CS_CONNECT;
    cs.f_rcvconnect = rcvconnect_ready;
    cs.f_put = put_request;
    cs.f_close = close_connection;
    c->cs = &cs;
    c->proto = PROTO_HTTP;
    c->cookies = yaz_cookies_create();
    c->no_redirects = 1;
    c->location = xstrdup("http://example.org/a\tb");
    ZOOM_connection_set_mask(c, ZOOM_SELECT_WRITE|ZOOM_SELECT_EXCEPT);
    writes = 0;
    closes = 0;
    ZOOM_connection_fire_event_socket(c, ZOOM_SELECT_WRITE);
    YAZ_CHECK_EQ(ZOOM_connection_error(c, 0, 0), ZOOM_ERROR_ENCODE);
    YAZ_CHECK_EQ(writes, 0);
    YAZ_CHECK_EQ(closes, 1);
    YAZ_CHECK(!c->cs);
    YAZ_CHECK(ZOOM_connection_is_idle(c));
    YAZ_CHECK_EQ(c->no_redirects, 0);
    c->cs = 0; /* the test owns this in-memory transport */
    ZOOM_resultset_destroy(r);
    ZOOM_connection_destroy(c);
}

#if HAVE_SYS_SOCKET_H
/* The login in connect:user:password@proxy,target is for the CONNECT proxy.
   The proxy gets it. It is not part of the address that diagnostics and
   option host show, also not when the peer makes the connection fail. */
static void check_connect_auth(void)
{
    const char expected[] = "Proxy-Authorization: Basic YWxpY2U6c2VjcmV0\r\n";
    ZOOM_options options = ZOOM_options_create();
    ZOOM_connection c;
    struct sockaddr_in addr;
    socklen_t addr_len = sizeof(addr);
    struct timeval tv;
    char host[128], shown[128], request[512];
    const char *addinfo = 0;
    size_t len = 0;
    int proxy, fd, i, r = -1, saved_errno;

    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    proxy = socket(AF_INET, SOCK_STREAM, 0);
    if (proxy != -1)
    {
        r = bind(proxy, (struct sockaddr *) &addr, sizeof(addr));
        if (r == 0)
            r = listen(proxy, 1);
        if (r == 0)
            r = getsockname(proxy, (struct sockaddr *) &addr, &addr_len);
    }
    saved_errno = errno;
    if (r == -1 && (saved_errno == EPERM || saved_errno == EACCES))
        fprintf(stderr, "Skipping CONNECT login: listener denied\n");
    else
        YAZ_CHECK_EQ(r, 0);
    if (r != 0)
    {
        if (proxy != -1)
            close(proxy);
        ZOOM_options_destroy(options);
        return;
    }
    yaz_snprintf(host, sizeof(host),
                 "user=me,connect:alice:secret@127.0.0.1:%d,tcp:127.0.0.1:1/db",
                 (int) ntohs(addr.sin_port));
    yaz_snprintf(shown, sizeof(shown),
                 "connect:127.0.0.1:%d,tcp:127.0.0.1:1/db",
                 (int) ntohs(addr.sin_port));

    ZOOM_options_set(options, "async", "1");
    ZOOM_options_set(options, "timeout", "5");
    c = ZOOM_connection_create(options);
    ZOOM_connection_connect(c, host, 0);
    YAZ_CHECK(c->host_port && !strcmp(c->host_port, shown));
    addinfo = ZOOM_connection_option_get(c, "host");
    YAZ_CHECK(addinfo && !strcmp(addinfo, shown));

    /* until the CONNECT request is sent and the reply of the proxy awaited */
    for (i = 0; i < 10 && ZOOM_event(1, &c); i++)
        if (c->cs && c->mask && !(c->mask & ZOOM_SELECT_WRITE))
            break;
    YAZ_CHECK(c->cs && c->mask && !(c->mask & ZOOM_SELECT_WRITE));

    tv.tv_sec = 5;
    tv.tv_usec = 0;
    setsockopt(proxy, SOL_SOCKET, SO_RCVTIMEO, (char *) &tv, sizeof(tv));
    fd = accept(proxy, 0, 0);
    YAZ_CHECK(fd != -1);
    if (fd != -1)
    {
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, (char *) &tv, sizeof(tv));
        request[0] = '\0';
        while (len < sizeof(request) - 1 && !strstr(request, "\r\n\r\n")
               && (r = read(fd, request + len, sizeof(request) - 1 - len)) > 0)
        {
            len += r;
            request[len] = '\0';
        }
        YAZ_CHECK(!strncmp(request, "CONNECT 127.0.0.1:1 ", 20));
        YAZ_CHECK(strstr(request, expected));
        close(fd); /* no reply: the connect fails */
    }
    for (i = 0; i < 10 && ZOOM_event(1, &c); i++)
        ;
    YAZ_CHECK_EQ(ZOOM_connection_error(c, 0, &addinfo), ZOOM_ERROR_CONNECT);
    YAZ_CHECK(addinfo && !strcmp(addinfo, shown));
    YAZ_CHECK(c->host_port && !strcmp(c->host_port, shown));

    ZOOM_connection_destroy(c);
    ZOOM_options_destroy(options);
    close(proxy);
}
#endif

static int count_request(COMSTACK cs, char *buf, int len)
{
    writes++;
    return 0;
}

#if YAZ_HAVE_XML2
/* SRU response with 2 hits for a search that asks for 2 records. The
   remaining records must be requested only if the response had some. */
static void check_sru_continue(const char *records, zoom_ret expect_ret,
                               int expect_writes, int expect_record)
{
    ZOOM_connection c = ZOOM_connection_create(0);
    struct comstack cs;
    ZOOM_resultset r;
    Z_HTTP_Response *hres;
    WRBUF w = wrbuf_alloc();
    zoom_ret cret = zoom_complete;
    char *addinfo = 0;

    memset(&cs, 0, sizeof(cs));
    cs.f_put = count_request;
    c->cs = &cs;
    c->async = 1; /* just queue the search task */
    c->sru_mode = zoom_sru_get;
    c->host_port = xstrdup("http://example.org/db");
    c->sru_version = xstrdup("1.2");
    ZOOM_connection_option_set(c, "count", "2");
    r = ZOOM_connection_search_pqf(c, "water");
    YAZ_CHECK(r);

    wrbuf_printf(w, "<searchRetrieveResponse "
                 "xmlns=\"http://www.loc.gov/zing/srw/\">"
                 "<version>1.1</version>"
                 "<numberOfRecords>2</numberOfRecords>%s"
                 "</searchRetrieveResponse>", records);
    hres = z_get_HTTP_Response(c->odr_in, 200)->u.HTTP_Response;
    z_HTTP_header_add(c->odr_in, &hres->headers, "Content-Type", "text/xml");
    hres->content_buf = odr_strdup(c->odr_in, wrbuf_cstr(w));
    hres->content_len = wrbuf_len(w);
    wrbuf_destroy(w);

    writes = 0;
    YAZ_CHECK_EQ(ZOOM_handle_sru(c, hres, &cret, &addinfo), 0);
    YAZ_CHECK_EQ(cret, expect_ret);
    YAZ_CHECK_EQ(writes, expect_writes);
    YAZ_CHECK_EQ(ZOOM_connection_error(c, 0, 0), 0);
    YAZ_CHECK_EQ(ZOOM_resultset_size(r), 2);
    YAZ_CHECK_EQ(ZOOM_resultset_record_immediate(r, 0) != 0, expect_record);

    ZOOM_resultset_destroy(r);
    c->cs = 0; /* the test owns this in-memory transport */
    ZOOM_connection_destroy(c);
}

/* Feeds an SRU response of some version. Option sru_version must follow */
static void handle_sru_version(ZOOM_connection c, const char *version,
                               const char *expect)
{
    Z_HTTP_Response *hres =
        z_get_HTTP_Response(c->odr_in, 200)->u.HTTP_Response;
    WRBUF w = wrbuf_alloc();
    zoom_ret cret = zoom_complete;
    char *addinfo = 0;
    const char *val;

    wrbuf_printf(w, "<searchRetrieveResponse "
                 "xmlns=\"http://www.loc.gov/zing/srw/\">"
                 "<version>%s</version></searchRetrieveResponse>", version);
    z_HTTP_header_add(c->odr_in, &hres->headers, "Content-Type", "text/xml");
    hres->content_buf = odr_strdup(c->odr_in, wrbuf_cstr(w));
    hres->content_len = wrbuf_len(w);
    wrbuf_destroy(w);

    YAZ_CHECK_EQ(ZOOM_handle_sru(c, hres, &cret, &addinfo), 0);
    val = ZOOM_connection_option_get(c, "sru_version");
    YAZ_CHECK(val && !strcmp(val, expect));
}

static void check_sru_offer(ZOOM_connection c, const char *expect)
{
    ZOOM_connection_connect(c, "http://127.0.0.1:1/db", 0);
    YAZ_CHECK(c->sru_version && !strcmp(c->sru_version, expect));
}

/* A response sets the version that is reported, not the one to offer */
static void check_sru_version(void)
{
    ZOOM_options parent = ZOOM_options_create();
    ZOOM_connection c = ZOOM_connection_create(parent);

    /* no socket is opened: see check_abandoned_redirect_on_connect */
    ZOOM_connection_option_set(c, "proxy",
                              "connect:127.0.0.1:1,tcp:127.0.0.1:1");
    check_sru_offer(c, "1.2");
    handle_sru_version(c, "1.1", "1.1");
    check_sru_offer(c, "1.2");
    handle_sru_version(c, "0 is no version", "1.2");
    check_sru_offer(c, "1.2");

    handle_sru_version(c, "1.1", "1.1");
    ZOOM_options_set(parent, "sru_version", "2.0");
    check_sru_offer(c, "2.0");

    ZOOM_connection_option_set(c, "sru_version", "1.2");
    handle_sru_version(c, "1.1", "1.1");
    check_sru_offer(c, "1.2");

    handle_sru_version(c, "1.2", "1.2");
    ZOOM_connection_option_setl(c, "sru_version", "1.1x", 3);
    check_sru_offer(c, "1.1");
    handle_sru_version(c, "x", "1.1");
    check_sru_offer(c, "1.1");

    ZOOM_connection_option_set(c, "sru_version", 0);
    handle_sru_version(c, "1.1", "1.1");
    check_sru_offer(c, "2.0");

    ZOOM_connection_destroy(c);
    ZOOM_options_destroy(parent);
}
#endif

static int rcvconnect_complete(COMSTACK cs)
{
    return 0;
}

static int rcvconnect_incomplete(COMSTACK cs)
{
    return 1;
}

/* Urgent data gives an exception with select, so only wait for that when the
   transport asks for it */
static void check_connect_mask(unsigned io_pending, int expect_mask)
{
    ZOOM_connection c = ZOOM_connection_create(0);
    struct comstack cs;

    memset(&cs, 0, sizeof(cs));
    cs.event = CS_CONNECT;
    cs.io_pending = io_pending;
    cs.f_rcvconnect = rcvconnect_incomplete;
    c->cs = &cs;
    ZOOM_connection_set_mask(c, ZOOM_SELECT_WRITE);
    ZOOM_connection_fire_event_socket(c, ZOOM_SELECT_WRITE);
    YAZ_CHECK_EQ(ZOOM_connection_get_mask(c), expect_mask);
    YAZ_CHECK_EQ(ZOOM_connection_error(c, 0, 0), 0);
    c->cs = 0; /* the test owns this in-memory transport */
    ZOOM_connection_destroy(c);
}

static void check_abandoned_redirect_on_connect(void)
{
    ZOOM_connection c = ZOOM_connection_create(0);

    /* A CONNECT wrapper is not supported as the proxy option, so this
       fails in cs_create_host2 without opening a socket or calling
       ZOOM_connection_close. A stale redirect must still be discarded. */
    ZOOM_connection_option_set(c, "proxy",
                              "connect:127.0.0.1:1,tcp:127.0.0.1:1");
    c->location = xstrdup("http://example.org/moved");
    c->no_redirects = 1;
    ZOOM_connection_connect(c, "http://127.0.0.1:1/db", 0);
    YAZ_CHECK_EQ(ZOOM_connection_error(c, 0, 0), ZOOM_ERROR_CONNECT);
    YAZ_CHECK(!c->cs);
    YAZ_CHECK(ZOOM_connection_is_idle(c));
    YAZ_CHECK(!c->location);
    ZOOM_connection_destroy(c);
}

/* as when the socket is made */
static void set_session_key(ZOOM_connection c, const char *peer)
{
    wrbuf_destroy(c->session_key);
    c->session_key = ZOOM_connection_session_key(c, peer);
}

/* Connects when there is an open socket to peer (NULL: its own target).
   Returns 1 if the socket was kept, 0 if a new connect is to be made */
static int kept_peer(ZOOM_connection c, const char *host, int portnum,
                     const char *peer, int mask)
{
    struct comstack cs;
    int kept;

    memset(&cs, 0, sizeof(cs));
    cs.f_close = close_connection;
    c->cs = &cs;
    ZOOM_connection_remove_tasks(c);
    if (peer)
        set_session_key(c, peer);
    ZOOM_connection_set_mask(c, mask);
    closes = 0;
    ZOOM_connection_connect(c, host, portnum);
    kept = c->cs != 0;
    YAZ_CHECK_EQ(ZOOM_connection_error(c, 0, 0), 0);
    YAZ_CHECK_EQ(closes, !kept);
    YAZ_CHECK_EQ(ZOOM_connection_is_idle(c), kept);
    c->cs = 0; /* the test owns this in-memory transport */
    set_session_key(c, c->host_port);
    return kept;
}

static int kept(ZOOM_connection c, const char *host, int portnum)
{
    return kept_peer(c, host, portnum, 0, 0);
}

/* connect when there is a session already */
static void check_connect_again(void)
{
    static const char *names[] = {
        "proxy", "tproxy", "cookie", "clientIP", "group", "user", "pass",
        "password", "check_cert", "cert_fname", "cafile", "charset", "lang",
        "maximumRecordSize", "preferredMessageSize", "implementationId",
        "implementationName", "implementationVersion", "otherInfo0", 0
    };
    ZOOM_connection c = ZOOM_connection_create(0);

    ZOOM_connection_option_set(c, "async", "1"); /* nothing gets opened */
    ZOOM_connection_connect(c, "a", 210);
    set_session_key(c, c->host_port);
    YAZ_CHECK(kept(c, "a", 210));
    YAZ_CHECK(kept(c, "a:210", 0));
    YAZ_CHECK(kept(c, 0, 0));
    YAZ_CHECK(kept(c, ZOOM_connection_option_get(c, "host"), 0));
    YAZ_CHECK(!kept(c, "a", 211));
    YAZ_CHECK(!kept(c, "b/db", 0));
    YAZ_CHECK(!strcmp(c->host_port, "b/db"));

    for (int i = 0; names[i]; i++)
    {
        ZOOM_connection_option_set(c, names[i], "1");
        YAZ_CHECK(!kept(c, 0, 0));
        YAZ_CHECK(kept(c, "b/db", 0));
        ZOOM_connection_option_set(c, names[i], 0);
        YAZ_CHECK(!kept(c, "b/db", 0));
    }
    /* empty is the same as not set */
    ZOOM_connection_option_set(c, "user", "");
    ZOOM_connection_option_set(c, "cafile", "");
    YAZ_CHECK(kept(c, 0, 0));
    ZOOM_connection_option_set(c, "authenticationMode", "url");
    YAZ_CHECK(!kept(c, 0, 0));

    /* waiting for a response, or redirected */
    YAZ_CHECK(!kept_peer(c, 0, 0, 0, ZOOM_SELECT_READ));
    YAZ_CHECK(!kept_peer(c, 0, 0, "http://moved/db", 0));

    /* options in the host string */
    YAZ_CHECK(!kept(c, "user=u1,proxy=p1,tcp:a", 0));
    YAZ_CHECK(!strcmp(c->host_port, "tcp:a"));
    YAZ_CHECK(!strcmp(c->user, "u1") && !strcmp(c->proxy, "p1"));
    YAZ_CHECK(kept(c, "user=u1,proxy=p1,tcp:a", 0));
    ZOOM_connection_option_set(c, "user", "u2");
    YAZ_CHECK(!kept(c, 0, 0));
    YAZ_CHECK(!strcmp(c->user, "u2"));
    YAZ_CHECK(!kept(c, "user=,proxy=,tcp:a", 0));
    YAZ_CHECK(!c->user && !c->proxy);
    /* these are set for a session that is kept as well */
    ZOOM_connection_option_set(c, "extraArgs", "x-key=bob");
    YAZ_CHECK(kept(c, "extraArgs=x-key=alice,tcp:a", 0));
    YAZ_CHECK(!strcmp(ZOOM_connection_option_get(c, "extraArgs"),
                      "x-key=alice"));

    /* login for a CONNECT proxy */
    YAZ_CHECK(!kept(c, "connect:u:1@p,tcp:a", 0));
    YAZ_CHECK(kept(c, "connect:u:1@p,tcp:a", 0));
    YAZ_CHECK(!kept(c, "connect:u:2@p,tcp:a", 0));
    YAZ_CHECK(kept(c, 0, 0));
    YAZ_CHECK(!kept(c, "connect:p,tcp:a", 0));
    YAZ_CHECK(!c->connect_auth);

    /* option sru */
    YAZ_CHECK(!kept(c, "sru=get,http:a/db", 0));
    YAZ_CHECK(!strcmp(c->host_port, "http:a/db"));
    YAZ_CHECK_EQ(c->sru_mode, zoom_sru_get);
    YAZ_CHECK(kept(c, "sru=get,http:a/db", 0));
    YAZ_CHECK(!kept(c, "a:80", 0));
    YAZ_CHECK(!strcmp(c->host_port, "http://a:80"));
    YAZ_CHECK(!kept(c, "a?k=1,2", 0));
    YAZ_CHECK(!strcmp(c->host_port, "http://a?k=1,2"));
    YAZ_CHECK(!kept(c, "HTTP:a/db", 0));
    YAZ_CHECK(!strcmp(c->host_port, "HTTP:a/db"));
    YAZ_CHECK(!kept(c, "UNIX:/tmp/a", 0));
    YAZ_CHECK(!strcmp(c->host_port, "UNIX:/tmp/a"));
    YAZ_CHECK(!kept(c, "CONNECT:u:p@a:1,http://b:80/db", 0));
    YAZ_CHECK(!strcmp(c->host_port, "CONNECT:a:1,http://b:80/db"));
    YAZ_CHECK(c->connect_auth && !strcmp(c->connect_auth, "u:p"));
    YAZ_CHECK(!kept(c, "sru=,tcp:a", 0));
    YAZ_CHECK(!strcmp(c->host_port, "tcp:a"));
    ZOOM_connection_destroy(c);
}

/* Result sets are for a session with Z39.50. With SRU, they can be used
   until the target or login is changed */
static void check_old_resultset(int sru, const char *new_user, int close,
                                int expect_live_set)
{
    ZOOM_connection c = ZOOM_connection_create(0);
    ZOOM_resultset r, r0;
    struct comstack cs;

    memset(&cs, 0, sizeof(cs));
    cs.f_put = count_request;
    cs.f_close = close_connection;
    ZOOM_connection_option_set(c, "async", "1");
    ZOOM_connection_option_set(c, "user", "u1");
    ZOOM_connection_connect(c, sru ? "http://a/db" : "a", 0);
    ZOOM_connection_remove_tasks(c);
    c->cs = &cs;
    c->proto = sru ? PROTO_HTTP : PROTO_Z3950;
    set_session_key(c, c->host_port);
    r = ZOOM_connection_search_pqf(c, "water");
    r0 = ZOOM_connection_search_pqf(c, "fire"); /* not sent */
    ZOOM_connection_remove_tasks(c);
    r->setname = odr_strdup(r->odr, "default");
    r->live_set = 2;
    r->size = 2;
    ZOOM_record_cache_add(r, zget_surrogateDiagRec(r->record_odr, "Default",
                                                   1, 0), 0, 0, 0, 0, 0);
    if (close)
    {
        ZOOM_connection_close(c);
        c->cs = &cs;
        set_session_key(c, c->host_port);
    }
    ZOOM_connection_option_set(c, "user", new_user);
    ZOOM_connection_connect(c, 0, 0);
    YAZ_CHECK_EQ(r->live_set, expect_live_set);
    YAZ_CHECK_EQ(r0->live_set, 0);
    YAZ_CHECK_EQ(ZOOM_resultset_size(r), 2);
    YAZ_CHECK(ZOOM_resultset_record_immediate(r, 0));

    ZOOM_connection_remove_tasks(c);
    c->cs = &cs;
    c->proto = sru ? PROTO_HTTP : PROTO_Z3950;
    writes = 0;
    ZOOM_resultset_records(r, 0, 0, 2);
    ZOOM_connection_exec_task(c);
    YAZ_CHECK_EQ(writes, expect_live_set == 2);
    YAZ_CHECK_EQ(ZOOM_connection_error(c, 0, 0), expect_live_set == 2 ? 0 :
                 YAZ_BIB1_SPECIFIED_RESULT_SET_DOES_NOT_EXIST);

    c->cs = 0; /* the test owns this in-memory transport */
    ZOOM_resultset_destroy(r);
    ZOOM_resultset_destroy(r0);
    ZOOM_connection_destroy(c);
}

/* A socket is no session if Init is rejected */
static void check_rejected_init(int result)
{
    ZOOM_connection c = ZOOM_connection_create(0);
    struct comstack cs;
    Z_APDU *apdu;

    memset(&cs, 0, sizeof(cs));
    cs.f_close = close_connection;
    ZOOM_connection_option_set(c, "async", "1");
    ZOOM_connection_connect(c, "a", 0);
    c->cs = &cs;
    set_session_key(c, c->host_port);
    c->request_sent = Z_APDU_initRequest;
    apdu = zget_APDU(c->odr_in, Z_APDU_initResponse);
    *apdu->u.initResponse->result = result;
    ZOOM_handle_Z3950_apdu(c, apdu);
    YAZ_CHECK_EQ(ZOOM_connection_error(c, 0, 0),
                 result ? 0 : ZOOM_ERROR_INIT);
    ZOOM_connection_connect(c, 0, 0);
    YAZ_CHECK_EQ(c->cs != 0, result);
    c->cs = 0; /* the test owns this in-memory transport */
    ZOOM_connection_destroy(c);
}

/* connect removes the search that waits for a response. That response must
   not be taken for that of the next search */
static void check_connect_with_pending_request(void)
{
    ZOOM_connection c = ZOOM_connection_create(0);
    ZOOM_resultset r;
    struct comstack cs;

    memset(&cs, 0, sizeof(cs));
    cs.f_put = count_request;
    cs.f_close = close_connection;
    ZOOM_connection_option_set(c, "async", "1");
    ZOOM_connection_connect(c, "a", 0);
    ZOOM_connection_remove_tasks(c);
    c->cs = &cs;
    set_session_key(c, c->host_port);
    writes = 0;
    closes = 0;

    /* not sent yet, so the session is kept */
    r = ZOOM_connection_search_pqf(c, "water");
    ZOOM_connection_connect(c, "a", 0);
    YAZ_CHECK_EQ(closes, 0);
    YAZ_CHECK(ZOOM_connection_is_idle(c));
    ZOOM_resultset_destroy(r);

    r = ZOOM_connection_search_pqf(c, "water");
    YAZ_CHECK_EQ(ZOOM_connection_exec_task(c), 1);
    YAZ_CHECK_EQ(writes, 1);
    ZOOM_connection_connect(c, "a", 0);
    YAZ_CHECK_EQ(closes, 1);
    YAZ_CHECK(!c->cs);
    YAZ_CHECK(c->tasks && c->tasks->which == ZOOM_TASK_CONNECT);
    ZOOM_resultset_destroy(r);

    c->cs = 0; /* the test owns this in-memory transport */
    ZOOM_connection_destroy(c);
}

/* A query that can not be parsed gives an error while a search waits for
   its response */
static void check_error_with_pending_request(void)
{
    ZOOM_connection c = ZOOM_connection_create(0);
    ZOOM_query q = ZOOM_query_create();
    ZOOM_resultset r1, r2;
    Z_APDU *apdu;
    struct comstack cs;

    memset(&cs, 0, sizeof(cs));
    cs.f_put = count_request;
    c->cs = &cs;
    c->async = 1;
    writes = 0;

    r1 = ZOOM_connection_search_pqf(c, "water");
    YAZ_CHECK_EQ(ZOOM_connection_exec_task(c), 1);
    YAZ_CHECK_EQ(ZOOM_query_cql2rpn(q, "(((", c), -1);
    YAZ_CHECK_EQ(ZOOM_connection_error(c, 0, 0), ZOOM_ERROR_CQL_PARSE);
    while (ZOOM_connection_process(c))
        ;
    YAZ_CHECK(!ZOOM_connection_is_idle(c));

    r2 = ZOOM_connection_search_pqf(c, "fire");
    while (ZOOM_connection_process(c))
        ;
    YAZ_CHECK_EQ(writes, 1); /* the second one waits */
    apdu = zget_APDU(c->odr_in, Z_APDU_searchResponse);
    *apdu->u.searchResponse->resultCount = 111;
    ZOOM_handle_Z3950_apdu(c, apdu);
    YAZ_CHECK_EQ(ZOOM_resultset_size(r1), 111);
    YAZ_CHECK_EQ(ZOOM_resultset_size(r2), 0);

    /* an error removes the tasks if nothing is awaited */
    YAZ_CHECK_EQ(ZOOM_query_cql2rpn(q, "(((", c), -1);
    while (ZOOM_connection_process(c))
        ;
    YAZ_CHECK(ZOOM_connection_is_idle(c));
    YAZ_CHECK_EQ(writes, 1);

    ZOOM_resultset_destroy(r1);
    ZOOM_resultset_destroy(r2);
    ZOOM_query_destroy(q);
    c->cs = 0; /* the test owns this in-memory transport */
    ZOOM_connection_destroy(c);
}

static void check_no_task(void)
{
    ZOOM_connection c = ZOOM_connection_create(0);
    struct comstack cs;

    /* A lost connection is only re-established for a queued task. */
    c->reconnect_ok = 1;
    YAZ_CHECK(ZOOM_connection_is_idle(c));
    YAZ_CHECK_EQ(ZOOM_test_reconnect(c), 0);

    /* An HTTP connect that completes with nothing queued leaves the
       connection idle. */
    memset(&cs, 0, sizeof(cs));
    cs.event = CS_CONNECT;
    cs.f_rcvconnect = rcvconnect_complete;
    c->cs = &cs;
    c->proto = PROTO_HTTP;
    ZOOM_connection_set_mask(c, ZOOM_SELECT_WRITE);
    ZOOM_connection_fire_event_socket(c, ZOOM_SELECT_WRITE);
    YAZ_CHECK_EQ(ZOOM_connection_get_mask(c), 0);
    c->cs = 0; /* the test owns this in-memory transport */

    /* A redirect that was not followed does not survive a close. */
    c->location = xstrdup("http://example.org/moved");
    ZOOM_connection_close(c);
    YAZ_CHECK(!c->location);
    ZOOM_connection_destroy(c);
}

#if YAZ_HAVE_XML2
static int get_response(COMSTACK cs, char **buf, int *bufsize)
{
    const char response[] =
        "HTTP/1.1 500 Internal Server Error\r\n"
        "Content-Length: 4\r\n"
        "\r\n"
        "body";
    int len = sizeof(response) - 1;
    if (*bufsize < len)
    {
        *buf = (char *) xrealloc(*buf, len);
        *bufsize = len;
    }
    memcpy(*buf, response, len);
    return len;
}

static void close_transport(COMSTACK cs)
{
}

/* Messages are only passed through the APDU log; none may stay in it. */
static void check_apdu_log(void)
{
    ZOOM_connection c = ZOOM_connection_create(0);
    struct comstack cs;
    Z_GDU *gdu;
    const char *apdu;
    int len = -1;
    memset(&cs, 0, sizeof(cs));
    cs.f_put = put_request;
    cs.f_get = get_response;
    cs.f_close = close_transport;
    cs.event = CS_DATA;
    c->cs = &cs;
    c->proto = PROTO_HTTP;
    writes = 0;
    ZOOM_connection_option_set(c, "saveAPDU", "1");
    YAZ_CHECK(c->odr_save);

    gdu = z_get_HTTP_Request_uri(c->odr_out, "http://example.org/valid", 0, 0);
    YAZ_CHECK_EQ(ZOOM_send_GDU(c, gdu), zoom_pending);
    YAZ_CHECK_EQ(writes, 1);
    odr_getbuf(c->odr_save, &len, 0);
    YAZ_CHECK_EQ(len, 0);

    len = -1;
    ZOOM_connection_fire_event_socket(c, ZOOM_SELECT_READ);
    YAZ_CHECK_EQ(ZOOM_connection_error(c, 0, 0), 500);
    odr_getbuf(c->odr_save, &len, 0);
    YAZ_CHECK_EQ(len, 0);

    apdu = ZOOM_connection_option_get(c, "APDU");
    YAZ_CHECK(strstr(apdu, "-- HTTP request:\nPOST /valid HTTP/1.1\r\n"));
    YAZ_CHECK(strstr(apdu, "-- HTTP response:\nHTTP/1.1 500 "));
    c->cs = 0; /* the test owns this in-memory transport */
    ZOOM_connection_destroy(c);
}
#endif

static char *z3950_wire_buf;
static int z3950_wire_len;

static int put_any_z3950(COMSTACK cs, char *buf, int len)
{
    (void) cs;
    (void) buf;
    (void) len;
    writes++;
    return 0;
}

static int get_z3950_wire(COMSTACK cs, char **buf, int *size)
{
    (void) cs;
    if (*size < z3950_wire_len)
    {
        *buf = (char *) xrealloc(*buf, z3950_wire_len);
        *size = z3950_wire_len;
    }
    memcpy(*buf, z3950_wire_buf, z3950_wire_len);
    return z3950_wire_len;
}

static void encode_z3950_response(ODR odr, int which)
{
    Z_GDU gdu;
    Z_GDU *gdup = &gdu;
    Z_APDU *apdu = zget_APDU(odr, which);

    if (which == Z_APDU_initResponse)
        *apdu->u.initResponse->result = 1;
    else if (which == Z_APDU_scanResponse)
        *apdu->u.scanResponse->scanStatus = Z_Scan_success;
    else if (which == Z_APDU_extendedServicesResponse)
        *apdu->u.extendedServicesResponse->operationStatus =
            Z_ExtendedServicesResponse_done;

    gdu.which = Z_GDU_Z3950;
    gdu.u.z3950 = apdu;
    YAZ_CHECK(z_GDU(odr, &gdup, 0, 0));
    z3950_wire_buf = odr_getbuf(odr, &z3950_wire_len, 0);
}

/* Unexpected Init, Scan or Extended Services responses must be rejected
   with ZOOM_ERROR_DECODE instead of dispatching against an unrelated task. */
static void check_z3950_unexpected_response(int request_sent, int response_which)
{
    ZOOM_connection c = ZOOM_connection_create(0);
    ZOOM_query q = ZOOM_query_create();
    ZOOM_resultset r;
    struct comstack cs;
    ODR odr = odr_createmem(ODR_ENCODE);

    memset(&cs, 0, sizeof(cs));
    cs.f_get = get_z3950_wire;
    cs.f_close = close_comstack;
    cs.event = CS_DATA;
    c->cs = &cs;
    c->proto = PROTO_Z3950;
    c->async = 1;
    closes = 0;

    ZOOM_connection_option_set(c, "count", "10");
    YAZ_CHECK_EQ(ZOOM_query_prefix(q, "computer"), 0);
    r = ZOOM_connection_search(c, q);
    YAZ_CHECK(r);
    c->request_sent = request_sent;

    encode_z3950_response(odr, response_which);
    ZOOM_connection_set_mask(c, ZOOM_SELECT_READ);
    ZOOM_connection_fire_event_socket(c, ZOOM_SELECT_READ);

    YAZ_CHECK_EQ(ZOOM_connection_error(c, 0, 0), ZOOM_ERROR_DECODE);
    YAZ_CHECK(!c->cs);
    YAZ_CHECK_EQ(closes, 1);

    c->cs = 0; /* the test owns this in-memory transport */
    ZOOM_resultset_destroy(r);
    ZOOM_query_destroy(q);
    ZOOM_connection_destroy(c);
    odr_destroy(odr);
}

/* A matching Extended Services response still completes a sent package. */
static void check_z3950_package_response(void)
{
    ZOOM_connection c = ZOOM_connection_create(0);
    ZOOM_package pkg;
    struct comstack cs;
    ODR odr = odr_createmem(ODR_ENCODE);
    const char *status;

    memset(&cs, 0, sizeof(cs));
    cs.f_put = put_any_z3950;
    cs.f_get = get_z3950_wire;
    cs.f_close = close_comstack;
    cs.event = CS_DATA;
    c->cs = &cs;
    c->proto = PROTO_Z3950;
    c->async = 1;
    writes = 0;
    closes = 0;

    pkg = ZOOM_connection_package(c, 0);
    ZOOM_package_option_set(pkg, "databaseName", "Default");
    ZOOM_package_send(pkg, "create");
    ZOOM_connection_exec_task(c);
    YAZ_CHECK_EQ(writes, 1);
    YAZ_CHECK_EQ(c->request_sent, Z_APDU_extendedServicesRequest);

    encode_z3950_response(odr, Z_APDU_extendedServicesResponse);
    ZOOM_connection_fire_event_socket(c, ZOOM_SELECT_READ);
    YAZ_CHECK_EQ(ZOOM_connection_error(c, 0, 0), 0);
    status = ZOOM_package_option_get(pkg, "operationStatus");
    YAZ_CHECK(status && !strcmp(status, "done"));
    YAZ_CHECK(ZOOM_connection_is_idle(c));
    YAZ_CHECK_EQ(closes, 0);

    c->cs = 0; /* the test owns this in-memory transport */
    ZOOM_package_destroy(pkg);
    ZOOM_connection_destroy(c);
    odr_destroy(odr);
}

#if YAZ_HAVE_XML2
static const char *expect_query;
static const char *expect_sort;

static int put_sru_request(COMSTACK cs, char *buf, int len)
{
    WRBUF w = wrbuf_alloc();

    wrbuf_write(w, buf, len);
    YAZ_CHECK(strstr(wrbuf_cstr(w), expect_query));
    YAZ_CHECK(!expect_sort || strstr(wrbuf_cstr(w), expect_sort));
    wrbuf_destroy(w);
    writes++;
    return 0;
}

/* The application reuses its query object while the request is still queued.
   A result set or scan set must still send the query it was created with. */
static void check_sru_query_reuse(int scan, const char *strategy,
                                  const char *query, const char *sort)
{
    ZOOM_connection c = ZOOM_connection_create(0);
    ZOOM_query q = ZOOM_query_create();
    ZOOM_resultset r = 0;
    ZOOM_scanset s = 0;
    struct comstack cs;

    memset(&cs, 0, sizeof(cs));
    cs.f_put = put_sru_request;
    c->cs = &cs;
    c->async = 1; /* just queue the task */
    c->sru_mode = zoom_sru_get;
    c->host_port = xstrdup("http://example.org/db");
    c->sru_version = xstrdup("1.2");

    YAZ_CHECK_EQ(ZOOM_query_cql(q, "public"), 0);
    if (strategy)
        YAZ_CHECK_EQ(ZOOM_query_sortby2(q, strategy, "title <"), 0);
    if (scan)
        s = ZOOM_connection_scan1(c, q);
    else
        r = ZOOM_connection_search(c, q);
    YAZ_CHECK_EQ(ZOOM_query_cql(q, "staff"), 0);
    if (strategy)
        YAZ_CHECK_EQ(ZOOM_query_sortby2(q, strategy, "author <"), 0);

    expect_query = query;
    expect_sort = sort;
    writes = 0;
    if (scan)
    {
        YAZ_CHECK_EQ(ZOOM_connection_srw_send_scan(c), zoom_pending);
    }
    else
    {
        YAZ_CHECK_EQ(ZOOM_connection_srw_send_search(c), zoom_pending);
    }
    YAZ_CHECK_EQ(writes, 1);

    ZOOM_resultset_destroy(r);
    ZOOM_scanset_destroy(s);
    ZOOM_query_destroy(q);
    c->cs = 0; /* the test owns this in-memory transport */
    ZOOM_connection_destroy(c);
}
#endif

int main(int argc, char **argv)
{
    YAZ_CHECK_INIT(argc, argv);
    YAZ_CHECK_LOG();
    check_encoding_failure(0);
    check_encoding_failure(1);
    check_http_response_on_z3950();
    check_sort_of_pending_search();
    check_replaced_resultset(0, 0);
    check_replaced_resultset(1, 0);
    check_replaced_resultset(1, "x");
    check_rejected_replacement(Z_SearchResponse_none, 0);
    check_rejected_replacement(-1, 0);
    check_rejected_replacement(Z_SearchResponse_subset, 1);
    check_redirect_encoding_failure();
#if HAVE_SYS_SOCKET_H
    check_connect_auth();
#endif
#if YAZ_HAVE_XML2
#define SRU_RECORD "<record><recordSchema>dc</recordSchema>" \
        "<recordPacking>xml</recordPacking>" \
        "<recordData><dc/></recordData></record>"
    /* no records: must not send the same request again */
    check_sru_continue("", zoom_complete, 0, 0);
    check_sru_continue("<records/>", zoom_complete, 0, 0);
    /* one of two records: ask for the other */
    check_sru_continue("<records>" SRU_RECORD "</records>", zoom_pending,
                       1, 1);
    /* all records */
    check_sru_continue("<records>" SRU_RECORD SRU_RECORD "</records>",
                       zoom_complete, 0, 1);
    check_sru_version();
    check_apdu_log();
#endif
    check_sort_without_search(0);
    check_sort_without_search("myset");
    check_sort_of_dropped_search(0);
    check_sort_of_dropped_search(1);
    check_connect_mask(CS_WANT_READ, ZOOM_SELECT_READ);
    check_connect_mask(CS_WANT_WRITE, ZOOM_SELECT_WRITE);
    check_connect_mask(CS_WANT_WRITE|CS_WANT_EXCEPT,
                       ZOOM_SELECT_WRITE|ZOOM_SELECT_EXCEPT);
    check_connect_again();
    check_old_resultset(0, "u1", 0, 2);
    check_old_resultset(0, "u1", 1, 3);
    check_old_resultset(0, "u2", 0, 3);
#if YAZ_HAVE_XML2
    check_old_resultset(1, "u1", 0, 2);
    check_old_resultset(1, "u1", 1, 2);
    check_old_resultset(1, "u2", 0, 3);
    check_old_resultset(1, "u2", 1, 3);
#endif
    check_rejected_init(0);
    check_rejected_init(1);
    check_connect_with_pending_request();
    check_error_with_pending_request();
    check_no_task();
    check_abandoned_redirect_on_connect();
    check_z3950_unexpected_response(Z_APDU_searchRequest,
                                    Z_APDU_extendedServicesResponse);
    check_z3950_unexpected_response(Z_APDU_searchRequest,
                                    Z_APDU_initResponse);
    check_z3950_unexpected_response(Z_APDU_searchRequest,
                                    Z_APDU_scanResponse);
    check_z3950_unexpected_response(0, Z_APDU_extendedServicesResponse);
    check_z3950_unexpected_response(0, Z_APDU_initResponse);
    check_z3950_unexpected_response(0, Z_APDU_scanResponse);
    check_z3950_package_response();
#if YAZ_HAVE_XML2
    check_sru_query_reuse(0, 0, "query=public", 0);
    check_sru_query_reuse(0, "cql", "query=public%20SORTBY%20title", 0);
    check_sru_query_reuse(0, "sru11", "query=public", "sortKeys=title");
    check_sru_query_reuse(1, 0, "scanClause=public", 0);
#endif
    YAZ_CHECK_TERM;
}
