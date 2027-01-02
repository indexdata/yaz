/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <yaz/log.h>
#include <yaz/matchstr.h>
#include <yaz/test.h>
#include <yaz/url.h>
#include <yaz/comstack.h>
#include <yaz/poll.h>
#include <yaz/wrbuf.h>
#include <yaz/snprintf.h>

/* Compile url.c with its transport constructor renamed. Exercise the actual
   fetch and redirect loop without sockets or library symbol interposition. */
static int connections;
static int connect_calls;
static int get_calls;
static int response_code;
static const char *redirect_location;
static const char *set_cookie;
static int chain;
static const char *chain_location = "/stage";
static int failure_mode;
static char destinations[3][512];
static char *requests[3];
static unsigned io_pending;
static int polled_mask;

static int connect_stub(COMSTACK cs, void *address)
{
    connect_calls++;
    if (failure_mode == 6)
    {
        cs->io_pending = io_pending;
        return 1;
    }
    return failure_mode == 3 ? -1 : 0;
}

static int put_stub(COMSTACK cs, char *buf, int size)
{
    requests[connections - 1] = xmalloc(size + 1);
    memcpy(requests[connections - 1], buf, size);
    requests[connections - 1][size] = 0;
    return 0;
}

static int get_stub(COMSTACK cs, char **buf, int *size)
{
    get_calls++;
    if (failure_mode == 4 || (failure_mode == 5 && get_calls > 1))
        return 0;
    WRBUF response = wrbuf_alloc();
    if (failure_mode == 5)
        wrbuf_puts(response, "GET / HTTP/1.1\r\n");
    else if (connections == 1 || (chain && connections == 2))
    {
        wrbuf_printf(response, "HTTP/1.1 %d Redirect\r\nLocation: %s\r\n",
                      response_code,
                      chain && connections == 1 ?
                      chain_location : redirect_location);
        if (set_cookie && connections == 1)
            wrbuf_printf(response, "Set-Cookie: %s\r\n", set_cookie);
    }
    else
        wrbuf_puts(response, "HTTP/1.1 200 OK\r\n");
    wrbuf_puts(response, "Content-Length: 0\r\n\r\n");
    *size = wrbuf_len(response);
    *buf = xstrdup(wrbuf_cstr(response));
    wrbuf_destroy(response);
    return *size;
}

static void close_stub(COMSTACK cs)
{
    xfree(cs);
}

COMSTACK test_url_create_host2(const char *uri, int flags, void **address,
                               const char *proxy, int *proxy_mode)
{
    COMSTACK cs;
    YAZ_CHECK(connections < 3);
    if (connections >= 3)
        return 0;
    yaz_snprintf(destinations[connections], sizeof(destinations[0]), "%s", uri);
    connections++;
    if (failure_mode == 1)
        return 0;
    cs = xmalloc(sizeof(*cs));
    memset(cs, 0, sizeof(*cs));
    cs->protocol = PROTO_HTTP;
    cs->f_connect = connect_stub;
    cs->f_put = put_stub;
    cs->f_get = get_stub;
    cs->f_close = close_stub;
    *address = 0;
    *proxy_mode = proxy && yaz_strncasecmp(uri, "https:", 6)
        && yaz_strncasecmp(uri, "connect:", 8);
    return cs;
}

int test_url_poll(struct yaz_poll_fd *fds, int num_fds, int sec, int nsec)
{
    polled_mask = fds->input_mask;
    fds->output_mask = yaz_poll_timeout;
    return 0;
}

static void check_redirect(const char *uri, const char *location,
                            const char *cookie, const char *header,
                            int certificate, int chained, int allowed,
                            const char *expected_target,
                            const char *expected_header)
{
    yaz_url_t url = yaz_url_create();
    ODR odr = odr_createmem(ODR_ENCODE);
    Z_HTTP_Header *headers = 0;

    connections = 0;
    redirect_location = location;
    set_cookie = cookie;
    chain = chained;
    if (header)
        z_HTTP_header_add(odr, &headers, header, "secret");
    if (certificate)
        yaz_url_set_cert_fname(url, "client.pem");
    Z_HTTP_Response *res = yaz_url_exec(url, uri, "GET", headers, 0, 0);
    if (allowed)
    {
        YAZ_CHECK(res);
        if (res)
            YAZ_CHECK_EQ(res->code, 200);
        YAZ_CHECK_EQ(connections, chained ? 3 : 2);
        YAZ_CHECK(!strcmp(destinations[connections - 1], expected_target));
        if (expected_header)
            YAZ_CHECK(requests[connections - 1]
                      && strstr(requests[connections - 1], expected_header));
        YAZ_CHECK(!*yaz_url_get_error(url));
    }
    else
    {
        YAZ_CHECK(!res);
        YAZ_CHECK_EQ(connections, chained ? 2 : 1);
        YAZ_CHECK(strstr(yaz_url_get_error(url), expected_target));
    }
    for (int i = 0; i < connections; i++)
    {
        xfree(requests[i]);
        requests[i] = 0;
    }
    yaz_url_destroy(url);
    odr_destroy(odr);
}

static void tst_redirects(void)
{
    static const char *cross_origin[] = {
        "http://other.example/next", "http://example.org:81/next",
        "https://example.org/next"
    };
    static const char *invalid[] = {
        "connect:evil:8080,http://example.org/next", "unix:/tmp/socket",
        "tcp:example.org:80", "http://user:pass@example.org/next"
    };
    size_t i;
    for (i = 0; i < sizeof(cross_origin) / sizeof(*cross_origin); i++)
    {
        const char *target = cross_origin[i];
        check_redirect("http://example.org/sru", target, "session=secret", 0,
                       0, 0, 0, "Cross-origin authenticated redirect refused", 0);
        check_redirect("http://example.org/sru", target, "session=", 0,
                       0, 0, 0, "Cross-origin authenticated redirect refused", 0);
        check_redirect("http://example.org/sru", target, "session=secret", 0,
                       0, 1, 0, "Cross-origin authenticated redirect refused", 0);
        check_redirect("http://user:pass@example.org/sru", target, 0, 0,
                       0, 0, 0, "Cross-origin authenticated redirect refused", 0);
        check_redirect("http://example.org/sru", target, 0, "aUtHoRiZaTiOn",
                       0, 0, 0, "Cross-origin authenticated redirect refused", 0);
        check_redirect("http://example.org/sru", target, 0, "pRoXy-AuThOrIzAtIoN",
                       0, 0, 0, "Cross-origin authenticated redirect refused", 0);
        check_redirect("http://example.org/sru", target, 0, "cOoKiE",
                       0, 0, 0, "Cross-origin authenticated redirect refused", 0);
        check_redirect("http://example.org/sru", target, 0, 0,
                       1, 0, 0, "Cross-origin authenticated redirect refused", 0);
        check_redirect("http://example.org/sru", target, 0, 0,
                       0, 0, 1, target, 0);
    }
    for (i = 0; i < sizeof(invalid) / sizeof(*invalid); i++)
        check_redirect("http://example.org/sru", invalid[i], 0, 0,
                       0, 0, 0, "Invalid HTTP redirect target", 0);
    check_redirect("http://example.org/sru", "/next", "session=secret", 0,
                   0, 0, 1, "http://example.org/next", "Cookie: session=secret\r\n");
    check_redirect("http://user:pass@example.org/sru", "/next", 0, 0,
                   0, 1, 1, "http://example.org/next", "Authorization: Basic dXNlcjpwYXNz\r\n");
    /* an @ after ? belongs to the query, not to a login */
    check_redirect("http://example.org:80?@other.example/sru", "/next", 0, 0,
                   0, 0, 1, "http://example.org:80/next", "Host: example.org:80\r\n");
    check_redirect("http://example.org/sru", "http://example.org:80?@other.example/",
                   "session=secret", 0, 0, 0, 1, "http://example.org:80?@other.example/",
                   "Host: example.org:80\r\n");
    check_redirect("http://example.org/sru", "HTTP://EXAMPLE.ORG/Next", 0, "Authorization",
                   0, 0, 1, "http://EXAMPLE.ORG/Next", "Authorization: secret\r\n");
    check_redirect("http://example.org/sru", "/next", 0, "Proxy-Authorization",
                   0, 0, 1, "http://example.org/next", "Proxy-Authorization: secret\r\n");
    check_redirect("http://example.org/sru", "/next", 0, "Cookie",
                   0, 0, 1, "http://example.org/next", "Cookie: secret\r\n");
    check_redirect("https://example.org/sru", "http://example.org/next", "session=secret; Secure", 0,
                   0, 0, 0, "Cross-origin authenticated redirect refused", 0);
    check_redirect("connect:proxy:8080,https://example.org:443/sru", "HTTPS://example.org/Next", 0, 0,
                   0, 0, 1, "connect:proxy:8080,https://example.org:443/Next", 0);
    check_redirect("connect:user:pass@proxy:8080,http://example.org:80/sru", "/next", 0, 0,
                   0, 0, 1, "connect:user:pass@proxy:8080,http://example.org:80/next", 0);
    check_redirect("CONNECT:user:pass@proxy:8080,http://example.org:80/sru", "/next", 0, 0,
                   0, 0, 1, "CONNECT:user:pass@proxy:8080,http://example.org:80/next", 0);
}

static void check_proxy_login(const char *uri, const char *location,
                              int first_hop, int second_hop)
{
    yaz_url_t url = yaz_url_create();
    ODR odr = odr_createmem(ODR_ENCODE);
    Z_HTTP_Header *headers = 0;

    connections = chain = 0;
    redirect_location = location;
    set_cookie = 0;
    yaz_url_set_proxy(url, "proxy:8080");
    z_HTTP_header_add(odr, &headers, "pRoXy-AuThOrIzAtIoN", "secret");
    YAZ_CHECK(yaz_url_exec(url, uri, "GET", headers, 0, 0));
    YAZ_CHECK_EQ(connections, 2);
    for (int i = 0; i < connections; i++)
    {
        YAZ_CHECK(requests[i]);
        if (requests[i])
            YAZ_CHECK_EQ(strstr(requests[i], "secret") != 0,
                         i ? second_hop : first_hop);
        xfree(requests[i]);
        requests[i] = 0;
    }
    yaz_url_destroy(url);
    odr_destroy(odr);
}

static void tst_proxy_login(void)
{
    check_proxy_login("http://example.org/sru", "/next", 1, 1);
    check_proxy_login("http://example.org/sru", "http://other.example/next", 1, 1);
    check_proxy_login("http://example.org/sru", "https://other.example/next", 1, 0);
    check_proxy_login("https://example.org/sru", "/next", 0, 0);
    check_proxy_login("https://example.org/sru", "http://other.example/next", 0, 1);
    check_proxy_login("HTTPS://example.org/sru", "/next", 0, 0);
    check_proxy_login("connect:proxy:8080,http://example.org:80/sru",
                      "http://other.example/next", 0, 0);
}

/* The first answer redirects to via if that is given, the next one (or
   the first, without via) to location. Every request carries content. */
static void check_content_redirect(const char *method, const char *uri,
                                   const char *via, const char *location,
                                   int allowed)
{
    yaz_url_t url = yaz_url_create();

    connections = 0;
    redirect_location = location;
    set_cookie = 0;
    chain = via != 0;
    chain_location = via;
    YAZ_CHECK_EQ(yaz_url_exec(url, uri, method, 0, "secret", 6) != 0, allowed);
    YAZ_CHECK_EQ(connections, 1 + chain + allowed);
    YAZ_CHECK(!strcmp(yaz_url_get_error(url), allowed ? "" :
                      "Cross-origin redirect with content refused"));
    for (int i = 0; i < connections; i++)
    {
        YAZ_CHECK(requests[i] && strstr(requests[i], "\r\n\r\nsecret"));
        xfree(requests[i]);
        requests[i] = 0;
    }
    chain_location = "/stage";
    yaz_url_destroy(url);
}

static void tst_content_redirects(void)
{
    static const char *methods[] = { "POST", "PUT", "GET" };
    static const struct {
        const char *uri;
        const char *via;
        const char *location;
        int allowed;
    } cases[] = {
        { "http://example.org/a", 0, "/b", 1 },
        { "http://example.org/a", 0, "https://example.org/b", 1 },
        { "http://example.org:81/a", 0, "https://example.org:81/b", 1 },
        { "https://example.org/a", 0, "https://example.org:443/b", 1 },
        { "http://example.org/a", 0, "http://other.example/b", 0 },
        { "http://example.org/a", 0, "https://other.example/b", 0 },
        { "http://example.org/a", 0, "http://example.org:81/b", 0 },
        { "http://example.org/a", 0, "https://example.org:444/b", 0 },
        { "http://example.org:81/a", 0, "https://example.org/b", 0 },
        { "https://example.org/a", 0, "https://example.org:444/b", 0 },
        { "https://example.org/a", 0, "http://example.org/b", 0 },
        { "https://example.org/a", 0, "http://example.org:443/b", 0 },
        { "http://example.org/a", "/b", "https://example.org/c", 1 },
        { "http://example.org/a", "/b", "http://other.example/c", 0 },
        { "http://example.org/a", "https://example.org/b", "/c", 1 },
        { "http://example.org/a", "https://example.org/b",
          "http://example.org/c", 1 },
        { "http://example.org/a", "https://example.org/b",
          "http://example.org:443/c", 0 },
        { "http://example.org/a", "https://example.org/b",
          "https://example.org:444/c", 0 },
        { "connect:user:pass@proxy:8080,http://example.org:80/a", 0,
          "https://example.org/b", 1 },
        { "connect:proxy:8080,https://example.org:443/a", 0, "/b", 1 },
        { "connect:proxy:8080,https://example.org:443/a", 0,
          "http://example.org/b", 0 },
        { "connect:proxy:8080,http://example.org:8080/a", 0,
          "https://proxy:8080/b", 0 }
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(*cases); i++)
        for (size_t j = 0; j < sizeof(methods) / sizeof(*methods); j++)
            check_content_redirect(methods[j], cases[i].uri, cases[i].via,
                                   cases[i].location, cases[i].allowed);
}

static void tst_invalid_requests(void)
{
    static const char *uris[] = {
        "http://example.org/path\r\nX-Injection: yes",
        "http://example.org\r\nX-Injection: yes/path",
        "http://example.org/a b", "http://example.org/a\tb",
        "http://example.org/a\177b"
    };
    for (size_t i = 0; i <= sizeof(uris) / sizeof(*uris); i++)
    {
        yaz_url_t url = yaz_url_create();
        int method_test = i == sizeof(uris) / sizeof(*uris);
        connections = connect_calls = 0;
        YAZ_CHECK(!yaz_url_exec(url,
            method_test ? "http://example.org/" : uris[i],
            method_test ? "GET\r\nX-Injection: yes" : "GET", 0, 0, 0));
        YAZ_CHECK_EQ(connect_calls, 0);
        YAZ_CHECK(requests[0] == 0);
        YAZ_CHECK(strstr(yaz_url_get_error(url), "Can not encode HTTP request"));
        yaz_url_destroy(url);
    }
}

static void capture_warning(int level, const char *message, void *info)
{
    if (level & YLOG_WARN)
    {
        wrbuf_puts((WRBUF) info, message);
        wrbuf_putc((WRBUF) info, '\n');
    }
}

static void tst_credential_errors(void)
{
    const char *uris[] = {
        "http://private-user:private-pass@example.org/path",
        "https://private-user:private-pass@example.org/path",
        /* credentials for the CONNECT proxy, which may include '/' */
        "connect:private-user:private-pass@proxy.example:8080,"
        "http://private-user:private-pass@example.org/path",
        "connect:private-user:private-pass/@proxy.example:8080,"
        "https://private-user:private-pass@example.org/path",
        "CONNECT:private-user:private-pass/@proxy.example:8080,"
        "https://private-user:private-pass@example.org/path"
    };
    const char *errors[] = {
        "HTTP request too large", "Can not resolve URL",
        "Can not encode HTTP request", "Can not connect to URL",
        "Connection closed while reading"
    };
    int mode;
    WRBUF warnings = wrbuf_alloc();
    /* Capture warnings through the handler only. */
    yaz_log_init_file(0);
    for (size_t i = 0; i < sizeof(uris) / sizeof(*uris); i++)
        for (mode = 0; mode < 5; mode++)
        {
            yaz_url_t url = yaz_url_create();
            connections = connect_calls = 0;
            failure_mode = mode;
            wrbuf_rewind(warnings);
            yaz_log_set_handler(capture_warning, warnings);
            YAZ_CHECK(!yaz_url_exec(url, uris[i], mode == 2 ? "BAD METHOD" : "GET",
                                  0, mode == 0 ? "x" : 0,
                                  mode == 0 ? (size_t) INT_MAX + 1 : 0));
            yaz_log_set_handler(0, 0);
            const char *error = yaz_url_get_error(url);
            YAZ_CHECK(strstr(error, errors[mode]) != 0);
            YAZ_CHECK(strstr(error, "example.org/path") != 0);
            YAZ_CHECK(strstr(error, "private-user") == 0);
            YAZ_CHECK(strstr(error, "private-pass") == 0);
            YAZ_CHECK(strstr(wrbuf_cstr(warnings), errors[mode]) != 0);
            YAZ_CHECK(strstr(wrbuf_cstr(warnings), "example.org/path") != 0);
            YAZ_CHECK(strstr(wrbuf_cstr(warnings), "private-user") == 0);
            YAZ_CHECK(strstr(wrbuf_cstr(warnings), "private-pass") == 0);
            YAZ_CHECK_EQ(connections, mode == 0 ? 0 : 1);
            /* The transport still needs the credentials for the proxy. */
            if (mode && !yaz_strncasecmp(uris[i], "connect:", 8))
                YAZ_CHECK(strstr(destinations[0],
                                 ":private-user:private-pass"));
            if (mode == 4)
            {
                /* Redacting diagnostics must not remove request credentials. */
                YAZ_CHECK(requests[0] && strstr(requests[0], "Authorization: Basic "));
            }
            xfree(requests[0]);
            requests[0] = 0;
            yaz_url_destroy(url);
        }
    failure_mode = 0;
    wrbuf_destroy(warnings);
}

/* / and ? end the host, so this is not a login, but do not show it */
static void tst_cut_password(void)
{
    static const char *bad[] = {
        "http://private-user:private?pass@example.org/path",
        "http://private-user:private/pass@example.org/path",
        "https://private-user:12private?pass@example.org/path",
        "http://private-user:private:12?pass@example.org/path",
        "connect:proxy:8080,http://private-user:private?pass@example.org:80/",
        "connect:private-user:private@proxy:8080,"
        "http://private-user:private/pass@example.org:80/"
    };
    static const char *good[] = {
        "http://example.org/a:b@c", "http://example.org?a:b@c",
        "http://example.org:80/a:b@c", "http://example.org:80?a:b@c",
        "http://example.org:/a@b", "http://example.org:http/path",
        "http://[::1]/a:b@c", "http://[::1]:80?a:b@c",
        "http://example.org:80#a@b", "http://example.org:80 127.0.0.1:0",
        "http://user:a:b@example.org:80/c:d@e", "example.org:80/a:b@c"
    };
    WRBUF warnings = wrbuf_alloc();

    yaz_log_init_file(0);
    yaz_log_set_handler(capture_warning, warnings);
    failure_mode = 1;
    for (size_t i = 0; i < sizeof(bad) / sizeof(*bad); i++)
    {
        yaz_url_t url = yaz_url_create();

        connections = 0;
        wrbuf_rewind(warnings);
        YAZ_CHECK(!yaz_url_exec(url, bad[i], "GET", 0, 0, 0));
        YAZ_CHECK_EQ(connections, 0);
        YAZ_CHECK(strstr(yaz_url_get_error(url), "Invalid port"));
        YAZ_CHECK(!strstr(yaz_url_get_error(url), "private"));
        YAZ_CHECK(strstr(wrbuf_cstr(warnings), "Invalid port"));
        YAZ_CHECK(!strstr(wrbuf_cstr(warnings), "private"));
        yaz_url_destroy(url);
    }
    for (size_t i = 0; i < sizeof(good) / sizeof(*good); i++)
    {
        yaz_url_t url = yaz_url_create();

        connections = 0;
        YAZ_CHECK(!yaz_url_exec(url, good[i], "GET", 0, 0, 0));
        YAZ_CHECK_EQ(connections, 1);
        yaz_url_destroy(url);
    }
    yaz_log_set_handler(0, 0);
    failure_mode = 0;
    wrbuf_destroy(warnings);
}

static void tst_decode_failure(void)
{
    /* A complete message that is not an HTTP response ends the fetch. */
    yaz_url_t url = yaz_url_create();
    connections = get_calls = 0;
    failure_mode = 5;
    YAZ_CHECK(!yaz_url_exec(url, "http://example.org/path", "GET", 0, 0, 0));
    YAZ_CHECK_EQ(connections, 1);
    YAZ_CHECK_EQ(get_calls, 1);
    YAZ_CHECK(!strcmp(yaz_url_get_error(url),
                      "HTTP decoding fail for URL http://example.org/path"));
    xfree(requests[0]);
    requests[0] = 0;
    failure_mode = 0;
    yaz_url_destroy(url);
}

/* Urgent data gives an exception with select, so only wait for that when the
   transport asks for it */
static void check_wait(unsigned want, int expect_mask)
{
    yaz_url_t url = yaz_url_create();

    connections = 0;
    failure_mode = 6;
    io_pending = want;
    polled_mask = -1;
    YAZ_CHECK(!yaz_url_exec(url, "http://example.org/path", "GET", 0, 0, 0));
    YAZ_CHECK_EQ(polled_mask, expect_mask);
    YAZ_CHECK(!strcmp(yaz_url_get_error(url),
                      "timeout URL http://example.org/path"));
    failure_mode = 0;
    yaz_url_destroy(url);
}

static void tst_response_release(void)
{
    yaz_url_t url = yaz_url_create();
    char first[200], last[200];
    int i;

    /* A handle that keeps the responses of earlier calls needs more
       NMEM blocks as it is reused. */
    *first = *last = 0;
    chain = 0;
    for (i = 0; i < 200; i++)
    {
        Z_HTTP_Response *res;

        connections = 1; /* 200 response right away */
        res = yaz_url_exec(url, "http://example.org/sru", "GET", 0, 0, 0);
        YAZ_CHECK(res);
        if (res)
            YAZ_CHECK_EQ(res->code, 200);
        xfree(requests[1]);
        requests[1] = 0;
        nmem_get_status(i ? last : first, sizeof(first));
    }
    YAZ_CHECK(!strcmp(first, last));
    yaz_url_destroy(url);
}

int main(int argc, char **argv)
{
    YAZ_CHECK_INIT(argc, argv);
    YAZ_CHECK_LOG();
    tst_credential_errors();
    YAZ_CHECK_LOG();
    tst_invalid_requests();
    tst_cut_password();
    tst_decode_failure();
    check_wait(CS_WANT_READ, yaz_poll_read);
    check_wait(CS_WANT_WRITE, yaz_poll_write);
    check_wait(CS_WANT_WRITE|CS_WANT_EXCEPT, yaz_poll_write|yaz_poll_except);
    for (response_code = 301; response_code <= 307; response_code++)
        if (response_code == 301 || response_code == 302 || response_code == 307)
        {
            tst_redirects();
            tst_content_redirects();
            tst_proxy_login();
        }
    tst_response_release();
    YAZ_CHECK_TERM;
}
