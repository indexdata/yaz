/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
/**
 * \file zoom-c.c
 * \brief Implements ZOOM C interface.
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <assert.h>
#include <string.h>
#include <errno.h>
#include <limits.h>
#include "zoom-p.h"
#include "odr-priv.h"

#include <yaz/yaz-util.h>
#include <yaz/xmalloc.h>
#include <yaz/otherinfo.h>
#include <yaz/log.h>
#include <yaz/diagbib1.h>
#include <yaz/charneg.h>
#include <yaz/query-charset.h>
#include <yaz/snprintf.h>
#include <yaz/facet.h>
#include <yaz/copy_types.h>

static int log_api0 = 0;
static int log_details0 = 0;

static void resultset_destroy(ZOOM_resultset r);
static zoom_ret do_write_ex(ZOOM_connection c, char *buf_out, int len_out);

static void initlog(void)
{
    static int log_level_initialized = 0;

    if (!log_level_initialized)
    {
        log_api0 = yaz_log_module_level("zoom");
        log_details0 = yaz_log_module_level("zoomdetails");
        log_level_initialized = 1;
    }
}

static zoom_ret send_HTTP_redirect(ZOOM_connection c, const char *uri);

void ZOOM_set_dset_error2(ZOOM_connection c, Odr_int error, int error2,
                          const char *dset,
                          const char *addinfo, const char *addinfo2)
{
    if (error < INT_MIN || error > INT_MAX)
        error = error2;
    ZOOM_set_dset_error(c, (int) error, dset, addinfo, addinfo2);
}

void ZOOM_set_dset_error(ZOOM_connection c, int error,
                         const char *dset,
                         const char *addinfo, const char *addinfo2)
{
    char *cp;

    xfree(c->addinfo);
    c->addinfo = 0;
    c->error = error;
    if (!c->diagset || strcmp(dset, c->diagset))
    {
        xfree(c->diagset);
        c->diagset = xstrdup(dset);
        /* remove integer part from SRW diagset .. */
        if ((cp = strrchr(c->diagset, '/')))
            *cp = '\0';
    }
    if (addinfo && addinfo2)
    {
        c->addinfo = (char*) xmalloc(strlen(addinfo) + strlen(addinfo2) + 3);
        strcpy(c->addinfo, addinfo);
        strcat(c->addinfo, ": ");
        strcat(c->addinfo, addinfo2);
    }
    else if (addinfo)
        c->addinfo = xstrdup(addinfo);
    if (error != ZOOM_ERROR_NONE)
    {
        yaz_log(c->log_api, "%p set_dset_error %s %s:%d %s %s",
                c, c->host_port ? c->host_port : "<>", dset, error,
                addinfo ? addinfo : "",
                addinfo2 ? addinfo2 : "");
    }
}

int ZOOM_uri_to_code(const char *uri)
{
    int code = 0;
    const char *cp;
    if ((cp = strrchr(uri, '/')))
        code = atoi(cp+1);
    return code;
}

void ZOOM_set_error(ZOOM_connection c, int error, const char *addinfo)
{
    ZOOM_set_dset_error(c, error, "ZOOM", addinfo, 0);
}

static void clear_error(ZOOM_connection c)
{
    /*
     * If an error is tied to an operation then it's ok to clear: for
     * example, a diagnostic returned from a search is cleared by a
     * subsequent search.  However, problems such as Connection Lost
     * or Init Refused are not cleared, because they are not
     * recoverable: doing another search doesn't help.
     */

    ZOOM_connection_remove_events(c);
    switch (c->error)
    {
    case ZOOM_ERROR_CONNECT:
    case ZOOM_ERROR_MEMORY:
    case ZOOM_ERROR_DECODE:
    case ZOOM_ERROR_CONNECTION_LOST:
    case ZOOM_ERROR_INIT:
    case ZOOM_ERROR_INTERNAL:
    case ZOOM_ERROR_UNSUPPORTED_PROTOCOL:
        break;
    default:
        ZOOM_set_error(c, ZOOM_ERROR_NONE, 0);
    }
}

void ZOOM_connection_show_task(ZOOM_task task)
{
    switch(task->which)
    {
    case ZOOM_TASK_SEARCH:
        yaz_log(YLOG_LOG, "search p=%p", task);
        break;
    case ZOOM_TASK_CONNECT:
        yaz_log(YLOG_LOG, "connect p=%p", task);
        break;
    case ZOOM_TASK_SCAN:
        yaz_log(YLOG_LOG, "scan p=%p", task);
        break;
    }
}

void ZOOM_connection_show_tasks(ZOOM_connection c)
{
    yaz_log(YLOG_LOG, "connection p=%p tasks", c);
    for (ZOOM_task task = c->tasks; task; task = task->next)
        ZOOM_connection_show_task(task);
}

ZOOM_task ZOOM_connection_add_task(ZOOM_connection c, int which)
{
    ZOOM_task *taskp = &c->tasks;
    while (*taskp)
        taskp = &(*taskp)->next;
    *taskp = (ZOOM_task) xmalloc(sizeof(**taskp));
    (*taskp)->running = 0;
    (*taskp)->which = which;
    (*taskp)->next = 0;
    clear_error(c);
    return *taskp;
}

ZOOM_API(int) ZOOM_connection_is_idle(ZOOM_connection c)
{
    return c->tasks ? 0 : 1;
}

ZOOM_task ZOOM_connection_insert_task(ZOOM_connection c, int which)
{
    ZOOM_task task = (ZOOM_task) xmalloc(sizeof(*task));

    task->next = c->tasks;
    c->tasks = task;

    task->running = 0;
    task->which = which;
    return task;
}

void ZOOM_connection_remove_task(ZOOM_connection c)
{
    ZOOM_task task = c->tasks;

    if (task)
    {
        c->tasks = task->next;
        switch (task->which)
        {
        case ZOOM_TASK_SEARCH:
            resultset_destroy(task->u.search.resultset);
            xfree(task->u.search.syntax);
            xfree(task->u.search.elementSetName);
            xfree(task->u.search.schema);
            break;
        case ZOOM_TASK_CONNECT:
            break;
        case ZOOM_TASK_SCAN:
            ZOOM_scanset_destroy(task->u.scan.scan);
            break;
        case ZOOM_TASK_PACKAGE:
            ZOOM_package_destroy(task->u.package);
            break;
        case ZOOM_TASK_SORT:
            resultset_destroy(task->u.sort.resultset);
            ZOOM_query_destroy(task->u.sort.q);
            break;
        default:
            assert(0);
        }
        xfree(task);

        if (!c->tasks)
        {
            ZOOM_Event event = ZOOM_Event_create(ZOOM_EVENT_END);
            ZOOM_connection_put_event(c, event);
        }
    }
}

void ZOOM_connection_remove_tasks(ZOOM_connection c)
{
    while (c->tasks)
        ZOOM_connection_remove_task(c);
}

static void odr_wrbuf_write(ODR o, void *handle, int type,
                            const char *buf, int len)
{
    WRBUF w = (WRBUF) handle;
    wrbuf_write(w, buf, len);
}

ZOOM_API(ZOOM_connection)
    ZOOM_connection_create(ZOOM_options options)
{
    ZOOM_connection c = (ZOOM_connection) xmalloc(sizeof(*c));

    initlog();

    c->log_api = log_api0;
    c->log_details = log_details0;

    yaz_log(c->log_api, "%p ZOOM_connection_create", c);

    c->proto = PROTO_Z3950;
    c->cs = 0;
    ZOOM_connection_set_mask(c, 0);
    c->reconnect_ok = 0;
    c->state = STATE_IDLE;
    c->addinfo = 0;
    c->diagset = 0;
    ZOOM_set_error(c, ZOOM_ERROR_NONE, 0);
    c->buf_in = 0;
    c->len_in = 0;
    c->buf_out = 0;
    c->len_out = 0;
    c->resultsets = 0;

    c->options = ZOOM_options_create_with_parent(options);

    c->host_port = 0;
    c->connect_auth = 0;
    c->session_key = 0;
    c->target_key = 0;
    c->proxy = 0;
    c->tproxy = 0;
    c->proxy_mode = 0;

    c->charset = c->lang = 0;

    c->cookie_out = 0;
    c->cookie_in = 0;
    c->client_IP = 0;
    c->tasks = 0;

    c->user = 0;
    c->group = 0;
    c->password = 0;
    c->url_authentication = 0;

    c->maximum_record_size = 0;
    c->preferred_message_size = 0;

    c->odr_in = odr_createmem(ODR_DECODE);
    c->odr_out = odr_createmem(ODR_ENCODE);
    c->odr_print = 0;
    c->odr_save = 0;

    c->async = 0;
    c->check_cert = 0;
    c->support_named_resultsets = 0;
    c->last_event = ZOOM_EVENT_NONE;
    c->cert_used = 0;
    c->init_other_info = 0;
    c->request_sent = 0;

    c->m_queue_front = 0;
    c->m_queue_back = 0;

    c->sru_version = 0;
    c->sru_version_option = 0;
    c->sru_mode = zoom_sru_soap;
    c->no_redirects = 0;
    c->cookies = 0;
    c->location = 0;
    c->peer_url = 0;
    c->saveAPDU_wrbuf = 0;

    ZOOM_memcached_init(c);
    return c;
}

ZOOM_API(void) ZOOM_connection_save_apdu_wrbuf(ZOOM_connection c, WRBUF w)
{
    if (c->odr_save)
    {
        odr_destroy(c->odr_save);
        c->odr_save = 0;
    }
    if (w)
    {
        c->odr_save = odr_createmem(ODR_PRINT);
        odr_set_stream(c->odr_save, w, odr_wrbuf_write, 0);
    }
}

/* set database names. Take local databases (if set); otherwise
   take databases given in ZURL (if set); otherwise use Default */
char **ZOOM_connection_get_databases(ZOOM_connection con, ZOOM_options options,
                                     int *num, ODR odr)
{
    char **databaseNames;
    const char *cp = ZOOM_options_get(options, "databaseName");

    if ((!cp || !*cp) && con->host_port)
        cs_get_host_args(con->host_port, &cp);
    if (!cp || !*cp)
        cp = "Default";
    nmem_strsplit(odr_getmem(odr), "+", cp,  &databaseNames, num);
    return databaseNames;
}

ZOOM_API(ZOOM_connection)
    ZOOM_connection_new(const char *host, int portnum)
{
    ZOOM_connection c = ZOOM_connection_create(0);

    ZOOM_connection_connect(c, host, portnum);
    return c;
}

static zoom_sru_mode get_sru_mode_from_string(const char *s)
{
    if (!s || !*s)
        return zoom_sru_soap;
    if (!yaz_matchstr(s, "soap"))
        return zoom_sru_soap;
    else if (!yaz_matchstr(s, "get"))
        return zoom_sru_get;
    else if (!yaz_matchstr(s, "post"))
        return zoom_sru_post;
    else if (!yaz_matchstr(s, "solr"))
        return zoom_sru_solr;
    return zoom_sru_error;
}

/* Sets the options that are given as name=value, in front of host, such as
   user=admin,password=secret,tcp:localhost:9999
   Returns the part of host that follows them */
static const char *set_host_options(ZOOM_connection c, const char *host)
{
    while (1)
    {
        size_t len = strcspn(host, ",:");
        size_t name_len = strcspn(host, "=,");

        /* a host without a scheme may have a comma in its path or query */
        if (host[len] != ',' || strcspn(host, "/?#") < name_len)
            return host;
        if (host[name_len] == '=')
        {
            char *name = xstrndup(host, len);

            name[name_len] = '\0';
            ZOOM_connection_option_set(c, name, name + name_len + 1);
            xfree(name);
        }
        host += len + 1;
    }
}

static int has_scheme(const char *host)
{
    static const char *schemes[] = {
        "tcp:", "ssl:", "unix:", "http:", "https:", "connect:", 0
    };

    for (int i = 0; schemes[i]; i++)
        if (!yaz_strncasecmp(host, schemes[i], strlen(schemes[i])))
            return 1;
    return strstr(host, "://") != 0;
}

/* Sets host_port, connect_auth and sru_mode, and the options in host */
static void set_host(ZOOM_connection c, const char *host, int portnum)
{
    WRBUF w = wrbuf_alloc(); /* host may be the value of an option */
    const char *sru;

    wrbuf_puts(w, host);
    if (portnum)
        wrbuf_printf(w, ":%d", portnum);
    host = set_host_options(c, wrbuf_cstr(w));

    sru = ZOOM_options_get(c->options, "sru");
    c->sru_mode = get_sru_mode_from_string(sru);

    xfree(c->host_port);
    if (sru && *sru && !has_scheme(host))
    {
        c->host_port = xmalloc(strlen(host) + 8);
        strcpy(c->host_port, "http://");
        strcat(c->host_port, host);
    }
    else
        c->host_port = xstrdup(host);
    wrbuf_destroy(w);

    /*
     * The login in connect:user:password@proxy,target is for the
     * CONNECT proxy only. Like user and password above, it is not
     * kept in host_port, which is also the address in diagnostics
     * and the value of option host. do_connect_host puts it back for
     * cs_create_host2, which takes it up to the first '@'.
     */
    xfree(c->connect_auth);
    c->connect_auth = 0;
    if (!yaz_strncasecmp(c->host_port, "connect:", 8))
    {
        char *auth = c->host_port + 8;
        char *cp = auth + strcspn(auth, "@,");
        if (*cp == '@')
        {
            c->connect_auth = xstrndup(auth, cp - auth);
            memmove(auth, cp + 1, strlen(cp + 1) + 1);
        }
    }
}

static void key_puts(WRBUF w, const char *s)
{
    wrbuf_printf(w, "%ld:", s ? (long) strlen(s) : 0L);
    if (s)
        wrbuf_puts(w, s);
}

/* Returns what a session depends on when connecting to logical_url: target,
   proxy, login, TLS and what else is sent in Init. An empty value is the
   same as none */
WRBUF ZOOM_connection_session_key(ZOOM_connection c, const char *logical_url)
{
    WRBUF w = wrbuf_alloc();

    key_puts(w, logical_url);
    key_puts(w, c->connect_auth);
    key_puts(w, c->proxy);
    key_puts(w, c->tproxy);
    key_puts(w, c->group);
    key_puts(w, c->user);
    key_puts(w, c->password);
    key_puts(w, c->cookie_out);
    key_puts(w, c->client_IP);
    key_puts(w, c->charset);
    key_puts(w, c->lang);
    key_puts(w, ZOOM_options_get(c->options, "cert_fname"));
    key_puts(w, ZOOM_options_get(c->options, "cafile"));
    key_puts(w, ZOOM_options_get(c->options, "implementationId"));
    key_puts(w, ZOOM_options_get(c->options, "implementationName"));
    key_puts(w, ZOOM_options_get(c->options, "implementationVersion"));
    ZOOM_key_other_info(w, c);
    wrbuf_printf(w, "%d;%d;%d;%d", c->check_cert, c->url_authentication,
                 c->maximum_record_size, c->preferred_message_size);
    return w;
}

static void drop_target_set(ZOOM_resultset r)
{
    if (r->live_set >= 2)
        r->live_set = 3;
}

/* The result sets are no longer on the target. Records that we have can
   still be used */
static void drop_target_sets(ZOOM_connection c)
{
    for (ZOOM_resultset r = c->resultsets; r; r = r->next)
        drop_target_set(r);
    /* result sets that are released, but still have tasks */
    for (ZOOM_task task = c->tasks; task; task = task->next)
    {
        if (task->which == ZOOM_TASK_SEARCH)
            drop_target_set(task->u.search.resultset);
        else if (task->which == ZOOM_TASK_SORT)
            drop_target_set(task->u.sort.resultset);
    }
}

/* With SRU, a search is sent for each retrieval. Do not send those of old
   result sets if the target, login or the like is not the same any more */
static void check_target_changed(ZOOM_connection c)
{
    WRBUF key = ZOOM_connection_session_key(c, c->host_port);

    if (c->target_key
        && strcmp(wrbuf_cstr(key), wrbuf_cstr(c->target_key)))
        drop_target_sets(c);
    wrbuf_destroy(c->target_key);
    c->target_key = key;
}

/* Returns 1 if there is a session, and a new connect would only give
   another one like it */
static int has_session(ZOOM_connection c)
{
    WRBUF key;
    int same;

    /* If we wait for something, such as the response for a task that is now
       removed, it must not be taken for the response of the next request */
    if (!c->cs || ZOOM_connection_get_mask(c) || !c->session_key)
        return 0;
    key = ZOOM_connection_session_key(c, c->host_port);
    same = !strcmp(wrbuf_cstr(key), wrbuf_cstr(c->session_key));
    wrbuf_destroy(key);
    return same;
}

ZOOM_API(void)
    ZOOM_connection_connect(ZOOM_connection c,
                            const char *host, int portnum)
{
    initlog();

    yaz_log(c->log_api, "%p ZOOM_connection_connect host=%s portnum=%d",
            c, host ? host : "null", portnum);

    ZOOM_set_error(c, ZOOM_ERROR_NONE, 0);
    ZOOM_connection_remove_tasks(c);

    /* The host may have options, so this comes before they are read */
    if (host)
        set_host(c, host, portnum);

    xfree(c->proxy);
    c->proxy = 0;
    const char *val = ZOOM_options_get(c->options, "proxy");
    if (val && *val)
    {
        yaz_log(c->log_details, "%p ZOOM_connection_connect proxy=%s", c, val);
        c->proxy = xstrdup(val);
    }

    xfree(c->tproxy);
    c->tproxy = 0;
    val = ZOOM_options_get(c->options, "tproxy");
    if (val && *val)
    {
        yaz_log(c->log_details, "%p ZOOM_connection_connect tproxy=%s", c, val);
        c->tproxy = xstrdup(val);
    }

    xfree(c->charset);
    c->charset = 0;
    val = ZOOM_options_get(c->options, "charset");
    if (val && *val)
    {
        yaz_log(c->log_details, "%p ZOOM_connection_connect charset=%s", c, val);
        c->charset = xstrdup(val);
    }

    xfree(c->lang);
    val = ZOOM_options_get(c->options, "lang");
    if (val && *val)
    {
        yaz_log(c->log_details, "%p ZOOM_connection_connect lang=%s", c, val);
        c->lang = xstrdup(val);
    }
    else
        c->lang = 0;

    /* offer what the application has set, not the version of a response */
    ZOOM_options_set(c->options, "sru_version", c->sru_version_option);
    xfree(c->sru_version);
    val = ZOOM_options_get(c->options, "sru_version");
    c->sru_version = xstrdup(val ? val : "1.2");

    ZOOM_options_set(c->options, "host", c->host_port);

    xfree(c->cookie_out);
    c->cookie_out = 0;
    val = ZOOM_options_get(c->options, "cookie");
    if (val && *val)
    {
        yaz_log(c->log_details, "%p ZOOM_connection_connect cookie=%s", c, val);
        c->cookie_out = xstrdup(val);
    }

    xfree(c->client_IP);
    c->client_IP = 0;
    val = ZOOM_options_get(c->options, "clientIP");
    if (val && *val)
    {
        yaz_log(c->log_details, "%p ZOOM_connection_connect clientIP=%s",
                c, val);
        c->client_IP = xstrdup(val);
    }

    xfree(c->group);
    c->group = 0;
    val = ZOOM_options_get(c->options, "group");
    if (val && *val)
        c->group = xstrdup(val);

    xfree(c->user);
    c->user = 0;
    val = ZOOM_options_get(c->options, "user");
    if (val && *val)
        c->user = xstrdup(val);

    xfree(c->password);
    c->password = 0;
    val = ZOOM_options_get(c->options, "password");
    if (!val)
        val = ZOOM_options_get(c->options, "pass");
    if (val && *val)
        c->password = xstrdup(val);

    val = ZOOM_options_get(c->options, "authenticationMode");
    if (val && !strcmp(val, "url"))
        c->url_authentication = 1;
    else
        c->url_authentication = 0;

    c->maximum_record_size =
        ZOOM_options_get_int(c->options, "maximumRecordSize", 64*1024*1024);
    c->preferred_message_size =
        ZOOM_options_get_int(c->options, "preferredMessageSize", 64*1024*1024);

    c->async = ZOOM_options_get_bool(c->options, "async", 0);
    c->check_cert = ZOOM_options_get_bool(c->options, "check_cert", 0);

    check_target_changed(c);
    if (c->sru_mode != zoom_sru_error && has_session(c))
    {
        yaz_log(c->log_details, "%p ZOOM_connection_connect reconnect ok", c);
        c->reconnect_ok = 1;
        return;
    }
    yaz_log(c->log_details, "%p ZOOM_connection_connect connect", c);
    ZOOM_connection_close(c);
    c->proto = PROTO_Z3950; /* until connected */
    c->no_redirects = 0;
    c->reconnect_ok = 0;

    yaz_cookies_destroy(c->cookies);
    c->cookies = yaz_cookies_create();

    if (ZOOM_memcached_configure(c))
    {
        ZOOM_connection_remove_tasks(c);
        return;
    }
    if (c->sru_mode == zoom_sru_error)
    {
        ZOOM_set_error(c, ZOOM_ERROR_UNSUPPORTED_PROTOCOL,
                       ZOOM_options_get(c->options, "sru"));
        ZOOM_connection_remove_tasks(c);
        return;
    }

    if (c->odr_print)
        odr_destroy(c->odr_print);
    c->odr_print = 0;
    val = ZOOM_options_get(c->options, "apdufile");
    if (val)
    {
        c->odr_print = odr_createmem(ODR_PRINT);
        if (strcmp(val, "-"))
        {
            FILE *f = fopen(val, "a");
            if (!f)
            {
                WRBUF w = wrbuf_alloc();
                wrbuf_printf(w, "fopen: %s", val);
                ZOOM_set_error(c, ZOOM_ERROR_INTERNAL, wrbuf_cstr(w));
                wrbuf_destroy(w);
                return;
            }
            odr_setprint(c->odr_print, f);
        }
    }
    else if (ZOOM_options_get_bool(c->options, "apdulog", 0))
    {
        c->odr_print = odr_createmem(ODR_PRINT);
        odr_setprint_log(c->odr_print);
    }

    yaz_log(c->log_details, "%p ZOOM_connection_connect async=%d", c, c->async);
    ZOOM_connection_add_task(c, ZOOM_TASK_CONNECT);

    if (!c->async)
    {
        while (ZOOM_event(1, &c))
            ;
    }
}

/* removes result set from its connection */
static void resultset_unlink(ZOOM_resultset r)
{
    if (r->connection)
    {
        /* remove ourselves from the resultsets in connection */
        ZOOM_resultset *rp = &r->connection->resultsets;
        while (1)
        {
            assert(*rp);   /* we must be in this list!! */
            if (*rp == r)
            {   /* OK, we're here - take us out of it */
                *rp = (*rp)->next;
                break;
            }
            rp = &(*rp)->next;
        }
        r->connection = 0;
    }
}

ZOOM_API(void) ZOOM_resultset_release(ZOOM_resultset r)
{
    resultset_unlink(r);
    /* The options may now be used by another thread. That also goes for a
       result set whose connection was destroyed before this */
    if (!r->old_options)
        r->old_options = ZOOM_options_detach(r->options);
}

ZOOM_API(void)
    ZOOM_connection_destroy(ZOOM_connection c)
{
    if (!c)
        return;
    yaz_log(c->log_api, "%p ZOOM_connection_destroy", c);

    ZOOM_memcached_destroy(c);
    if (c->cs)
        cs_close(c->cs);

    for (ZOOM_resultset r = c->resultsets; r; r = r->next)
        r->connection = 0;

    xfree(c->buf_in);
    xfree(c->addinfo);
    xfree(c->diagset);
    odr_destroy(c->odr_in);
    odr_destroy(c->odr_out);
    if (c->odr_save)
        odr_destroy(c->odr_save);
    if (c->odr_print)
        odr_destroy(c->odr_print);
    ZOOM_options_destroy(c->options);
    ZOOM_connection_remove_tasks(c);
    ZOOM_connection_remove_events(c);
    wrbuf_destroy(c->init_other_info);
    xfree(c->host_port);
    xfree(c->connect_auth);
    wrbuf_destroy(c->session_key);
    wrbuf_destroy(c->target_key);
    xfree(c->proxy);
    xfree(c->tproxy);
    xfree(c->charset);
    xfree(c->lang);
    xfree(c->cookie_out);
    xfree(c->cookie_in);
    xfree(c->client_IP);
    xfree(c->user);
    xfree(c->group);
    xfree(c->password);
    xfree(c->sru_version);
    xfree(c->sru_version_option);
    xfree(c->location);
    xfree(c->peer_url);
    yaz_cookies_destroy(c->cookies);
    wrbuf_destroy(c->saveAPDU_wrbuf);
    xfree(c);
}

void ZOOM_resultset_addref(ZOOM_resultset r)
{
    if (r)
    {
        yaz_mutex_enter(r->mutex);
        (r->refcount)++;
        yaz_log(log_details0, "%p ZOOM_resultset_addref count=%d",
                r, r->refcount);
        yaz_mutex_leave(r->mutex);
    }
}

static int g_resultsets = 0;
static YAZ_MUTEX g_resultset_mutex = 0;

/* TODO We need to initialize this before running threaded:
 * call resultset_use(0)  */

static int resultset_use(int delta) {
    if (g_resultset_mutex == 0)
        yaz_mutex_create(&g_resultset_mutex);
    yaz_mutex_enter(g_resultset_mutex);
    g_resultsets += delta;
    int resultset_count = g_resultsets;
    yaz_mutex_leave(g_resultset_mutex);
    return resultset_count;
}

int resultsets_count(void) {
    return resultset_use(0);
}

ZOOM_resultset ZOOM_resultset_create(void)
{
    ZOOM_resultset r = (ZOOM_resultset) xmalloc(sizeof(*r));

    initlog();

    yaz_log(log_details0, "%p ZOOM_resultset_create", r);
    r->refcount = 1;
    r->size = 0;
    r->odr = odr_createmem(ODR_DECODE);
    r->record_odr = odr_createmem(ODR_DECODE);
    r->piggyback = 1;
    r->setname = 0;
    r->step = 0;
    r->record_hash = (ZOOM_record_cache *)
        odr_malloc(r->odr, RECORD_HASH_SIZE * sizeof(*r->record_hash));
    for (int i = 0; i<RECORD_HASH_SIZE; i++)
        r->record_hash[i] = 0;
    r->record_hash_size = RECORD_HASH_SIZE;
    r->record_hash_count = 0;
    r->r_sort_spec = 0;
    r->query = 0;
    r->connection = 0;
    r->options = 0;
    r->old_options = 0;
    r->databaseNames = 0;
    r->num_databaseNames = 0;
    r->req_facets = 0;
    r->res_facets = 0;
    r->num_res_facets = 0;
    r->facets_names = 0;
    r->mutex = 0;
    yaz_mutex_create(&r->mutex);
    resultset_use(1);
    r->mc_key = 0;
    r->mc_contents = 0;
    r->hitcount_pending = 0;
    r->hitcount_oi = 0;
    r->hitcount_precision = 0;
    r->live_set = 0;
    return r;
}

ZOOM_API(ZOOM_resultset)
    ZOOM_connection_search_pqf(ZOOM_connection c, const char *q)
{
    ZOOM_query s = ZOOM_query_create();

    ZOOM_query_prefix(s, q);

    ZOOM_resultset r = ZOOM_connection_search(c, s);
    ZOOM_query_destroy(s);
    return r;
}

ZOOM_API(ZOOM_resultset)
    ZOOM_connection_search(ZOOM_connection c, ZOOM_query q)
{
    ZOOM_resultset r = ZOOM_resultset_create();
    int start, count;
    const char *syntax, *elementSetName, *schema;
    yaz_log(c->log_api, "%p ZOOM_connection_search set %p query %p", c, r, q);
    /* The requests are sent later and, with SRU, a search is sent for each
       retrieval. The application may use q for another search before that */
    r->query = ZOOM_query_snapshot(q);
    /* to be sent when the search response arrives */
    r->r_sort_spec = ZOOM_query_get_sortspec(r->query);

    r->options = ZOOM_options_create_with_parent(c->options);

    r->req_facets = odr_strdup_null(r->odr,
                                    ZOOM_options_get(r->options, "facets"));
    start = ZOOM_options_get_int(r->options, "start", 0);
    count = ZOOM_options_get_int(r->options, "count", 0);
    {
        /* If "presentChunk" is defined use that; otherwise "step" */
        const char *cp = ZOOM_options_get(r->options, "presentChunk");
        r->step = ZOOM_options_get_int(r->options,
                                       (cp != 0 ? "presentChunk": "step"), 0);
    }
    r->piggyback = ZOOM_options_get_bool(r->options, "piggyback", 1);
    r->setname = odr_strdup_null(r->odr,
                                 ZOOM_options_get(r->options, "setname"));
    r->databaseNames = ZOOM_connection_get_databases(c, c->options,
                                                     &r->num_databaseNames,
                                                     r->odr);
    r->connection = c;
    r->next = c->resultsets;
    c->resultsets = r;

    ZOOM_memcached_resultset(r);

    if (c->host_port && c->proto == PROTO_HTTP)
    {
        if (!c->cs)
        {
            yaz_log(c->log_details, "ZOOM_connection_search: no comstack");
            ZOOM_connection_add_task(c, ZOOM_TASK_CONNECT);
        }
        else
        {
            yaz_log(c->log_details, "ZOOM_connection_search: reconnect");
            c->reconnect_ok = 1;
        }
    }

    ZOOM_task task = ZOOM_connection_add_task(c, ZOOM_TASK_SEARCH);
    task->u.search.resultset = r;
    task->u.search.start = start;
    task->u.search.count = count;

    syntax = ZOOM_options_get(r->options, "preferredRecordSyntax");
    task->u.search.syntax = syntax ? xstrdup(syntax) : 0;
    elementSetName = ZOOM_options_get(r->options, "elementSetName");
    task->u.search.elementSetName = elementSetName ?
        xstrdup(elementSetName) : 0;
    schema = ZOOM_options_get(r->options, "schema");
    task->u.search.schema = schema ? xstrdup(schema) : 0;

    ZOOM_resultset_addref(r);

    if (!c->async)
    {
        while (ZOOM_event(1, &c))
            ;
    }
    return r;
}

ZOOM_API(void)
    ZOOM_resultset_sort(ZOOM_resultset r,
                         const char *sort_type, const char *sort_spec)
{
    (void) ZOOM_resultset_sort1(r, sort_type, sort_spec);
}

ZOOM_API(int)
    ZOOM_resultset_sort1(ZOOM_resultset r,
                         const char *sort_type, const char *sort_spec)
{
    ZOOM_connection c = r->connection;

    ZOOM_query newq = ZOOM_query_create();
    if (ZOOM_query_sortby(newq, sort_spec) < 0)
    {
        ZOOM_query_destroy(newq);
        return -1;
    }
    if (!c)
    {
        ZOOM_query_destroy(newq);
        return 0;
    }

    yaz_log(c->log_api, "%p ZOOM_resultset_sort r=%p sort_type=%s sort_spec=%s",
            r, r, sort_type, sort_spec);

    if (c->host_port && c->proto == PROTO_HTTP)
    {
        if (!c->cs)
        {
            yaz_log(c->log_details, "%p ZOOM_resultset_sort: no comstack", r);
            ZOOM_connection_add_task(c, ZOOM_TASK_CONNECT);
        }
        else
        {
            yaz_log(c->log_details, "%p ZOOM_resultset_sort: prepare reconnect",
                    r);
            c->reconnect_ok = 1;
        }
    }

    ZOOM_task task = ZOOM_connection_add_task(c, ZOOM_TASK_SORT);
    task->u.sort.resultset = r;
    task->u.sort.q = newq;

    ZOOM_resultset_addref(r);

    if (!c->async)
    {
        while (ZOOM_event(1, &c))
            ;
    }

    return 0;
}

ZOOM_API(void)
    ZOOM_resultset_destroy(ZOOM_resultset r)
{
    resultset_destroy(r);
}

static void resultset_destroy(ZOOM_resultset r)
{
    if (!r)
        return;
    yaz_mutex_enter(r->mutex);
    (r->refcount)--;
    yaz_log(log_details0, "%p ZOOM_resultset_destroy r=%p count=%d",
            r, r, r->refcount);
    if (r->refcount == 0)
    {
        yaz_mutex_leave(r->mutex);

        yaz_log(log_details0, "%p ZOOM_connection resultset_destroy: Deleting resultset (%p) ", r->connection, r);
        ZOOM_resultset_cache_reset(r);
        resultset_unlink(r);
        ZOOM_query_destroy(r->query);
        ZOOM_options_destroy(r->options);
        ZOOM_options_destroy(r->old_options);
        odr_destroy(r->odr);
        odr_destroy(r->record_odr);
        yaz_mutex_destroy(&r->mutex);
        wrbuf_destroy(r->mc_key);
        wrbuf_destroy(r->mc_contents);
        resultset_use(-1);
        xfree(r);
    }
    else
        yaz_mutex_leave(r->mutex);
}

ZOOM_API(size_t)
    ZOOM_resultset_size(ZOOM_resultset r)
{
    return r->size;
}

int ZOOM_test_reconnect(ZOOM_connection c)
{
    /* without a task there is nothing to run again on a new connection */
    if (!c->reconnect_ok || !c->tasks)
        return 0;
    ZOOM_connection_close(c);
    c->reconnect_ok = 0;
    c->tasks->running = 0;
    ZOOM_connection_insert_task(c, ZOOM_TASK_CONNECT);

    ZOOM_Event event = ZOOM_Event_create(ZOOM_EVENT_CONNECT);
    ZOOM_connection_put_event(c, event);

    return 1;
}

static void ZOOM_resultset_retrieve(ZOOM_resultset r,
                                    int force_sync, Odr_int start, Odr_int count)
{
    const char *syntax, *elementSetName;

    if (!r)
        return;
    yaz_log(log_details0, "%p ZOOM_resultset_retrieve force_sync=%d start=" ODR_INT_PRINTF
            " count=" ODR_INT_PRINTF, r, force_sync, start, count);
    ZOOM_connection c = r->connection;
    if (!c)
        return;

    if (c->host_port && c->proto == PROTO_HTTP)
    {
        if (!c->cs)
        {
            yaz_log(log_details0, "%p ZOOM_resultset_retrieve: no comstack", r);
            ZOOM_connection_add_task(c, ZOOM_TASK_CONNECT);
        }
        else
        {
            yaz_log(log_details0, "%p ZOOM_resultset_retrieve: prepare "
                    "reconnect", r);
            c->reconnect_ok = 1;
        }
    }
    ZOOM_task task = ZOOM_connection_add_task(c, ZOOM_TASK_SEARCH);
    task->u.search.resultset = r;
    task->u.search.start = start;
    task->u.search.count = count;

    syntax = ZOOM_options_get(r->options, "preferredRecordSyntax");
    task->u.search.syntax = syntax ? xstrdup(syntax) : 0;
    elementSetName = ZOOM_options_get(r->options, "elementSetName");
    task->u.search.elementSetName = elementSetName
        ? xstrdup(elementSetName) : 0;

    const char *cp = ZOOM_options_get(r->options, "schema");
    task->u.search.schema = cp ? xstrdup(cp) : 0;

    ZOOM_resultset_addref(r);

    if (!r->connection->async || force_sync)
        while (r->connection && ZOOM_event(1, &r->connection))
            ;
}

ZOOM_API(void)
    ZOOM_resultset_records(ZOOM_resultset r, ZOOM_record *recs,
                           size_t start, size_t count)
{
    int force_present = 0;

    if (!r)
        return ;
    yaz_log(log_api0, "%p ZOOM_resultset_records r=%p start=%ld count=%ld",
            r, r, (long) start, (long) count);
    if (count && recs)
        force_present = 1;
    ZOOM_resultset_retrieve(r, force_present, start, count);
    if (force_present)
    {
        for (size_t i = 0; i< count; i++)
            recs[i] = ZOOM_resultset_record_immediate(r, i+start);
    }
}

ZOOM_API(size_t)
    ZOOM_resultset_facets_size(ZOOM_resultset r)
{
    return r->num_res_facets;
}

ZOOM_API(ZOOM_facet_field)
    ZOOM_resultset_get_facet_field(ZOOM_resultset r, const char *name)
{
    int num = r->num_res_facets;
    ZOOM_facet_field *facets = r->res_facets;
    for (int i = 0; i < num; i++)
        if (!strcmp(facets[i]->facet_name, name))
            return facets[i];
    return 0;
}

ZOOM_API(ZOOM_facet_field)
    ZOOM_resultset_get_facet_field_by_index(ZOOM_resultset r, int idx)
{
    int num = r->num_res_facets;
    ZOOM_facet_field *facets = r->res_facets;
    if (idx >= 0 && idx < num)
        return facets[idx];
    return 0;
}

ZOOM_API(ZOOM_facet_field *)
    ZOOM_resultset_facets(ZOOM_resultset r)
{
    return r->res_facets;
}

ZOOM_API(const char**)
    ZOOM_resultset_facets_names(ZOOM_resultset r)
{
    return (const char **) r->facets_names;
}

ZOOM_API(const char*)
    ZOOM_facet_field_name(ZOOM_facet_field field)
{
    return field->facet_name;
}

ZOOM_API(size_t)
    ZOOM_facet_field_term_count(ZOOM_facet_field field)
{
    return field->num_terms;
}


ZOOM_API(const char*)
    ZOOM_facet_field_get_term(ZOOM_facet_field field, size_t idx, int *freq)
{
    if (idx >= field->num_terms)
    {
        *freq = 0;
        return 0;
    }
    *freq = odr_int_to_int(field->facet_terms[idx].frequency);
    return field->facet_terms[idx].term;
}

static void get_cert(ZOOM_connection c)
{
    char *cert_buf;
    int cert_len;

    if (cs_get_peer_certificate_x509(c->cs, &cert_buf, &cert_len))
    {
        ZOOM_connection_option_setl(c, "sslPeerCert",
                                    cert_buf, cert_len);
        xfree(cert_buf);
    }
}

static zoom_ret do_connect_host(ZOOM_connection c,
                                const char *logical_url);

static zoom_ret do_connect(ZOOM_connection c)
{
    xfree(c->location);
    c->location = 0;
    return do_connect_host(c, c->host_port);
}

/* skips the CONNECT wrapper (connect:proxy,) of a logical URL, if any */
static const char *http_url_of(const char *logical_url)
{
    const char *comma;

    if (!yaz_strncasecmp(logical_url, "connect:", 8)
        && (comma = strchr(logical_url + 8, ',')))
        return comma + 1;
    return logical_url;
}

/* Returns 1 if the configured host is HTTP. Unlike c->proto, this is known
   before the connection is made */
int ZOOM_connection_is_http(ZOOM_connection c)
{
    const char *host;
    CS_TYPE t;
    enum oid_proto proto = PROTO_Z3950;
    char *connect_host = 0;

    if (c->host_port)
        (void) cs_parse_host(c->host_port, &host, &t, &proto, &connect_host);
    xfree(connect_host);
    return proto == PROTO_HTTP;
}

/* Records the URL that we connect to. Cookies are stored without origin,
   so they are dropped unless the new URL has the origin of the previous
   one: what one server set must not be sent to another. This includes
   returning from a redirect target to the configured host. */
static void set_peer_url(ZOOM_connection c, const char *logical_url)
{
    char *peer_url = xstrdup(logical_url);

    if (!c->peer_url
        || !yaz_http_same_origin(http_url_of(c->peer_url),
                                 http_url_of(peer_url)))
        yaz_cookies_reset(c->cookies);
    xfree(c->peer_url);
    c->peer_url = peer_url;
}

/* Waits for what the transport needs to complete the connect */
static void set_connect_mask(ZOOM_connection c)
{
    int mask = 0;

    if (c->cs->io_pending & CS_WANT_EXCEPT)
        mask += ZOOM_SELECT_EXCEPT;
    if (c->cs->io_pending & CS_WANT_WRITE)
        mask += ZOOM_SELECT_WRITE;
    if (c->cs->io_pending & CS_WANT_READ)
        mask += ZOOM_SELECT_READ;
    ZOOM_connection_set_mask(c, mask);
}

static zoom_ret do_connect_host(ZOOM_connection c, const char *logical_url)
{
    set_peer_url(c, logical_url);

    if (c->cs)
        cs_close(c->cs);
    wrbuf_destroy(c->session_key);
    c->session_key = ZOOM_connection_session_key(c, logical_url);

    int flags = CS_FLAGS_DNS_NO_BLOCK;
    if (c->check_cert)
        flags |= CS_FLAGS_CHECK_CERT;

    WRBUF w_auth = 0;
    if (c->connect_auth && !yaz_strncasecmp(logical_url, "connect:", 8))
    {
        /* host_port, or a redirect of it: through the same CONNECT proxy */
        w_auth = wrbuf_alloc();
        wrbuf_puts(w_auth, "connect:");
        wrbuf_puts(w_auth, c->connect_auth);
        wrbuf_puts(w_auth, "@");
        wrbuf_puts(w_auth, logical_url + 8);
    }
    void *add;
    c->cs = cs_create_host2(w_auth ? wrbuf_cstr(w_auth) : logical_url,
                            flags, &add,
                            c->tproxy ? c->tproxy : c->proxy,
                            &c->proxy_mode);
    wrbuf_destroy(w_auth);
    if (!c->proxy)
        c->proxy_mode = 0;

    /* the previous host may have used another protocol */
    if (c->cs)
        c->proto = PROTO_Z3950;
    if (c->cs && c->cs->protocol == PROTO_HTTP)
    {
#if YAZ_HAVE_XML2
        c->proto = PROTO_HTTP;
#else
        ZOOM_set_error(c, ZOOM_ERROR_UNSUPPORTED_PROTOCOL, "SRW");
        ZOOM_connection_close(c);
        return zoom_complete;
#endif
    }
    if (c->cs)
    {
        const char *cert_fname = ZOOM_options_get(c->options, "cert_fname");
        const char *cafile = ZOOM_options_get(c->options, "cafile");

        c->cert_used = cert_fname && *cert_fname;
        if (cert_fname)
            cs_set_ssl_certificate_file(c->cs, cert_fname);
        if (cafile && *cafile)
            cs_set_ssl_cafile(c->cs, cafile);

        int ret = cs_connect(c->cs, add);
        if (ret == 0)
        {
            ZOOM_Event event = ZOOM_Event_create(ZOOM_EVENT_CONNECT);
            ZOOM_connection_put_event(c, event);
            get_cert(c);
            if (c->proto == PROTO_Z3950)
                ZOOM_connection_Z3950_send_init(c);
            else
            {
                /* no init request for SRW .. */
                assert(c->tasks->which == ZOOM_TASK_CONNECT);
                ZOOM_connection_remove_task(c);
                ZOOM_connection_set_mask(c, 0);

                if (c->cs && c->location)
                    send_HTTP_redirect(c, c->location);
                else
                    ZOOM_connection_exec_task(c);
            }
            c->state = STATE_ESTABLISHED;
            return zoom_pending;
        }
        else if (ret > 0)
        {
            set_connect_mask(c);
            c->state = STATE_CONNECTING;
            return zoom_pending;
        }
    }
    c->state = STATE_IDLE;
    wrbuf_destroy(c->session_key);
    c->session_key = 0;
    ZOOM_set_error(c, ZOOM_ERROR_CONNECT, logical_url);
    return zoom_complete;
}

/* returns 1 if PDU was sent OK (still pending )
   0 if PDU was not sent OK (nothing to wait for)
*/

ZOOM_API(ZOOM_record)
    ZOOM_resultset_record_immediate(ZOOM_resultset s,size_t pos)
{
    const char *syntax =
        ZOOM_options_get(s->options, "preferredRecordSyntax");
    const char *elementSetName =
        ZOOM_options_get(s->options, "elementSetName");
    const char *schema =
        ZOOM_options_get(s->options, "schema");
    ZOOM_connection c = s->connection;

    /* Drop records from the cache if login or options have changed since. Not
       if the search is already sent: as without a cache, the set is then
       made with what was sent, and its response is still to come */
    if (c && s->live_set <= 1
        && !(c->tasks && c->tasks->running
             && c->tasks->which == ZOOM_TASK_SEARCH
             && c->tasks->u.search.resultset == s))
        ZOOM_memcached_revalidate(c, s);
    return ZOOM_record_cache_lookup_i(s, pos, syntax, elementSetName, schema);
}

ZOOM_API(ZOOM_record)
    ZOOM_resultset_record(ZOOM_resultset r, size_t pos)
{
    ZOOM_record rec = ZOOM_resultset_record_immediate(r, pos);

    if (!rec)
    {
        /*
         * MIKE: I think force_sync should always be zero, but I don't
         * want to make this change until I get the go-ahead from
         * Adam, in case something depends on the old synchronous
         * behaviour.
         */
        int force_sync = 1;
        if (getenv("ZOOM_RECORD_NO_FORCE_SYNC")) force_sync = 0;
        ZOOM_resultset_retrieve(r, force_sync, pos, 1);
        rec = ZOOM_resultset_record_immediate(r, pos);
    }
    return rec;
}

ZOOM_API(ZOOM_scanset)
    ZOOM_connection_scan(ZOOM_connection c, const char *start)
{
    ZOOM_query q = ZOOM_query_create();

    ZOOM_query_prefix(q, start);

    ZOOM_scanset s = ZOOM_connection_scan1(c, q);
    ZOOM_query_destroy(q);
    return s;

}

ZOOM_API(ZOOM_scanset)
    ZOOM_connection_scan1(ZOOM_connection c, ZOOM_query q)
{
    ZOOM_scanset scan = 0;
    Z_Query *z_query = ZOOM_query_get_Z_Query(q);

    if (!z_query)
        return 0;
    scan = (ZOOM_scanset) xmalloc(sizeof(*scan));
    scan->connection = c;
    scan->odr = odr_createmem(ODR_DECODE);
    scan->options = ZOOM_options_create_with_parent(c->options);
    scan->refcount = 1;
    scan->scan_response = 0;
    scan->srw_scan_response = 0;

    scan->query = ZOOM_query_snapshot(q);
    scan->databaseNames = ZOOM_connection_get_databases(c, c->options,
                                            &scan->num_databaseNames,
                                            scan->odr);

    if (1)
    {
        ZOOM_task task = ZOOM_connection_add_task(c, ZOOM_TASK_SCAN);
        task->u.scan.scan = scan;

        (scan->refcount)++;
        if (!c->async)
        {
            while (ZOOM_event(1, &c))
                ;
        }
    }
    return scan;
}

ZOOM_API(void)
    ZOOM_scanset_destroy(ZOOM_scanset scan)
{
    if (!scan)
        return;
    (scan->refcount)--;
    if (scan->refcount == 0)
    {
        ZOOM_query_destroy(scan->query);

        odr_destroy(scan->odr);

        ZOOM_options_destroy(scan->options);
        xfree(scan);
    }
}

static zoom_ret send_package(ZOOM_connection c)
{
    yaz_log(c->log_details, "%p send_package", c);
    if (!c->tasks)
        return zoom_complete;
    assert (c->tasks->which == ZOOM_TASK_PACKAGE);
    ZOOM_package p = c->tasks->u.package;

    /* send from the buffer of the connection, like all other requests.
       The package may be destroyed or sent again while a partial write
       is pending, so its buffer must not be used for I/O */
    if (!p->buf_out || odr_write(c->odr_out, p->buf_out, p->len_out) < 0)
    {
        ZOOM_set_error(c, ZOOM_ERROR_ENCODE, 0);
        odr_reset(c->odr_out);
        return zoom_complete;
    }
    c->request_sent = Z_APDU_extendedServicesRequest;
    c->buf_out = odr_getbuf(c->odr_out, &c->len_out, 0);
    odr_reset(c->odr_out);

    ZOOM_Event event = ZOOM_Event_create(ZOOM_EVENT_SEND_APDU);
    ZOOM_connection_put_event(c, event);

    return ZOOM_send_buf(c);
}

ZOOM_API(size_t)
    ZOOM_scanset_size(ZOOM_scanset scan)
{
    if (!scan)
        return 0;

    if (scan->scan_response && scan->scan_response->entries)
        return scan->scan_response->entries->num_entries;
    else if (scan->srw_scan_response)
        return scan->srw_scan_response->num_terms;
    return 0;
}

static void ZOOM_scanset_term_x(ZOOM_scanset scan, size_t pos,
                                size_t *occ,
                                const char **value_term, size_t *value_len,
                                const char **disp_term, size_t *disp_len)
{
    size_t noent = ZOOM_scanset_size(scan);

    *value_term = 0;
    *value_len = 0;

    *disp_term = 0;
    *disp_len = 0;

    *occ = 0;
    if (pos >= noent)
        return;
    if (scan->scan_response)
    {
        Z_ScanResponse *res = scan->scan_response;
        if (res->entries->entries[pos]->which == Z_Entry_termInfo)
        {
            Z_TermInfo *t = res->entries->entries[pos]->u.termInfo;

            /* Term is a CHOICE: only use the alternatives that hold text */
            if (t->term->which == Z_Term_general)
            {
                *value_term = (const char *) t->term->u.general->buf;
                *value_len = t->term->u.general->len;
            }
            else if (t->term->which == Z_Term_characterString)
            {
                *value_term = t->term->u.characterString;
                *value_len = strlen(*value_term);
            }
            if (t->displayTerm)
            {
                *disp_term = t->displayTerm;
                *disp_len = strlen(*disp_term);
            }
            else
            {
                *disp_term = *value_term;
                *disp_len = *value_len;
            }
            *occ = t->globalOccurrences ? *t->globalOccurrences : 0;
        }
    }
    if (scan->srw_scan_response)
    {
        Z_SRW_scanResponse *res = scan->srw_scan_response;
        Z_SRW_scanTerm *t = res->terms + pos;
        if (t)
        {
            *value_term = t->value;
            if (*value_term)
                *value_len = strlen(*value_term);

            if (t->displayTerm)
                *disp_term = t->displayTerm;
            else
                *disp_term = t->value;
            if (*disp_term)
                *disp_len = strlen(*disp_term);
            *occ = t->numberOfRecords ? *t->numberOfRecords : 0;
        }
    }
}

ZOOM_API(const char *)
    ZOOM_scanset_term(ZOOM_scanset scan, size_t pos,
                      size_t *occ, size_t *len)
{
    const char *value_term = 0;
    size_t value_len = 0;
    const char *disp_term = 0;
    size_t disp_len = 0;

    ZOOM_scanset_term_x(scan, pos, occ, &value_term, &value_len,
                        &disp_term, &disp_len);

    *len = value_len;
    return value_term;
}

ZOOM_API(const char *)
    ZOOM_scanset_display_term(ZOOM_scanset scan, size_t pos,
                              size_t *occ, size_t *len)
{
    const char *value_term = 0;
    size_t value_len = 0;
    const char *disp_term = 0;
    size_t disp_len = 0;

    ZOOM_scanset_term_x(scan, pos, occ, &value_term, &value_len,
                        &disp_term, &disp_len);

    *len = disp_len;
    return disp_term;
}

ZOOM_API(const char *)
    ZOOM_scanset_option_get(ZOOM_scanset scan, const char *key)
{
    return ZOOM_options_get(scan->options, key);
}

ZOOM_API(void)
    ZOOM_scanset_option_set(ZOOM_scanset scan, const char *key,
                            const char *val)
{
    ZOOM_options_set(scan->options, key, val);
}


ZOOM_API(ZOOM_package)
    ZOOM_connection_package(ZOOM_connection c, ZOOM_options options)
{
    ZOOM_package p = (ZOOM_package) xmalloc(sizeof(*p));

    p->connection = c;
    p->odr_out = odr_createmem(ODR_ENCODE);
    p->options = ZOOM_options_create_with_parent2(options, c->options);
    p->refcount = 1;
    p->buf_out = 0;
    p->len_out = 0;
    return p;
}

ZOOM_API(void)
    ZOOM_package_destroy(ZOOM_package p)
{
    if (!p)
        return;
    (p->refcount)--;
    if (p->refcount == 0)
    {
        odr_destroy(p->odr_out);
        xfree(p->buf_out);

        ZOOM_options_destroy(p->options);
        xfree(p);
    }
}

ZOOM_API(const char *)
    ZOOM_package_option_get(ZOOM_package p, const char *key)
{
    return ZOOM_options_get(p->options, key);
}

ZOOM_API(const char *)
    ZOOM_package_option_getl(ZOOM_package p, const char *key, int *lenp)
{
    return ZOOM_options_getl(p->options, key, lenp);
}

ZOOM_API(void)
    ZOOM_package_option_set(ZOOM_package p, const char *key,
                            const char *val)
{
    ZOOM_options_set(p->options, key, val);
}

ZOOM_API(void)
    ZOOM_package_option_setl(ZOOM_package p, const char *key,
                             const char *val, int len)
{
    ZOOM_options_setl(p->options, key, val, len);
}

ZOOM_API(int)
    ZOOM_connection_exec_task(ZOOM_connection c)
{
    ZOOM_task task = c->tasks;
    zoom_ret ret = zoom_complete;

    if (!task)
        return 0;
    yaz_log(c->log_details, "%p ZOOM_connection_exec_task type=%d run=%d",
            c, task->which, task->running);
    /* The error may be about something else than the running task, such as a
       query that could not be parsed. Keep a task that waits for a response.
       Otherwise, the next task would get that response */
    if (c->error != ZOOM_ERROR_NONE
        && !(task->running && ZOOM_connection_get_mask(c)))
    {
        yaz_log(c->log_details, "%p ZOOM_connection_exec_task "
                "removing tasks because of error = %d", c, c->error);
        ZOOM_connection_remove_tasks(c);
        return 0;
    }
    if (task->running)
    {
        yaz_log(c->log_details, "%p ZOOM_connection_exec_task "
                "task already running", c);
        return 0;
    }
    task->running = 1;
    ret = zoom_complete;
    if (task->which == ZOOM_TASK_SORT
        && task->u.sort.resultset->live_set != 2)
    {
        /* The search was not answered by the target (task removed after an
           error, or hit count taken from memcached/redis), or a later
           search has replaced the set, so the target has no such set. The
           set may still be searched later, so leave the sort order that
           belongs to its query alone */
        ZOOM_set_dset_error(c, YAZ_BIB1_SPECIFIED_RESULT_SET_DOES_NOT_EXIST,
                            "Bib-1", 0, 0);
    }
    else if (c->cs || task->which == ZOOM_TASK_CONNECT)
    {
        switch (task->which)
        {
        case ZOOM_TASK_SEARCH:
            if (c->proto == PROTO_HTTP)
                ret = ZOOM_connection_srw_send_search(c);
            else
                ret = ZOOM_connection_Z3950_search(c);
            break;
        case ZOOM_TASK_CONNECT:
            ret = do_connect(c);
            break;
        case ZOOM_TASK_SCAN:
            if (c->proto == PROTO_HTTP)
                ret = ZOOM_connection_srw_send_scan(c);
            else
                ret = ZOOM_connection_Z3950_send_scan(c);
            break;
        case ZOOM_TASK_PACKAGE:
            ret = send_package(c);
            break;
        case ZOOM_TASK_SORT:
            /* Not before now, as the records are kept if the set can not be
               sorted. The shared cache has the records in the order of the
               query */
            ZOOM_resultset_cache_reset(task->u.sort.resultset);
            ZOOM_memcached_detach(task->u.sort.resultset);
            c->tasks->u.sort.resultset->r_sort_spec =
                ZOOM_query_get_sortspec(c->tasks->u.sort.q);
            ret = send_Z3950_sort(c, c->tasks->u.sort.resultset);
            break;
        }
    }
    else
    {
        yaz_log(c->log_details, "%p ZOOM_connection_exec_task "
                "remove tasks because no connection exist", c);
        ZOOM_connection_remove_tasks(c);
    }
    if (ret == zoom_complete)
    {
        yaz_log(c->log_details, "%p ZOOM_connection_exec_task "
                "task removed (complete)", c);
        ZOOM_connection_remove_task(c);
        return 0;
    }
    yaz_log(c->log_details, "%p ZOOM_connection_exec_task "
            "task pending", c);
    return 1;
}


static zoom_ret send_HTTP_redirect(ZOOM_connection c, const char *uri)
{
    Z_GDU *gdu = z_get_HTTP_Request_uri(c->odr_out, uri, 0, c->proxy_mode);

    gdu->u.HTTP_Request->method = odr_strdup(c->odr_out, "GET");
    z_HTTP_header_add(c->odr_out, &gdu->u.HTTP_Request->headers, "Accept",
                      "text/xml");
    /* Cookies are only sent here, and a client certificate may be in use
       since now. The response may depend on that, so do not share it. What is
       shared is then not the result of a redirect, so it is right for
       sessions with cookies as well */
    if (c->tasks && c->tasks->which == ZOOM_TASK_SEARCH)
        ZOOM_memcached_detach(c->tasks->u.search.resultset);
    yaz_cookies_request(c->cookies, c->odr_out, gdu->u.HTTP_Request);
    if (c->user && c->password)
    {
        z_HTTP_header_add_basic_auth(c->odr_out, &gdu->u.HTTP_Request->headers,
                                     c->user, c->password);
    }
    xfree(c->location);
    c->location = 0;
    zoom_ret ret = ZOOM_send_GDU(c, gdu);
    if (ret == zoom_complete)
    {
        /* nothing was sent and error is set. The callers do not pass this
           on to ZOOM_connection_exec_task, so end the redirect and the
           task here rather than leave the new connection open without
           a request */
        c->no_redirects = 0;
        ZOOM_connection_close(c);
        ZOOM_connection_remove_task(c);
    }
    return ret;
}


zoom_ret ZOOM_send_GDU(ZOOM_connection c, Z_GDU *gdu)
{
    int r = z_GDU(c->odr_out, &gdu, 0, 0);
    if (!r)
    {
        ZOOM_set_error(c, ZOOM_ERROR_ENCODE, 0);
        odr_reset(c->odr_out);
        return zoom_complete;
    }
    if (c->odr_print)
    {
        z_GDU(c->odr_print, &gdu, 0, 0);
        odr_reset(c->odr_print);
    }
    if (c->odr_save)
    {
        z_GDU(c->odr_save, &gdu, 0, 0);
        odr_reset(c->odr_save);
    }
    c->buf_out = odr_getbuf(c->odr_out, &c->len_out, 0);
    odr_reset(c->odr_out);

    ZOOM_Event event = ZOOM_Event_create(ZOOM_EVENT_SEND_APDU);
    ZOOM_connection_put_event(c, event);

    return ZOOM_send_buf(c);
}

void ZOOM_set_HTTP_error(ZOOM_connection c, int error,
                         const char *addinfo, const char *addinfo2)
{
    ZOOM_set_dset_error(c, error, "HTTP", addinfo, addinfo2);
}

#if YAZ_HAVE_XML2
static void handle_http(ZOOM_connection c, Z_HTTP_Response *hres)
{
    zoom_ret cret = zoom_complete;
    int ret = -1;
    char *addinfo = 0;
    const char *connection_head = z_HTTP_header_lookup(hres->headers,
                                                       "Connection");
    int must_close = 0;
    const char *location;

    ZOOM_connection_set_mask(c, 0);
    yaz_log(c->log_details, "%p handle_http", c);
    if (!strcmp(hres->version, "1.0"))
    {
        /* HTTP 1.0: only if Keep-Alive we stay alive.. */
        if (!connection_head || strcmp(connection_head, "Keep-Alive"))
             must_close = 1;
    }
    else
    {
        /* HTTP 1.1: only if no close we stay alive.. */
        if (connection_head && !strcmp(connection_head, "close"))
             must_close = 1;
    }
    yaz_cookies_response(c->cookies, hres);
    if ((hres->code == 301 || hres->code == 302) && c->sru_mode == zoom_sru_get
        && (location = z_HTTP_header_lookup(hres->headers, "Location")))
    {
        c->no_redirects++;
        if (c->no_redirects > 10)
        {
            ZOOM_set_HTTP_error(c, hres->code, 0, 0);
            c->no_redirects = 0;
            ZOOM_connection_close(c);
        }
        else
        {
            /* since redirect may change host we just reconnect. A smarter
               implementation might check whether it's the same server */

            int host_change = 0;
            int same_origin = 0;
            /* the response is from peer_url, which is not host_port if
               we are already following a redirect */
            location = yaz_check_http_redirect(c->odr_in, c->peer_url,
                                               location, &host_change,
                                               &same_origin);
            if (!location
                || ((c->user || c->password
                     || ZOOM_options_get(c->options, "cert_fname")
                     || !yaz_cookies_is_empty(c->cookies))
                    && !same_origin))
            {
                ZOOM_set_HTTP_error(c, hres->code,
                                   location ?
                                   "Cross-origin authenticated redirect refused" :
                                   "Invalid HTTP redirect target",
                                   0);
                c->no_redirects = 0;
                ZOOM_connection_close(c);
                ZOOM_connection_remove_task(c);
                return;
            }
            xfree(c->location);
            c->location = xstrdup(location);
            do_connect_host(c, location);
            return;
        }
    }
    else
    {
        ret = ZOOM_handle_sru(c, hres, &cret, &addinfo);
        if (ret == 0)
        {
            if (c->no_redirects) /* end of redirect. change hosts again */
                must_close = 1; /* and reconnect for what is still pending */
        }
        c->no_redirects = 0;
    }
    if (ret)
    {
        if (hres->code != 200)
            ZOOM_set_HTTP_error(c, hres->code, 0, 0);
        else
        {
            yaz_log(c->log_details, "set error... addinfo=%s", addinfo ?
                    addinfo : "NULL");
            ZOOM_set_error(c, ZOOM_ERROR_DECODE, addinfo);
        }
        ZOOM_connection_close(c);
    }
    if (cret == zoom_complete)
    {
        yaz_log(c->log_details, "removing tasks in handle_http");
        ZOOM_connection_remove_task(c);
    }
    if (must_close)
    {
        ZOOM_connection_close(c);
        if (c->tasks)
        {
            c->tasks->running = 0;
            ZOOM_connection_insert_task(c, ZOOM_TASK_CONNECT);
            c->reconnect_ok = 0;
        }
    }
    else
        c->reconnect_ok = 1; /* if the server closes anyway */
}
#endif

static int do_read(ZOOM_connection c)
{
    ZOOM_Event event = ZOOM_Event_create(ZOOM_EVENT_RECV_DATA);
    ZOOM_connection_put_event(c, event);

    int r = cs_get(c->cs, &c->buf_in, &c->len_in);
    yaz_log(c->log_details, "%p do_read r=%d", c, r);
    if (r == 1)
        return 0;
    if (r < 0 && (c->cs->cerrno == CSPROTERR || c->cs->cerrno == CSBUFSIZE))
    {
        char msg[100];
        yaz_snprintf(msg, sizeof(msg), "%s: %s",
                     c->host_port, cs_errmsg(cs_errno(c->cs)));
        ZOOM_set_error(c, ZOOM_ERROR_DECODE, msg);
        ZOOM_connection_close(c);
    }
    else if (r <= 0)
    {
        if (!ZOOM_test_reconnect(c))
        {
            ZOOM_set_error(c, ZOOM_ERROR_CONNECTION_LOST, c->host_port);
            ZOOM_connection_close(c);
        }
    }
    else
    {
        Z_GDU *gdu;

        odr_reset(c->odr_in);
        odr_setbuf(c->odr_in, c->buf_in, r, 0);
        ZOOM_Event event = ZOOM_Event_create(ZOOM_EVENT_RECV_APDU);
        ZOOM_connection_put_event(c, event);

        if (!z_GDU(c->odr_in, &gdu, 0, 0))
        {
            /* even on failures we try to re-connect (HTTP) */
            if (!ZOOM_test_reconnect(c))
            {
                int x;
                int err = odr_geterrorx(c->odr_in, &x);
                char msg[100];
                const char *element = odr_getelement(c->odr_in);
                yaz_snprintf(msg, sizeof(msg),
                             "ODR code %d:%d element=%s offset=%d",
                             err, x, element ? element : "<unknown>",
                             odr_offset(c->odr_in));
                ZOOM_set_error(c, ZOOM_ERROR_DECODE, msg);
                if (c->log_api)
                    odr_dumpBER_log(c->buf_in, r);
                ZOOM_connection_close(c);
            }
        }
        else
        {
            if (c->odr_print)
            {
                z_GDU(c->odr_print, &gdu, 0, 0);
                odr_reset(c->odr_print);
            }
            if (c->odr_save)
            {
                z_GDU(c->odr_save, &gdu, 0, 0);
                odr_reset(c->odr_save);
            }
            if (gdu->which == Z_GDU_Z3950)
                ZOOM_handle_Z3950_apdu(c, gdu->u.z3950);
#if YAZ_HAVE_XML2
            else if (gdu->which == Z_GDU_HTTP_Response
                     && c->proto == PROTO_HTTP)
                handle_http(c, gdu->u.HTTP_Response);
#endif
            else
            {
                /* HTTP is only expected if we sent HTTP (SRU, Solr) */
                ZOOM_set_error(c, ZOOM_ERROR_DECODE,
                               "unexpected HTTP message");
                ZOOM_connection_close(c);
            }
        }
    }
    return 1;
}

static zoom_ret do_write_ex(ZOOM_connection c, char *buf_out, int len_out)
{
    int r;

    ZOOM_Event event = ZOOM_Event_create(ZOOM_EVENT_SEND_DATA);
    ZOOM_connection_put_event(c, event);

    yaz_log(c->log_details, "%p do_write_ex len=%d", c, len_out);
    if ((r = cs_put(c->cs, buf_out, len_out)) < 0)
    {
        yaz_log(c->log_details, "%p do_write_ex write failed", c);
        if (ZOOM_test_reconnect(c))
        {
            return zoom_pending;
        }
        if (c->state == STATE_CONNECTING)
            ZOOM_set_error(c, ZOOM_ERROR_CONNECT, c->host_port);
        else
            ZOOM_set_error(c, ZOOM_ERROR_CONNECTION_LOST, c->host_port);
        ZOOM_connection_close(c);
        return zoom_complete;
    }
    else if (r == 1)
    {
        int mask = ZOOM_SELECT_EXCEPT;
        if (c->cs->io_pending & CS_WANT_WRITE)
            mask += ZOOM_SELECT_WRITE;
        if (c->cs->io_pending & CS_WANT_READ)
            mask += ZOOM_SELECT_READ;
        ZOOM_connection_set_mask(c, mask);
        yaz_log(c->log_details, "%p do_write_ex write incomplete mask=%d",
                c, c->mask);
    }
    else
    {
        ZOOM_connection_set_mask(c, ZOOM_SELECT_READ|ZOOM_SELECT_EXCEPT);
        yaz_log(c->log_details, "%p do_write_ex write complete mask=%d",
                c, c->mask);
    }
    return zoom_pending;
}

zoom_ret ZOOM_send_buf(ZOOM_connection c)
{
    return do_write_ex(c, c->buf_out, c->len_out);
}


ZOOM_API(const char *)
    ZOOM_connection_option_get(ZOOM_connection c, const char *key)
{
    if (!strcmp(key, "APDU"))
    {
        return c->saveAPDU_wrbuf ? wrbuf_cstr(c->saveAPDU_wrbuf) : "";
    }
    else
        return ZOOM_options_get(c->options, key);
}

ZOOM_API(const char *)
    ZOOM_connection_option_getl(ZOOM_connection c, const char *key, int *lenp)
{
    if (!strcmp(key, "APDU"))
    {
        if (c->saveAPDU_wrbuf)
        {
            size_t len = wrbuf_len(c->saveAPDU_wrbuf);
            *lenp = len > INT_MAX ? INT_MAX : (int) len;
            return wrbuf_cstr(c->saveAPDU_wrbuf);
        }
        else
        {
            *lenp = 0;
            return "";
        }
    }
    else
        return ZOOM_options_getl(c->options, key, lenp);
}

/* Keeps sru_version as set by the application, for the next connect. The
   option itself is replaced by the version of an SRU response */
static void keep_sru_version(ZOOM_connection c, const char *key,
                             const char *val)
{
    if (!strcmp(key, "sru_version"))
    {
        xfree(c->sru_version_option);
        c->sru_version_option =
            val ? xstrdup(ZOOM_options_get(c->options, key)) : 0;
    }
}

ZOOM_API(void)
    ZOOM_connection_option_set(ZOOM_connection c, const char *key,
                               const char *val)
{
    if (!strcmp(key, "saveAPDU"))
    {
        if (val && strcmp(val, "0"))
        {
            if (!c->saveAPDU_wrbuf)
                c->saveAPDU_wrbuf = wrbuf_alloc();
            else
                wrbuf_rewind(c->saveAPDU_wrbuf);
        }
        else
        {
            wrbuf_destroy(c->saveAPDU_wrbuf);
            c->saveAPDU_wrbuf = 0;
        }
        ZOOM_connection_save_apdu_wrbuf(c, c->saveAPDU_wrbuf);
    }
    else
    {
        ZOOM_options_set(c->options, key, val);
        keep_sru_version(c, key, val);
    }
}

ZOOM_API(void)
    ZOOM_connection_option_setl(ZOOM_connection c, const char *key,
                                const char *val, int len)
{
    ZOOM_options_setl(c->options, key, val, len);
    keep_sru_version(c, key, val);
}

ZOOM_API(const char *)
    ZOOM_resultset_option_get(ZOOM_resultset r, const char *key)
{
    return ZOOM_options_get(r->options, key);
}

ZOOM_API(void)
    ZOOM_resultset_option_set(ZOOM_resultset r, const char *key,
                              const char *val)
{
    ZOOM_options_set(r->options, key, val);
}


ZOOM_API(int)
    ZOOM_connection_errcode(ZOOM_connection c)
{
    return ZOOM_connection_error(c, 0, 0);
}

ZOOM_API(const char *)
    ZOOM_connection_errmsg(ZOOM_connection c)
{
    const char *msg;
    ZOOM_connection_error(c, &msg, 0);
    return msg;
}

ZOOM_API(const char *)
    ZOOM_connection_addinfo(ZOOM_connection c)
{
    const char *addinfo;
    ZOOM_connection_error(c, 0, &addinfo);
    return addinfo;
}

ZOOM_API(const char *)
    ZOOM_connection_diagset(ZOOM_connection c)
{
    const char *diagset;
    ZOOM_connection_error_x(c, 0, 0, &diagset);
    return diagset;
}

ZOOM_API(const char *)
    ZOOM_diag_str(int error)
{
    switch (error)
    {
    case ZOOM_ERROR_NONE:
        return "No error";
    case ZOOM_ERROR_CONNECT:
        return "Connect failed";
    case ZOOM_ERROR_MEMORY:
        return "Out of memory";
    case ZOOM_ERROR_ENCODE:
        return "Encoding failed";
    case ZOOM_ERROR_DECODE:
        return "Decoding failed";
    case ZOOM_ERROR_CONNECTION_LOST:
        return "Connection lost";
    case ZOOM_ERROR_INIT:
        return "Init rejected";
    case ZOOM_ERROR_INTERNAL:
        return "Internal failure";
    case ZOOM_ERROR_TIMEOUT:
        return "Timeout";
    case ZOOM_ERROR_UNSUPPORTED_PROTOCOL:
        return "Unsupported protocol";
    case ZOOM_ERROR_UNSUPPORTED_QUERY:
        return "Unsupported query type";
    case ZOOM_ERROR_INVALID_QUERY:
        return "Invalid query";
    case ZOOM_ERROR_CQL_PARSE:
        return "CQL parsing error";
    case ZOOM_ERROR_CQL_TRANSFORM:
        return "CQL transformation error";
    case ZOOM_ERROR_CCL_CONFIG:
        return "CCL configuration error";
    case ZOOM_ERROR_CCL_PARSE:
        return "CCL parsing error";
    case ZOOM_ERROR_ES_INVALID_ACTION:
        return "Extended Service. invalid action";
    case ZOOM_ERROR_ES_INVALID_VERSION:
        return "Extended Service. invalid version";
    case ZOOM_ERROR_ES_INVALID_SYNTAX:
        return "Extended Service. invalid syntax";
    case ZOOM_ERROR_MEMCACHED:
        return "Memcached";
    default:
        return diagbib1_str(error);
    }
}

ZOOM_API(int)
    ZOOM_connection_error_x(ZOOM_connection c, const char **cp,
                            const char **addinfo, const char **diagset)
{
    int error = c->error;
    if (cp)
    {
        if (!c->diagset || !strcmp(c->diagset, "ZOOM"))
            *cp = ZOOM_diag_str(error);
        else if (!strcmp(c->diagset, "HTTP"))
            *cp = z_HTTP_errmsg(c->error);
        else if (!strcmp(c->diagset, "Bib-1"))
            *cp = ZOOM_diag_str(error);
        else if (!strcmp(c->diagset, "info:srw/diagnostic/1"))
            *cp = yaz_diag_srw_str(c->error);
        else
            *cp = "Unknown error and diagnostic set";
    }
    if (addinfo)
        *addinfo = c->addinfo ? c->addinfo : "";
    if (diagset)
        *diagset = c->diagset ? c->diagset : "";
    return c->error;
}

ZOOM_API(int)
    ZOOM_connection_error(ZOOM_connection c, const char **cp,
                          const char **addinfo)
{
    return ZOOM_connection_error_x(c, cp, addinfo, 0);
}

static void ZOOM_connection_do_io(ZOOM_connection c, int mask)
{
    ZOOM_Event event = 0;
    int r = cs_look(c->cs);
    yaz_log(c->log_details, "%p ZOOM_connection_do_io mask=%d cs_look=%d",
            c, mask, r);

    if (r == CS_NONE)
    {
        event = ZOOM_Event_create(ZOOM_EVENT_CONNECT);
        ZOOM_set_error(c, ZOOM_ERROR_CONNECT, c->host_port);
        ZOOM_connection_close(c);
        ZOOM_connection_put_event(c, event);
    }
    else if (r == CS_CONNECT)
    {
        int ret = cs_rcvconnect(c->cs);
        yaz_log(c->log_details, "%p ZOOM_connection_do_io "
                "cs_rcvconnect returned %d", c, ret);
        if (ret == 1)
        {
            set_connect_mask(c);
            event = ZOOM_Event_create(ZOOM_EVENT_CONNECT);
            ZOOM_connection_put_event(c, event);
        }
        else if (ret == 0)
        {
            event = ZOOM_Event_create(ZOOM_EVENT_CONNECT);
            ZOOM_connection_put_event(c, event);
            get_cert(c);
            if (c->proto == PROTO_Z3950)
                ZOOM_connection_Z3950_send_init(c);
            else
            {
                /* no init request for SRW .. */
                if (!c->tasks || c->tasks->which == ZOOM_TASK_CONNECT)
                {
                    ZOOM_connection_remove_task(c);
                    ZOOM_connection_set_mask(c, 0);
                }
                if (c->cs && c->location)
                    send_HTTP_redirect(c, c->location);
                else
                    ZOOM_connection_exec_task(c);
            }
            if (c->cs && cs_look(c->cs) == CS_DATA)
                c->state = STATE_ESTABLISHED;
        }
        else
        {
            ZOOM_set_error(c, ZOOM_ERROR_CONNECT, c->host_port);
            ZOOM_connection_close(c);
        }
    }
    else
    {
        if (mask & ZOOM_SELECT_EXCEPT)
        {
            if (!ZOOM_test_reconnect(c))
            {
                ZOOM_set_error(c, ZOOM_ERROR_CONNECTION_LOST, c->host_port);
                ZOOM_connection_close(c);
            }
            return;
        }
        /* a pending request is sent in full before any response is read */
        if (c->mask & ZOOM_SELECT_WRITE)
            ZOOM_send_buf(c);
        else if (mask & ZOOM_SELECT_READ)
            do_read(c);
    }
}

ZOOM_API(int)
    ZOOM_connection_last_event(ZOOM_connection cs)
{
    if (!cs)
        return ZOOM_EVENT_NONE;
    return cs->last_event;
}


ZOOM_API(int) ZOOM_connection_fire_event_timeout(ZOOM_connection c)
{
    if (c->mask)
    {
        ZOOM_Event event = ZOOM_Event_create(ZOOM_EVENT_TIMEOUT);
        /* timeout and this connection was waiting */
        ZOOM_set_error(c, ZOOM_ERROR_TIMEOUT, 0);
        ZOOM_connection_close(c);
        ZOOM_connection_put_event(c, event);
    }
    return 0;
}

ZOOM_API(int)
    ZOOM_connection_process(ZOOM_connection c)
{
    if (!c)
        return 0;

    ZOOM_Event event = ZOOM_connection_get_event(c);
    if (event)
    {
        ZOOM_Event_destroy(event);
        return 1;
    }
    ZOOM_connection_exec_task(c);
    event = ZOOM_connection_get_event(c);
    if (event)
    {
        ZOOM_Event_destroy(event);
        return 1;
    }
    return 0;
}

ZOOM_API(int)
    ZOOM_event_nonblock(int no, ZOOM_connection *cs)
{
    yaz_log(log_details0, "ZOOM_process_event(no=%d,cs=%p)", no, cs);

    for (int i = 0; i<no; i++)
    {
        ZOOM_connection c = cs[i];

        if (c && ZOOM_connection_process(c))
            return i+1;
    }
    return 0;
}

ZOOM_API(int) ZOOM_connection_fire_event_socket(ZOOM_connection c, int mask)
{
    if (c->mask && mask)
        ZOOM_connection_do_io(c, mask);
    return 0;
}

ZOOM_API(int) ZOOM_connection_get_socket(ZOOM_connection c)
{
    if (c->cs)
        return cs_fileno(c->cs);
    return -1;
}

ZOOM_API(int) ZOOM_connection_set_mask(ZOOM_connection c, int mask)
{
    c->mask = mask;
    if (!c->cs)
        return -1;
    return 0;
}

ZOOM_API(int) ZOOM_connection_get_mask(ZOOM_connection c)
{
    if (c->cs)
        return c->mask;
    return 0;
}

ZOOM_API(int) ZOOM_connection_get_timeout(ZOOM_connection c)
{
    return ZOOM_options_get_int(c->options, "timeout", 30);
}

ZOOM_API(void) ZOOM_connection_close(ZOOM_connection c)
{
    if (c->cs)
    {
        cs_close(c->cs);
        if (c->proto == PROTO_Z3950) /* the sets belong to the session */
            drop_target_sets(c);
    }
    c->cs = 0;
    /* a redirect that was not followed must not be sent on a later connect */
    xfree(c->location);
    c->location = 0;
    ZOOM_connection_set_mask(c, 0);
    c->state = STATE_IDLE;
    wrbuf_destroy(c->session_key);
    c->session_key = 0;
    c->cert_used = 0;
    wrbuf_destroy(c->init_other_info);
    c->init_other_info = 0;
    c->request_sent = 0;
}

/*
 * Local variables:
 * c-basic-offset: 4
 * c-file-style: "Stroustrup"
 * indent-tabs-mode: nil
 * End:
 * vim: shiftwidth=4 tabstop=8 expandtab
 */

