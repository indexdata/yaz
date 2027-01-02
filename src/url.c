/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
/**
 * \file url.c
 * \brief URL fetch utility
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <yaz/url.h>
#include <yaz/comstack.h>
#include <yaz/log.h>
#include <yaz/wrbuf.h>
#include <yaz/cookie.h>
#include <yaz/poll.h>
#include <yaz/matchstr.h>
#include <limits.h>
#include "comstack-p.h"

struct yaz_url {
    ODR odr_in;
    ODR odr_out;
    char *proxy;
    int max_redirects;
    WRBUF w_error;
    int verbose;
    int timeout_sec;
    int timeout_ns;
    yaz_cookies_t cookies;
    int check_cert;
    char *cert_fname;
    char *cafile;
};

yaz_url_t yaz_url_create(void)
{
    yaz_url_t p = xmalloc(sizeof(*p));
    p->odr_in = odr_createmem(ODR_DECODE);
    p->odr_out = odr_createmem(ODR_ENCODE);
    p->proxy = 0;
    p->max_redirects = 10;
    p->w_error = wrbuf_alloc();
    p->verbose = 0;
    p->timeout_sec = 30;
    p->timeout_ns = 0;
    p->cookies = yaz_cookies_create();
    p->check_cert = 0;
    p->cert_fname = 0;
    p->cafile = 0;
    return p;
}

void yaz_url_destroy(yaz_url_t p)
{
    if (p)
    {
        odr_destroy(p->odr_in);
        odr_destroy(p->odr_out);
        xfree(p->proxy);
        wrbuf_destroy(p->w_error);
        yaz_cookies_destroy(p->cookies);
        xfree(p->cert_fname);
        xfree(p->cafile);
        xfree(p);
    }
}

void yaz_url_set_proxy(yaz_url_t p, const char *proxy)
{
    xfree(p->proxy);
    p->proxy = 0;
    if (proxy && *proxy)
        p->proxy = xstrdup(proxy);
}

void yaz_url_set_max_redirects(yaz_url_t p, int num)
{
    p->max_redirects = num;
}

void yaz_url_set_verbose(yaz_url_t p, int num)
{
    p->verbose = num;
}

void yaz_url_set_timeout(yaz_url_t p, int sec, int ns)
{
    p->timeout_sec = sec;
    p->timeout_ns = ns;
}

void yaz_url_set_check_cert(yaz_url_t p, int check_cert)
{
    p->check_cert = check_cert;
}

void yaz_url_set_cafile(yaz_url_t p, const char *fname)
{
    char *copy = fname && *fname ? xstrdup(fname) : 0;
    xfree(p->cafile);
    p->cafile = copy;
    if (copy)
        p->check_cert = 1;
}

void yaz_url_set_cert_fname(yaz_url_t p, const char *fname)
{
    xfree(p->cert_fname);
    p->cert_fname = 0;
    if (fname && *fname)
        p->cert_fname = xstrdup(fname);
}

/* The target of connect:[user:password@]proxy,target; cs_parse_host splits
   the address in the same way. Otherwise the URI itself. */
static const char *connect_target(const char *uri)
{
    if (!yaz_strncasecmp(uri, "connect:", 8))
    {
        const char *cp = strchr(uri + 8, ',');
        if (cp)
            return cp + 1;
    }
    return uri;
}

static void extract_user_pass(NMEM nmem,
                              const char *uri,
                              char **uri_lean, char **http_user,
                              char **http_pass)
{
    const char *cp1 = strchr(connect_target(uri), '/');
    *uri_lean = 0;
    *http_user = 0;
    *http_pass = 0;
    if (cp1 && cp1 > uri)
    {
        cp1--;

        if (!strncmp(cp1, "://", 3))
        {
            const char *cp3 = 0;
            const char *cp2 = cp1 + 3;
            while (*cp2 && *cp2 != '/' && *cp2 != '?' && *cp2 != '@')
            {
                if (*cp2 == ':')
                    cp3 = cp2;
                cp2++;
            }
            if (*cp2 == '@' && cp3)
            {
                *uri_lean = nmem_malloc(nmem, strlen(uri) + 1);
                memcpy(*uri_lean, uri, cp1 + 3 - uri);
                strcpy(*uri_lean + (cp1 + 3 - uri), cp2 + 1);

                *http_user = nmem_strdupn(nmem, cp1 + 3, cp3 - (cp1 + 3));
                *http_pass = nmem_strdupn(nmem, cp3 + 1, cp2 - (cp3 + 1));
            }
        }
    }
    if (*uri_lean == 0)
        *uri_lean = nmem_strdup(nmem, uri);
}

/* A password with / or ? ends the host too early, as in
   http://user:pa?ss@host/ . Then the start of the password is in the place
   of the port. Returns 1 if so. If it is only digits, as in
   http://user:12?ss@host/ , it is a valid URL for host user. */
static int has_cut_password(const char *uri)
{
    const char *cp = strchr(connect_target(uri), '/');

    if (!cp || cp == uri || strncmp(cp - 1, "://", 3))
        return 0;
    cp += 2;
    if (*cp == '[') /* the colons in an IPv6 address */
        cp += strcspn(cp, "]/?# ");
    cp += strcspn(cp, ":/?# ");
    if (*cp != ':')
        return 0;
    cp++;
    cp += strspn(cp, "0123456789");
    return *cp && !strchr("/?# ", *cp) && strchr(cp, '@');
}

/* The credentials in connect:user:password@proxy,target are for the CONNECT
   proxy. cs_create_host2 takes them from the address, up to the first '@' of
   the proxy part. Nothing else needs them, and no diagnostic may show them,
   also not when the target is missing. */
static const char *strip_proxy_auth(NMEM nmem, const char *uri)
{
    if (!yaz_strncasecmp(uri, "connect:", 8))
    {
        const char *cp = uri + 8 + strcspn(uri + 8, "@,");
        if (*cp == '@')
        {
            char *res = nmem_malloc(nmem, strlen(uri) + 1);
            memcpy(res, uri, 8);
            strcpy(res + 8, cp + 1);
            return res;
        }
    }
    return uri;
}

const char *yaz_url_get_error(yaz_url_t p)
{
    return wrbuf_cstr(p->w_error);
}

static void log_warn(yaz_url_t p)
{
    yaz_log(YLOG_WARN, "yaz_url: %s", wrbuf_cstr(p->w_error));
}

static void add_comstack_details(yaz_url_t p, COMSTACK conn)
{
    const char *details;
    int code = cs_get_error(conn, &details);
    wrbuf_printf(p->w_error, ": cs=%d msg=%s", code, cs_errmsg(code));
    if (details)
        wrbuf_printf(p->w_error, " details=%s", details);
}

Z_HTTP_Response *yaz_url_exec(yaz_url_t p, const char *uri,
                              const char *method,
                              Z_HTTP_Header *user_headers,
                              const char *buf, size_t len)
{
    Z_HTTP_Response *res;
    int number_of_redirects = 0;
    char *uri_lean, *http_user, *http_pass;
    const char *uri_conn; /* uri with the credentials for a CONNECT proxy */
    int has_credentials =
        z_HTTP_header_lookup(user_headers, "Authorization") != 0
        || (!p->proxy
            && z_HTTP_header_lookup(user_headers, "Proxy-Authorization") != 0)
        || z_HTTP_header_lookup(user_headers, "Cookie") != 0;

    wrbuf_rewind(p->w_error);
    odr_reset(p->odr_out);
    yaz_cookies_reset(p->cookies);
    /* Keep URL credentials alive across same-origin redirects and output
       arena resets. Validate destinations against the credential-free URI. */
    ODR uri_odr = odr_createmem(ODR_ENCODE);
    extract_user_pass(uri_odr->mem, uri, &uri_lean, &http_user, &http_pass);
    uri_conn = uri_lean;
    uri = strip_proxy_auth(uri_odr->mem, uri_conn);
    if (has_cut_password(uri))
    {
        /* do not show the URL, as it has the password */
        wrbuf_puts(p->w_error,
                   "Invalid port in URL, or password with / or ?");
        log_warn(p);
        odr_destroy(uri_odr);
        return 0;
    }
    /* Even failures before transport creation must use the stripped URI. */
    if (buf && len > INT_MAX)
    {
        wrbuf_printf(p->w_error, "HTTP request too large for URL %s", uri);
        log_warn(p);
        odr_destroy(uri_odr);
        return 0;
    }
    has_credentials = has_credentials || http_user || http_pass || p->cert_fname;
    while (1)
    {
        void *add;
        COMSTACK conn = 0;
        const char *location = 0;
        int proxy_mode = 0;
        int ret;
        int cs_flags = p->check_cert ? CS_FLAGS_CHECK_CERT : 0;

        res = 0;
        conn = cs_create_host2(uri_conn, cs_flags, &add, p->proxy, &proxy_mode);
        if (!conn)
        {
            wrbuf_printf(p->w_error, "Can not resolve URL %s", uri);
            log_warn(p);
            break;
        }
        if (p->cert_fname)
            cs_set_ssl_certificate_file(conn, p->cert_fname);
        if (p->cafile)
            cs_set_ssl_cafile(conn, p->cafile);
        Z_GDU *gdu = z_get_HTTP_Request_uri(p->odr_out, uri, 0, proxy_mode);
        gdu->u.HTTP_Request->method = odr_strdup(p->odr_out, method);
        yaz_cookies_request(p->cookies, p->odr_out, gdu->u.HTTP_Request);
        for (Z_HTTP_Header *h = user_headers; h; h = h->next)
        {
            /* prefer new Host over user-supplied Host */
            if (!yaz_strcasecmp(h->name, "Host"))
                ;
            /* login for the proxy must not go to the server behind CONNECT */
            else if (p->proxy && !proxy_mode
                     && !yaz_strcasecmp(h->name, "Proxy-Authorization"))
                ;
            /* prefer user-supplied User-Agent over YAZ' own */
            else if (!yaz_strcasecmp(h->name, "User-Agent"))
                z_HTTP_header_set(p->odr_out, &gdu->u.HTTP_Request->headers,
                                  h->name, h->value);
            else
                z_HTTP_header_add(p->odr_out, &gdu->u.HTTP_Request->headers,
                                  h->name, h->value);
        }
        if (http_user && http_pass)
            z_HTTP_header_add_basic_auth(p->odr_out,
                                         &gdu->u.HTTP_Request->headers,
                                         http_user, http_pass);
        if (buf && len)
        {
            gdu->u.HTTP_Request->content_buf = (char *) buf;
            gdu->u.HTTP_Request->content_len = (int) len;
        }
        if (!z_GDU(p->odr_out, &gdu, 0, 0))
        {
            wrbuf_printf(p->w_error, "Can not encode HTTP request for URL %s",
                         uri);
            log_warn(p);
        }
        else if ((ret = cs_connect(conn, add)) < 0)
        {
            wrbuf_printf(p->w_error, "Can not connect to URL %s", uri);
            add_comstack_details(p, conn);
            log_warn(p);
        }
        else
        {
            char *netbuffer = 0;
            int netlen = 0;
            int len_out;
            char *buf_out = odr_getbuf(p->odr_out, &len_out, 0);
            int state = 0; /* 0=connect phase, 1=send, 2=recv */
            if (p->verbose)
                fwrite(buf_out, 1, len_out, stdout);
            if (!strcmp(gdu->u.HTTP_Request->method, "HEAD"))
                cs_set_head_only(conn, 1);
            if (ret == 0)
                state = 1; /* connect complete, so send phase */
            while (1)
            {
                if (ret == 1) /* incomplete , wait */
                {
                    struct yaz_poll_fd yp;
                    enum yaz_poll_mask input_mask = yaz_poll_none;
                    if (conn->io_pending & CS_WANT_EXCEPT)
                        yaz_poll_add(input_mask, yaz_poll_except);
                    if (conn->io_pending & CS_WANT_WRITE)
                        yaz_poll_add(input_mask, yaz_poll_write);
                    if (conn->io_pending & CS_WANT_READ)
                        yaz_poll_add(input_mask, yaz_poll_read);
                    yp.fd = cs_fileno(conn);
                    yp.input_mask = input_mask;
                    ret = yaz_poll(&yp, 1, p->timeout_sec, p->timeout_ns);
                    if (ret == 0)
                    {
                        wrbuf_printf(p->w_error, "timeout URL %s", uri);
                        break;
                    }
                    else if (ret < 0)
                    {
                        wrbuf_printf(p->w_error, "poll error URL %s", uri);
                        break;
                    }
                }
                if (state == 0) /* connect phase */
                {
                    ret = cs_rcvconnect(conn);
                    if (ret < 0)
                    {
                        wrbuf_printf(p->w_error, "cs_rcvconnect failed for URL %s", uri);
                        add_comstack_details(p, conn);
                        log_warn(p);
                        break;
                    }
                    else if (ret == 0)
                        state = 1;
                }
                else if (state == 1) /* write request phase */
                {
                    ret = cs_put(conn, buf_out, len_out);
                    if (ret < 0)
                    {
                        wrbuf_printf(p->w_error, "cs_put fail for URL %s", uri);
                        add_comstack_details(p, conn);
                        log_warn(p);
                        break;
                    }
                    else if (ret == 0)
                    {
                        state = 2;
                    }
                }
                else if (state == 2) /* read response phase */
                {
                    ret = cs_get(conn, &netbuffer, &netlen);
                    if (ret <= 0)
                    {
                        if (ret < 0)
                        {
                            wrbuf_printf(p->w_error,
                                         "cs_get failed for URL %s", uri);
                            add_comstack_details(p, conn);
                        }
                        else
                            wrbuf_printf(p->w_error,
                                         "Connection closed while reading"
                                         " URL %s", uri);
                        log_warn(p);
                        break;
                    }
                    else if (ret > 1)
                    {
                        Z_GDU *gdu;
                        if (p->verbose)
                            fwrite(netbuffer, 1, ret, stdout);
                        /* release response of previous yaz_url_exec */
                        odr_reset(p->odr_in);
                        odr_setbuf(p->odr_in, netbuffer, ret, 0);
                        if (!z_GDU(p->odr_in, &gdu, 0, 0)
                            || gdu->which != Z_GDU_HTTP_Response)
                        {
                            wrbuf_printf(p->w_error, "HTTP decoding fail for "
                                         "URL %s", uri);
                            log_warn(p);
                            break;
                        }
                        else
                        {
                            res = gdu->u.HTTP_Response;
                            break;
                        }
                    }
                }
            }
            xfree(netbuffer);
        }
        cs_close(conn);
        if (!res)
            break;
        int code = res->code;
        location = z_HTTP_header_lookup(res->headers, "Location");
        if (++number_of_redirects <= p->max_redirects &&
            location && (code == 301 || code == 302 || code == 307))
        {
            int host_change = 0;
            int same_origin = 0;
            const char *nlocation = yaz_check_http_redirect(p->odr_in,
                                                           uri_conn,
                                                           location,
                                                           &host_change,
                                                           &same_origin);

            yaz_cookies_response(p->cookies, res);
            if (!nlocation
                || ((has_credentials || !yaz_cookies_is_empty(p->cookies))
                    && !same_origin))
            {
                wrbuf_puts(p->w_error, nlocation ?
                           "Cross-origin authenticated redirect refused" :
                           "Invalid HTTP redirect target");
                log_warn(p);
                res = 0;
                break;
            }
            /* The content is sent again and may have a login (SRU POST), so
               it may only go to the origin in the URL from the caller, or
               to the same host with HTTPS. */
            if (buf && len
                && !yaz_http_same_origin(connect_target(uri_lean),
                                         connect_target(nlocation))
                && !yaz_http_tls_upgrade(connect_target(uri_lean),
                                         connect_target(nlocation)))
            {
                wrbuf_puts(p->w_error,
                           "Cross-origin redirect with content refused");
                log_warn(p);
                res = 0;
                break;
            }

            odr_reset(p->odr_out);
            uri_conn = odr_strdup(uri_odr, nlocation);
            uri = strip_proxy_auth(uri_odr->mem, uri_conn);
        }
        else
            break;
        odr_reset(p->odr_in);
    }
    odr_destroy(uri_odr);
    return res;
}

/*
 * Local variables:
 * c-basic-offset: 4
 * c-file-style: "Stroustrup"
 * indent-tabs-mode: nil
 * End:
 * vim: shiftwidth=4 tabstop=8 expandtab
 */
