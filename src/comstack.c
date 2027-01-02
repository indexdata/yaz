/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
/**
 * \file comstack.c
 * \brief Implements Generic COMSTACK functions
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <string.h>
#include <errno.h>
#include <limits.h>

#include <yaz/yaz-iconv.h>
#include <yaz/log.h>
#include "comstack-p.h"
#include <yaz/tcpip.h>
#include <yaz/unix.h>
#include <yaz/odr.h>
#include <yaz/matchstr.h>
#include <yaz/atoi.h>

static const char *cs_errlist[] =
{
    "No error or unspecified error",
    "System (lower-layer) error",
    "Operation out of state",
    "No data (operation would block)",
    "New data while half of old buffer is on the line (flow control)",
    "Permission denied",
    "SSL error",
    "Too large incoming buffer",
    "Protocol error in incoming data"
};

const char *cs_errmsg(int n)
{
    if (n < CSNONE || n > CSLASTERROR)
        n = CSNONE;
    return cs_errlist[n];
}

const char *cs_strerror(COMSTACK h)
{
    return cs_errmsg(h->cerrno);
}

int cs_get_error(COMSTACK cs, const char **details)
{
    if (details)
        *details = yaz_tcpip_get_error_details(cs);
    return cs->cerrno;
}

void cs_get_host_args(const char *type_and_host, const char **args)
{
    *args = "";
    if (!yaz_strncasecmp(type_and_host, "connect:", 8))
    {
        /* As in cs_parse_host, the proxy part is not part of the target. */
        const char *cp = strchr(type_and_host, ',');
        if (cp)
            type_and_host = cp + 1;
    }
    else if (!yaz_strncasecmp(type_and_host, "unix:", 5))
    {
        const char *cp = strchr(type_and_host + 5, ':');
        if (!cp)
            return;
        type_and_host = cp + 1;
        if (!strchr(type_and_host, ':'))
        {
            *args = type_and_host;  /* unix:path:args */
            return;
        }
    }
    if (*type_and_host)
    {
        const char *cp = strchr(type_and_host, '/');
        if (cp)
        {
            if (cp > type_and_host && !memcmp(cp - 1, "://", 3))
                cp = strchr(cp + 2, '/');
        }
        if (cp)
            *args = cp + 1;
    }
}

int cs_parse_host(const char *uri, const char **host,
                  CS_TYPE *t, enum oid_proto *proto,
                  char **connect_host)
{
    *connect_host = 0;

    *t = tcpip_type;
    /* ignore case, so that HTTPS: is not taken as a host without TLS */
    if (yaz_strncasecmp(uri, "connect:", 8) == 0)
    {
        const char *cp = strchr(uri, ',');
        if (cp)
        {
            uri += 8;
            size_t len = cp - uri;
            *connect_host = (char *) xmalloc(len + 1);
            memcpy(*connect_host, uri, len);
            (*connect_host)[len] = '\0';
            uri = cp + 1;
        }
    }
    else if (yaz_strncasecmp(uri, "unix:", 5) == 0)
    {
        uri += 5;
        const char *cp = strchr(uri, ':');
        if (cp)
        {
            size_t len = cp - uri;
            *connect_host = (char *) xmalloc(len + 1);
            memcpy(*connect_host, uri, len);
            (*connect_host)[len] = '\0';
            uri = cp + 1;
        }
#ifdef _WIN32
        xfree(*connect_host);
        *connect_host = 0;
        return 0;
#else
        *t = unix_type;
#endif
    }

    if (yaz_strncasecmp(uri, "tcp:", 4) == 0)
    {
        *host = uri + 4;
        *proto = PROTO_Z3950;
    }
    else if (yaz_strncasecmp(uri, "ssl:", 4) == 0)
    {
#if HAVE_GNUTLS_H
        *t = ssl_type;
        *host = uri + 4;
        *proto = PROTO_Z3950;
#else
        xfree(*connect_host);
        *connect_host = 0;
        return 0;
#endif
    }
    else if (yaz_strncasecmp(uri, "http:", 5) == 0)
    {
        *host = uri + 5;
        while (**host == '/')
            (*host)++;
        *proto = PROTO_HTTP;
    }
    else if (yaz_strncasecmp(uri, "https:", 6) == 0)
    {
#if HAVE_GNUTLS_H
        *t = ssl_type;
        *host = uri + 6;
        while (**host == '/')
            (*host)++;
        *proto = PROTO_HTTP;
#else
        xfree(*connect_host);
        *connect_host = 0;
        return 0;
#endif
    }
    else
    {
        *host = uri;
        *proto = PROTO_Z3950;
    }
    return 1;
}

COMSTACK cs_create_host(const char *vhost, int flags, void **vp)
{
    return cs_create_host_proxy(vhost, flags, vp, 0);
}

COMSTACK cs_create_host_proxy(const char *vhost, int flags, void **vp,
                              const char *proxy_host)
{
    int proxy_mode;
    return cs_create_host2(vhost, flags, vp, proxy_host, &proxy_mode);
}

COMSTACK cs_create_host2(const char *vhost, int flags, void **vp,
                         const char *proxy_host, int *proxy_mode)
{
    enum oid_proto proto = PROTO_Z3950;
    const char *host = 0;
    COMSTACK cs;
    CS_TYPE t;
    char *connect_buf = 0;
    char *connect_host = 0;
    char *connect_auth = 0;

    const char *bind_host = strchr(vhost, ' ');
    if (bind_host && bind_host[1])
        bind_host++;
    else
        bind_host = 0;

    *proxy_mode = 0;
    if (!cs_parse_host(vhost, &host, &t, &proto, &connect_buf))
        return 0;

    /*  vhost      proxy       proxy method  proxy-flag */
    /*  TCP+Z3950  TCP+Z3950   TCP+Z3950      1 */
    /*  TCP+Z3950  TCP+HTTP    CONNECT        0 */
    /*  TCP+HTTP   TCP+Z3950   TCP+HTTP       1 */
    /*  TCP+HTTP   TCP+HTTP    TCP+HTTP       1 */
    /*  SSL+*      TCP+*       CONNECT        0 */
    /*  ?          SSL         error */

    if (proxy_host && !connect_buf)
    {
        enum oid_proto proto1;
        CS_TYPE t1;
        const char *host1 = 0;

        if (!cs_parse_host(proxy_host, &host1, &t1, &proto1, &connect_buf))
            return 0;
        if (connect_buf)
        {
            xfree(connect_buf);
            return 0;
        }
        if (t1 != tcpip_type)
            return 0;

        if (t == ssl_type || (proto == PROTO_Z3950 && proto1 == PROTO_HTTP))
            connect_buf = xstrdup(host1);
        else
        {
            *proxy_mode = 1;
            host = host1;
        }
    }
    if (connect_buf)
    {
        char *cp = strchr(connect_buf, '@');
        if (cp)
        {
            *cp = '\0';
            connect_host = cp + 1;
            connect_auth = connect_buf;
        } else {
            connect_host = connect_buf;
        }
    }
    if (t == tcpip_type)
    {
        cs = yaz_tcpip_create3(-1, flags, proto, connect_host ? host : 0,
                               connect_auth, bind_host);
    }
    else if (t == ssl_type)
    {
        cs = yaz_ssl_create(-1, flags, proto, connect_host ? host : 0,
                            connect_auth, bind_host);
    }
    else
    {
        cs = cs_create(t, flags, proto);
    }
    if (cs)
    {
        if (!(*vp = cs_straddr(cs, connect_host ? connect_host : host)))
        {
            cs_close (cs);
            cs = 0;
        }
    }
    xfree(connect_buf);
    return cs;
}

int cs_look (COMSTACK cs)
{
    return cs->event;
}

/* Lines of a chunked body end in CRLF only (RFC 9112, Section 7.1). Taking
   a bare LF for a line ending as well would make us frame the message
   differently from an intermediary that does not. */
static int skip_crlf(const char *buf, int len, int *i)
{
    if (*i < len)
    {
        if (buf[*i] == '\r' && *i < len-1 && buf[*i + 1] == '\n')
        {
            (*i) += 2;
            return 1;
        }
    }
    return 0;
}

/* A CR or LF that is not part of a line ending. A CR that is the last
   octet of the buffer is not decided yet. */
static int bare_cr_or_lf(const char *buf, int len, int i)
{
    return buf[i] == '\n' || (buf[i] == '\r' && i < len - 1);
}

static int http_token_char(char c)
{
    /* RFC 9110, Section 5.6.2: tchar */
    return yaz_isdigit(c) || yaz_isupper(c) || yaz_islower(c)
        || (c && strchr("!#$%&'*+-.^_`|~", c));
}

int yaz_http_parse_chunks(const char *buf, int len, char *content_buf,
                          int *content_len, int *resume)
{
    int i = resume ? *resume : 0;
    int off = 0;
    int incomplete = 0;

    /* inside chunked body .. */
    while (1)
    {
        int chunk_len = 0;
        int line = i;

        if (resume)
            *resume = i;
        if (i >= len)
            return 0;
        /* read chunk length */
        int ret = yaz_atoi(16, buf + i, len - i < 8192 ? len - i : 8192,
                           &chunk_len);
        if (ret <= 0)
            return -1;
        i += ret;
        /* only blanks, then chunk extension or line ending may follow size */
        while (i < len && i - line < 8192
               && (buf[i] == ' ' || buf[i] == '\t'))
            i++;
        if (i < len && buf[i] != ';'
            && !(buf[i] == '\r' && (i == len - 1 || buf[i + 1] == '\n')))
            return -1;
        /* skip chunk extension and consume the line ending */
        while (1)
        {
            if (i - line >= 8192)
                return -1;
            if (i >= len)
                return 0;
            if (skip_crlf(buf, len, &i))
                break;
            if (bare_cr_or_lf(buf, len, i))
                return -1;
            i++;
        }

        if (chunk_len == 0)
            break;
        if (chunk_len > len - i)
            return 0;
        if (content_buf)
            memcpy(content_buf + off, buf + i, chunk_len);
        i += chunk_len;
        off += chunk_len;
        if (i >= len)
            return 0;
        if (!skip_crlf(buf, len, &i))
        {
            if (buf[i] == '\r' && i == len - 1)
                return 0;
            return -1;
        }
    }
    /* consider trailing headers .. */
    if (len - i > 8192)
    {   /* limited in size, as the headers are */
        len = i + 8192;
        incomplete = -1;
    }
    while (1)
    {
        if (i >= len)
            return incomplete;
        if (buf[i] == '\r' && i == len - 1)
            return incomplete;
        if (skip_crlf(buf, len, &i))
        {
            if (content_len)
                *content_len = off;
            return i;
        }

        /* validate the trailer field name */
        {
            int field_start = i;

            while (1)
            {
                if (i >= len)
                    return incomplete;
                if (buf[i] == ':')
                {
                    if (i == field_start)
                        return -1;
                    i++;
                    break;
                }
                if (!http_token_char(buf[i]))
                    return -1;
                i++;
            }
        }

        /* skip the trailer field value */
        while (1)
        {
            if (i >= len)
                return incomplete;
            if (skip_crlf(buf, len, &i))
                break;
            if (bare_cr_or_lf(buf, len, i))
                return -1;
            i++;
        }
    }
}

/* Parse complete header lines, starting immediately after the start line.
 * Use the same framing grammar for completion and HTTP decoding. */
int yaz_http_parse_headers(const char *buf, int len, int off,
                           int *content_len, int *chunked)
{
    int have_length = 0;
    *chunked = 0;
    while (off < len)
    {
        int end = off, colon, value, value_end, i;
        while (end < len && buf[end] != '\n')
        {
            if (end >= 8192)
                return -1;
            end++;
        }
        if (end >= 8192)
            return -1;
        if (end == len)
            return 0;
        value_end = end;
        if (value_end > off && buf[value_end - 1] == '\r')
            value_end--;
        if (value_end == off)
            return end + 1;
        for (colon = off; colon < value_end && buf[colon] != ':'; colon++)
            if (!http_token_char(buf[colon]))
                return -1;
        if (colon == off || colon == value_end)
            return -1;
        value = colon + 1;
        for (i = value; i < value_end; i++)
            if (((unsigned char) buf[i] < 32 && buf[i] != '\t')
                || (unsigned char) buf[i] == 127)
                return -1;
        while (value < value_end && (buf[value] == ' ' || buf[value] == '\t'))
            value++;
        while (value_end > value &&
               (buf[value_end - 1] == ' ' || buf[value_end - 1] == '\t'))
            value_end--;
        if (colon - off == 14 &&
            !yaz_strncasecmp(buf + off, "Content-Length", 14))
        {
            if (have_length || *chunked || value == value_end)
                return -1;
            int n = yaz_atoi(10, buf + value, value_end - value, content_len);
            if (n <= 0 || n != value_end - value)
                return -1;
            have_length = 1;
        }
        else if (colon - off == 17 &&
                 !yaz_strncasecmp(buf + off, "Transfer-Encoding", 17))
        {
            /* YAZ only supports a single chunked transfer coding. */
            if (*chunked || have_length || value_end - value != 7 ||
                yaz_strncasecmp(buf + value, "chunked", 7))
                return -1;
            *chunked = 1;
        }
        off = end + 1;
    }
    return 0;
}

static int cs_complete_http(const char *buf, int len, int head_only,
                            struct yaz_cs_complete_state *st)
{
    int i, content_len = 0, chunked = 0;

    for (i = 0; i < len && buf[i] != '\n'; i++)
        if (i >= 8192)
            return -1;
    if (i == len)
        return 0;

    /* check to see if it's a response with content */
    if (!head_only && !memcmp(buf, "HTTP/", 5))
    {
        for (int j = 5; j < i; j++)
            if (buf[j] == ' ')
            {
                ++j;
                if (buf[j] == '1') /* 1XX */
                    head_only = 1;
                else if (i - j >= 3 && !memcmp(buf + j, "204", 3))
                    head_only = 1;
                else if (i - j >= 3 && !memcmp(buf + j, "304", 3))
                    head_only = 1;
                else
                    content_len = -1;
                break;
            }
    }
    i = yaz_http_parse_headers(buf, len, i + 1, &content_len, &chunked);
    if (i <= 0)
        return i;
    if (head_only)
        return i;
    if (chunked)
    {
        int r = yaz_http_parse_chunks(buf + i, len - i, 0, 0, &st->off);
        return r > 0 ? i + r : r;
    }
    if (content_len == -1)
        return 0; /* response delimited by connection close */
    if (content_len > INT_MAX - i)
        return -1;
    return len >= i + content_len ? i + content_len : 0;
}

/* As completeBER_n, but not recursive, so that st is all there is to keep
 * between calls. A tag is limited to the 6 bytes that an int may take; the
 * end of a longer one would be searched for from its start in every call. */
static int cs_complete_ber(const char *buf, int len,
                           struct yaz_cs_complete_state *st)
{
    do
    {
        const char *b = buf + st->off;
        int left = len - st->off;
        int res, ll, zclass, tag, cons;

        if (left < 2)
            return 0;
        if (b[0] == 0 && b[1] == 0)
        {   /* end-of-contents */
            if (st->level == 0)
                return -1;
            st->level--;
            st->off += 2;
            continue;
        }
        if (st->level > 1000)
            return -1;
        if ((res = ber_dectag(b, &zclass, &tag, &cons,
                              left < 6 ? left : 6)) <= 0)
            return left < 6 ? 0 : -1;
        b += res;
        left -= res;
        res = ber_declen(b, &ll, left);
        if (res == -2)
            return -1;  /* error */
        if (res == -1)
            return 0;    /* incomplete length */
        b += res;
        left -= res;
        if (ll >= 0)
        {   /* definite length */
            if (left < ll)
                return 0;
            st->off = (int) (ll + (b - buf));
        }
        else
        {   /* indefinite length */
            if (!cons)
                return -1;   /* if primitive, it's an error */
            st->off = (int) (b - buf);
            st->level++;
        }
    }
    while (st->level);
    return st->off;
}

void yaz_cs_complete_reset(struct yaz_cs_complete_state *st)
{
    st->off = st->level = 0;
}

int yaz_cs_complete(const char *buf, int len, int head_only,
                    struct yaz_cs_complete_state *st)
{
    int r;

    if (len > 5 && buf[0] >= 0x20 && buf[0] < 0x7f
                && buf[1] >= 0x20 && buf[1] < 0x7f
                && buf[2] >= 0x20 && buf[2] < 0x7f
                && buf[3] >= 0x20 && buf[3] < 0x7f)
        r = cs_complete_http(buf, len, head_only, st);
    else
        r = cs_complete_ber(buf, len, st);
    if (r)
        yaz_cs_complete_reset(st);
    return r;
}

int cs_complete_auto(const char *buf, int len)
{
    struct yaz_cs_complete_state st;

    yaz_cs_complete_reset(&st);
    return yaz_cs_complete(buf, len, 0, &st);
}

int cs_complete_auto_head(const char *buf, int len)
{
    struct yaz_cs_complete_state st;

    yaz_cs_complete_reset(&st);
    return yaz_cs_complete(buf, len, 1, &st);
}

int cs_set_head_only(COMSTACK cs, int head_only)
{
    if (cs->type == tcpip_type || cs->type == ssl_type)
        return yaz_tcpip_set_head_only(cs, head_only);
#ifndef _WIN32
    if (cs->type == unix_type)
        return yaz_unix_set_head_only(cs, head_only);
#endif
    cs->cerrno = CSOUTSTATE;
    return -1;
}

void cs_set_max_recv_bytes(COMSTACK cs, int max_recv_bytes)
{
    cs->max_recv_bytes = max_recv_bytes;
}

/*
 * Local variables:
 * c-basic-offset: 4
 * c-file-style: "Stroustrup"
 * indent-tabs-mode: nil
 * End:
 * vim: shiftwidth=4 tabstop=8 expandtab
 */
