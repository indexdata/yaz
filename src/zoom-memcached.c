/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
/**
 * \file zoom-memcached.c
 * \brief Implements query/record caching using memcached
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <assert.h>
#include <string.h>
#include <errno.h>
#include "zoom-p.h"

#include <yaz/yaz-util.h>
#include <yaz/copy_types.h>
#include <yaz/xmalloc.h>
#include <yaz/log.h>
#include <yaz/diagbib1.h>
#include <yaz/snprintf.h>

void ZOOM_memcached_init(ZOOM_connection c)
{
#if HAVE_LIBMEMCACHED
    c->mc_st = 0;
#endif
#if HAVE_HIREDIS
    c->redis_c = 0;
#endif
    c->expire_search = 600;
    c->expire_record = 1200;
}

void ZOOM_memcached_destroy(ZOOM_connection c)
{
#if HAVE_LIBMEMCACHED
    if (c->mc_st)
        memcached_free(c->mc_st);
#endif
#if HAVE_HIREDIS
    if (c->redis_c)
        redisFree(c->redis_c);
#endif
}

#if HAVE_LIBMEMCACHED
static memcached_st *create_memcached(const char *conf,
                                      int *expire_search, int *expire_record)
{
    char **darray;
    int i, num;
    memcached_st *mc = memcached_create(0);
    NMEM nmem = nmem_create();
    memcached_return_t rc;

    nmem_strsplit_blank(nmem, conf, &darray, &num);
    for (i = 0; mc && i < num; i++)
    {
        if (!yaz_strncasecmp(darray[i], "--SERVER=", 9))
        {
            char *host = darray[i] + 9;
            char *port = strchr(host, ':');
            char *weight = strstr(host, "/?");
            if (port)
                *port++ = '\0';
            if (weight)
            {
                *weight = '\0';
                weight += 2;
            }
            rc = memcached_server_add(mc, host, port ? atoi(port) : 11211);
            yaz_log(YLOG_LOG, "memcached_server_add host=%s rc=%u %s",
                    host, (unsigned) rc, memcached_strerror(mc, rc));
            if (rc != MEMCACHED_SUCCESS)
            {
                memcached_free(mc);
                mc = 0;
            }
        }
        else if (!yaz_strncasecmp(darray[i], "--EXPIRE=", 9))
        {
            *expire_search = atoi(darray[i] + 9);
            *expire_record = 600 + *expire_search;
        }
        else
        {
            /* bad directive */
            memcached_free(mc);
            mc = 0;
        }
    }
    nmem_destroy(nmem);
    return mc;
}
#endif

#if HAVE_HIREDIS
static redisContext *create_redis(const char *conf,
                                  int *expire_search, int *expire_record)
{
    char **darray;
    int i, num;
    NMEM nmem = nmem_create();
    redisContext *context = 0;

    nmem_strsplit_blank(nmem, conf, &darray, &num);
    for (i = 0; i < num; i++)
    {
        if (!yaz_strncasecmp(darray[i], "--SERVER=", 9))
        {
            struct timeval timeout = { 1, 500000 }; /* 1.5 seconds */
            char *host = darray[i] + 9;
            char *port = strchr(host, ':');
            if (port)
                *port++ = '\0';
            context = redisConnectWithTimeout(host,
                                              port ? atoi(port) : 6379,
                                              timeout);
        }
        else if (!yaz_strncasecmp(darray[i], "--EXPIRE=", 9))
        {
            *expire_search = atoi(darray[i] + 9);
            *expire_record = 600 + *expire_search;
        }
    }
    nmem_destroy(nmem);
    return context;
}
#endif

int ZOOM_memcached_configure(ZOOM_connection c)
{
#if HAVE_HIREDIS
    if (c->redis_c)
    {
        redisFree(c->redis_c);
        c->redis_c = 0;
    }
#endif
#if HAVE_LIBMEMCACHED
    if (c->mc_st)
    {
        memcached_free(c->mc_st);
        c->mc_st = 0;
    }
#endif

    const char *val = ZOOM_options_get(c->options, "redis");
    if (val && *val)
    {
#if HAVE_HIREDIS
        c->redis_c = create_redis(val,
                                  &c->expire_search, &c->expire_record);
        if (c->redis_c == 0 || c->redis_c->err)
        {
            ZOOM_set_error(c, ZOOM_ERROR_MEMCACHED,
                           "could not create redis");
            return -1;
        }
        return 0; /* don't bother with memcached if redis is enabled */
#else
        ZOOM_set_error(c, ZOOM_ERROR_MEMCACHED, "not enabled");
        return -1;
#endif
    }
    val = ZOOM_options_get(c->options, "memcached");
    if (val && *val)
    {
#if HAVE_LIBMEMCACHED
        c->mc_st = create_memcached(val, &c->expire_search, &c->expire_record);
        if (!c->mc_st)
        {
            ZOOM_set_error(c, ZOOM_ERROR_MEMCACHED,
                           "could not create memcached");
            return -1;
        }
        memcached_behavior_set(c->mc_st, MEMCACHED_BEHAVIOR_BINARY_PROTOCOL, 1);
#else
        ZOOM_set_error(c, ZOOM_ERROR_MEMCACHED, "not enabled");
        return -1;
#endif
    }
    return 0;
}

/* adds a value to the cache key. With the length, one value can not be
   mistaken for part of another, nor an empty value for one that is unset */
static void key_puts(WRBUF w, const char *v)
{
    if (v)
    {
        wrbuf_printf(w, "%ld:", (long) strlen(v));
        wrbuf_puts(w, v);
    }
    wrbuf_puts(w, ";");
}

/* adds the other information, as in otherInfo_attach */
void ZOOM_key_other_info(WRBUF w, ZOOM_connection c)
{
    int i;

    for (i = 0; i < 200; i++)
    {
        char name[20];
        const char *v;

        yaz_snprintf(name, sizeof(name), "otherInfo%d", i);
        v = ZOOM_options_get(c->options, name);
        if (!v)
            break;
        key_puts(w, v);
    }
    wrbuf_puts(w, ";");
}

/* Called when Init is sent. Its other information may select the target or
   the client's identity for the whole session */
void ZOOM_memcached_init_sent(ZOOM_connection c)
{
    if (!c->init_other_info)
        c->init_other_info = wrbuf_alloc();
    wrbuf_rewind(c->init_other_info);
    ZOOM_key_other_info(c->init_other_info, c);
}

/* A query override can hide a set reference. An override of startRecord, or
   start for Solr, changes the position of records stored under the requested
   offsets. */
static int overrides_search(const char *args)
{
    int i, ret = 0;
    char **name, **val;
    ODR odr;

    if (!args)
        return 0;
    if (*args == '?')
        args++;
    if (!*args)
        return 0;
    odr = odr_createmem(ODR_ENCODE);
    if (!yaz_uri_to_array(args, odr, &name, &val))
        ret = 1; /* can not tell */
    else
        for (i = 0; name[i]; i++)
        {
            yaz_decode_uri_component(name[i], name[i], strlen(name[i]));
            if (!strcmp(name[i], "startRecord") || !strcmp(name[i], "start")
                || !strcmp(name[i], "query") || !strcmp(name[i], "x-pquery")
                || !strcmp(name[i], "queryType"))
                ret = 1;
        }
    odr_destroy(odr);
    return ret;
}

/* The URL of the target may have parameters too. They are sent before those
   that are made for the search */
static int url_overrides_search(ZOOM_connection c)
{
    ODR odr;
    Z_GDU *gdu;
    char *path, *cp;
    int ret;

    if (!c->host_port || !ZOOM_connection_is_http(c))
        return 0;
    odr = odr_createmem(ODR_ENCODE);
    /* as when the search is sent */
    gdu = z_get_HTTP_Request_uri(odr, c->host_port,
                                 ZOOM_options_get(c->options, "databaseName"),
                                 c->proxy_mode);
    path = gdu->u.HTTP_Request->path;
    cp = strchr(path, '#');
    if (cp)
        *cp = '\0';
    ret = overrides_search(strchr(path, '?'));
    odr_destroy(odr);
    return ret;
}

/* Makes the cache key from everything that the result depends on. Sessions
   with the same key share hit count and records. Returns NULL if the result
   can not be shared. The key is a digest as it includes the login */
static WRBUF make_key(ZOOM_connection c, ZOOM_resultset r)
{
    static const char *options[] = {
        "extraArgs", "recordPacking", "rpnCharset", 0
    };
    /* Not shared with any of these. cert_fname is the name of a file, which
       may be another certificate for another session. With the others, the
       search response may have records that are unsorted, or with another
       element set than the one they are stored under. An empty element set
       name is not the same as none: it replaces elementSetName */
    static const char *not_shared[] = {
        "cert_fname",
        "largeSetLowerBound", "smallSetUpperBound", "mediumSetPresentNumber", 0
    };
    int i;
    size_t other_info_start;
    WRBUF w, key;

    if (!ZOOM_query_get_Z_Query(r->query))
        return 0; /* must fail, even if the key is that of a valid query */
    if (ZOOM_query_refers_to_set(r->query)
        || overrides_search(ZOOM_options_get(r->options, "extraArgs"))
        || url_overrides_search(c))
        return 0; /* other sessions have other sets */
    for (i = 0; not_shared[i]; i++)
    {
        const char *v = ZOOM_options_get(r->options, not_shared[i]);
        if (v && *v)
            return 0;
    }
    if (ZOOM_options_get(r->options, "smallSetElementSetName")
        || ZOOM_options_get(r->options, "mediumSetElementSetName"))
        return 0;
    if (c->cert_used) /* even if the option is changed since */
        return 0;

    w = wrbuf_alloc();
    key_puts(w, c->host_port);
    key_puts(w, c->connect_auth);
    key_puts(w, c->proxy);
    key_puts(w, c->tproxy);
    key_puts(w, c->user);
    key_puts(w, c->group);
    key_puts(w, c->password);
    key_puts(w, c->charset);
    key_puts(w, c->lang);
    key_puts(w, c->cookie_out);
    key_puts(w, c->client_IP);
    key_puts(w, c->sru_version);
    wrbuf_printf(w, "%d;%d;", (int) c->sru_mode, c->url_authentication);
    /* the target may refuse a record that is larger */
    wrbuf_printf(w, "%d;%d;", c->maximum_record_size,
                 c->preferred_message_size);
    for (i = 0; options[i]; i++)
        key_puts(w, ZOOM_options_get(r->options, options[i]));
    other_info_start = wrbuf_len(w);
    ZOOM_key_other_info(w, c);
    if (c->init_other_info
        && strcmp(wrbuf_cstr(w) + other_info_start,
                  wrbuf_cstr(c->init_other_info)))
    {
        wrbuf_destroy(w);
        return 0; /* the session was made with something else */
    }
    /* For SRU, the database of the connection is the path, as it is */
    if (ZOOM_connection_is_http(c))
        key_puts(w, ZOOM_options_get(c->options, "databaseName"));
    else
        for (i = 0; i < r->num_databaseNames; i++)
            key_puts(w, r->databaseNames[i]);
    wrbuf_puts(w, ";");
    key_puts(w, r->req_facets);
    ZOOM_query_get_hash(r->query, w);

    key = wrbuf_alloc();
    wrbuf_puts(key, "2;");
    wrbuf_sha1_write(key, wrbuf_buf(w), wrbuf_len(w), 1);
    wrbuf_destroy(w);
    return key;
}

void ZOOM_memcached_resultset(ZOOM_resultset r)
{
    /* If the application names the set, it is likely to refer to it later.
       Then it must exist on the target, so always send the search */
    if (r->setname)
        return;
    r->mc_key = make_key(r->connection, r);
}

/* From now on, the result set neither uses nor updates the shared cache. It
   may still have hit count and records from it, so keep the key for these */
void ZOOM_memcached_detach(ZOOM_resultset r)
{
    if (!r->mc_key)
        return;
    wrbuf_destroy(r->mc_contents);
    r->mc_contents = r->mc_key;
    r->mc_key = 0;
}

/* Options or login may have changed since the search. If so, the next response
   is not what the key stands for. Returns 1 if the result set is still shared.
   Does not use the cache server */
int ZOOM_memcached_revalidate(ZOOM_connection c, ZOOM_resultset resultset)
{
    WRBUF key, old_key =
        resultset->mc_key ? resultset->mc_key : resultset->mc_contents;
    int same;

    if (!old_key)
        return 0;
    key = make_key(c, resultset);
    same = key && !strcmp(wrbuf_cstr(key), wrbuf_cstr(old_key));
    wrbuf_destroy(key);
    if (same)
        return resultset->mc_key != 0;
    wrbuf_destroy(old_key);
    resultset->mc_key = resultset->mc_contents = 0;
    /* There may be records without a hit count, as each has its own expiry
       time in the cache */
    if (resultset->live_set == 1
        || (resultset->live_set == 0 && resultset->record_hash_count > 0))
    {
        /* The search that is now to be sent is another one than what the hit
           count and the records are from */
        ZOOM_resultset_cache_reset(resultset);
        ZOOM_options_remove_prefix(resultset->options, "searchresult.");
        resultset->size = 0;
        resultset->res_facets = 0;
        resultset->num_res_facets = 0;
        resultset->facets_names = 0;
        resultset->live_set = 0;
    }
    return 0;
}

/* Called before each request for the result set */
void ZOOM_memcached_search(ZOOM_connection c, ZOOM_resultset resultset)
{
    if (!ZOOM_memcached_revalidate(c, resultset))
        return;
#if HAVE_HIREDIS
    if (c->redis_c && resultset->live_set == 0)
    {
        redisReply *reply;
        const char *argv[2];

        argv[0] = "GET";
        argv[1] = wrbuf_cstr(resultset->mc_key);

        reply = redisCommandArgv(c->redis_c, 2, argv, 0);
        /* count;precision (ASCII) + '\0' + BER buffer for otherInformation */
        if (reply && reply->type == REDIS_REPLY_STRING)
        {
            char *v = reply->str;
            int v_len = reply->len;
            ZOOM_Event event;
            size_t lead_len = strlen(v) + 1;

            resultset->size = odr_atoi(v);

            yaz_log(c->log_details, "%p cached hit count " ODR_INT_PRINTF
                    " for set %p", c, resultset->size, resultset);
            if (v_len > lead_len)
            {
                Z_OtherInformation *oi = 0;
                int oi_len = v_len - lead_len;
                ODR odr = odr_createmem(ODR_DECODE);

                odr_setbuf(odr, v + lead_len, oi_len, 0);
                if (!z_OtherInformation(odr, &oi, 0, 0))
                {
                    yaz_log(YLOG_WARN, "oi decoding failed");
                    odr_destroy(odr);
                    freeReplyObject(reply);
                    return;
                }
                /* both handlers copy what the result set keeps */
                ZOOM_handle_search_result(c, resultset, oi);
                ZOOM_handle_facet_result(c, resultset, oi);
                odr_destroy(odr);
            }
            event = ZOOM_Event_create(ZOOM_EVENT_RECV_SEARCH);
            ZOOM_connection_put_event(c, event);
            resultset->live_set = 1;
        }
        if (reply)
            freeReplyObject(reply);
    }
#endif
#if HAVE_LIBMEMCACHED
    if (c->mc_st && resultset->live_set == 0)
    {
        size_t v_len;
        uint32_t flags;
        memcached_return_t rc;
        char *v = memcached_get(c->mc_st, wrbuf_buf(resultset->mc_key),
                                wrbuf_len(resultset->mc_key),
                                &v_len, &flags, &rc);
        /* count;precision (ASCII) + '\0' + BER buffer for otherInformation */
        if (v)
        {
            ZOOM_Event event;
            size_t lead_len = strlen(v) + 1;

            resultset->size = odr_atoi(v);

            yaz_log(c->log_details, "%p cached hit count " ODR_INT_PRINTF
                    " for set %p", c, resultset->size, resultset);
            if (v_len > lead_len)
            {
                Z_OtherInformation *oi = 0;
                int oi_len = v_len - lead_len;
                ODR odr = odr_createmem(ODR_DECODE);

                odr_setbuf(odr, v + lead_len, oi_len, 0);
                if (!z_OtherInformation(odr, &oi, 0, 0))
                {
                    yaz_log(YLOG_WARN, "oi decoding failed");
                    odr_destroy(odr);
                    free(v);
                    return;
                }
                /* both handlers copy what the result set keeps */
                ZOOM_handle_search_result(c, resultset, oi);
                ZOOM_handle_facet_result(c, resultset, oi);
                odr_destroy(odr);
            }
            free(v);
            event = ZOOM_Event_create(ZOOM_EVENT_RECV_SEARCH);
            ZOOM_connection_put_event(c, event);
            resultset->live_set = 1;
        }
    }
#endif
}

#if HAVE_HIREDIS
static void expire_redis(redisContext *redis_c,
                         const char *buf, size_t len, int exp)
{
    redisReply *reply;
    const char *argv[3];
    size_t argvlen[3];
    char key_val[20];

    yaz_snprintf(key_val, sizeof(key_val), "%d", exp);

    argv[0] = "EXPIRE";
    argvlen[0] = 6;
    argv[1] = buf;
    argvlen[1] = len;
    argv[2] = key_val;
    argvlen[2] = strlen(key_val);
    reply = redisCommandArgv(redis_c, 3, argv, argvlen);
    freeReplyObject(reply);
}
#endif

/* Stores hit count and other information of a search that is complete */
void ZOOM_memcached_hitcount(ZOOM_connection c, ZOOM_resultset resultset,
                             Z_OtherInformation *oi, const char *precision)
{
    if (!resultset->mc_key)
        return;
#if HAVE_HIREDIS
    if (c->redis_c)
    {
        char *str;
        ODR odr = odr_createmem(ODR_ENCODE);
        char *oi_buf = 0;
        int oi_len = 0;
        char *key;

        str = odr_malloc(odr, 20 + strlen(precision));
        /* count;precision (ASCII) + '\0' + BER buffer for otherInformation */
        yaz_snprintf(str, 20 + strlen(precision), ODR_INT_PRINTF ";%s", resultset->size, precision);
        if (oi)
        {
            z_OtherInformation(odr, &oi, 0, 0);
            oi_buf = odr_getbuf(odr, &oi_len, 0);
        }
        key = odr_malloc(odr, strlen(str) + 1 + oi_len);
        strcpy(key, str);
        if (oi_len)
            memcpy(key + strlen(str) + 1, oi_buf, oi_len);

        {
            redisReply *reply;
            const char *argv[3];
            size_t argvlen[3];
            argv[0] = "SET";
            argvlen[0] = 3;
            argv[1] = wrbuf_buf(resultset->mc_key);
            argvlen[1] = wrbuf_len(resultset->mc_key);
            argv[2] = key;
            argvlen[2] = strlen(str) + 1 + oi_len;
            reply = redisCommandArgv(c->redis_c, 3, argv, argvlen);
            freeReplyObject(reply);
        }
        expire_redis(c->redis_c,
                     wrbuf_buf(resultset->mc_key),
                     wrbuf_len(resultset->mc_key),
                     c->expire_search);
        odr_destroy(odr);
    }
#endif
#if HAVE_LIBMEMCACHED
    if (c->mc_st)
    {
        uint32_t flags = 0;
        memcached_return_t rc;
        char *str;
        ODR odr = odr_createmem(ODR_ENCODE);
        char *oi_buf = 0;
        int oi_len = 0;
        char *key;

        str = odr_malloc(odr, 20 + strlen(precision));
        /* count;precision (ASCII) + '\0' + BER buffer for otherInformation */
        yaz_snprintf(str, 20 + strlen(precision), ODR_INT_PRINTF ";%s", resultset->size, precision);
        if (oi)
        {
            z_OtherInformation(odr, &oi, 0, 0);
            oi_buf = odr_getbuf(odr, &oi_len, 0);
        }
        key = odr_malloc(odr, strlen(str) + 1 + oi_len);
        strcpy(key, str);
        if (oi_len)
            memcpy(key + strlen(str) + 1, oi_buf, oi_len);

        rc = memcached_set(c->mc_st,
                           wrbuf_buf(resultset->mc_key),
                           wrbuf_len(resultset->mc_key),
                           key, strlen(str) + 1 + oi_len,
                           c->expire_search, flags);
        yaz_log(c->log_details, "%p store hit count " ODR_INT_PRINTF
                " for set %p rc=%u %s", c, resultset->size, resultset,
                (unsigned) rc, memcached_strerror(c->mc_st, rc));
        odr_destroy(odr);
    }
#endif
}

/* Makes the key of a record. An empty schema or element set name is sent, so
   it is not the same as none */
void ZOOM_memcached_record_key(WRBUF w, ZOOM_resultset r, int pos,
                               const char *syntax, const char *elementSetName,
                               const char *schema)
{
    wrbuf_write(w, wrbuf_buf(r->mc_key), wrbuf_len(r->mc_key));
    wrbuf_printf(w, ";%d;", pos);
    key_puts(w, syntax);
    key_puts(w, elementSetName);
    key_puts(w, schema);
}

void ZOOM_memcached_add(ZOOM_resultset r, Z_NamePlusRecord *npr,
                        int pos,
                        const char *syntax, const char *elementSetName,
                        const char *schema,
                        Z_SRW_diagnostic *diag)
{
    if (!r->mc_key)
        return;
#if HAVE_HIREDIS
    if (r->connection && r->connection->redis_c &&
        !diag && npr->which == Z_NamePlusRecord_databaseRecord)
    {
        WRBUF k = wrbuf_alloc();
        WRBUF rec_sha1 = wrbuf_alloc();
        ODR odr = odr_createmem(ODR_ENCODE);
        char *rec_buf;
        int rec_len;
        const char *argv[3];
        size_t argvlen[3];
        redisReply *reply;

        z_NamePlusRecord(odr, &npr, 0, 0);
        rec_buf = odr_getbuf(odr, &rec_len, 0);

        ZOOM_memcached_record_key(k, r, pos, syntax, elementSetName, schema);

        wrbuf_sha1_write(rec_sha1, rec_buf, rec_len, 1);

        argv[0] = "SET";
        argvlen[0] = 3;
        argv[1] = wrbuf_buf(k);
        argvlen[1] = wrbuf_len(k);
        argv[2] = wrbuf_buf(rec_sha1);
        argvlen[2] = wrbuf_len(rec_sha1);

        reply = redisCommandArgv(r->connection->redis_c, 3, argv, argvlen);
        yaz_log(r->connection->log_details, "%p store record %d of set %p",
                r->connection, pos, r);
        freeReplyObject(reply);

        expire_redis(r->connection->redis_c, argv[1], argvlen[1],
                     r->connection->expire_search);

        argv[1] = wrbuf_buf(rec_sha1);
        argvlen[1] = wrbuf_len(rec_sha1);
        argv[2] = rec_buf;
        argvlen[2] = rec_len;

        reply = redisCommandArgv(r->connection->redis_c, 3, argv, argvlen);
        yaz_log(r->connection->log_details, "Add record key=%s rec_len=%d",
                wrbuf_cstr(rec_sha1), rec_len);
        freeReplyObject(reply);

        expire_redis(r->connection->redis_c, argv[1], argvlen[1],
                     r->connection->expire_record);

        odr_destroy(odr);
        wrbuf_destroy(k);
        wrbuf_destroy(rec_sha1);
    }
#endif
#if HAVE_LIBMEMCACHED
    if (r->connection && r->connection->mc_st &&
        !diag && npr->which == Z_NamePlusRecord_databaseRecord)
    {
        WRBUF k = wrbuf_alloc();
        WRBUF rec_sha1 = wrbuf_alloc();
        uint32_t flags = 0;
        memcached_return_t rc;
        ODR odr = odr_createmem(ODR_ENCODE);
        char *rec_buf;
        int rec_len;

        z_NamePlusRecord(odr, &npr, 0, 0);
        rec_buf = odr_getbuf(odr, &rec_len, 0);

        ZOOM_memcached_record_key(k, r, pos, syntax, elementSetName, schema);

        wrbuf_sha1_write(rec_sha1, rec_buf, rec_len, 1);

        rc = memcached_set(r->connection->mc_st,
                           wrbuf_buf(k), wrbuf_len(k),
                           wrbuf_buf(rec_sha1), wrbuf_len(rec_sha1),
                           r->connection->expire_search, flags);

        yaz_log(r->connection->log_details,
                "%p store record %d of set %p rc=%u %s",
                r->connection, pos, r, (unsigned) rc,
                memcached_strerror(r->connection->mc_st, rc));

        rc = memcached_add(r->connection->mc_st,
                           wrbuf_buf(rec_sha1), wrbuf_len(rec_sha1),
                           rec_buf, rec_len,
                           r->connection->expire_record, flags);

        yaz_log(r->connection->log_details, "Add record key=%s rec_len=%d rc=%u %s",
                wrbuf_cstr(rec_sha1), rec_len, (unsigned) rc,
                memcached_strerror(r->connection->mc_st, rc));

        odr_destroy(odr);
        wrbuf_destroy(k);
        wrbuf_destroy(rec_sha1);
    }
#endif
}

Z_NamePlusRecord *ZOOM_memcached_lookup(ZOOM_resultset r, int pos,
                                        const char *syntax,
                                        const char *elementSetName,
                                        const char *schema)
{
    if (!r->mc_key)
        return 0;
#if HAVE_HIREDIS
    if (r->connection && r->connection->redis_c)
    {
        WRBUF k = wrbuf_alloc();
        const char *argv[2];
        size_t argvlen[2];
        redisReply *reply1;

        ZOOM_memcached_record_key(k, r, pos, syntax, elementSetName, schema);

        yaz_log(r->connection->log_details, "%p lookup record %d of set %p",
                r->connection, pos, r);
        argv[0] = "GET";
        argvlen[0] = 3;
        argv[1] = wrbuf_buf(k);
        argvlen[1] = wrbuf_len(k);
        reply1 = redisCommandArgv(r->connection->redis_c, 2, argv, argvlen);

        wrbuf_destroy(k);
        if (reply1 && reply1->type == REDIS_REPLY_STRING)
        {
            redisReply *reply2;
            char *sha1_buf = reply1->str;
            int sha1_len = reply1->len;


            argv[0] = "GET";
            argvlen[0] = 3;
            argv[1] = sha1_buf;
            argvlen[1] = sha1_len;

            reply2 = redisCommandArgv(r->connection->redis_c, 2, argv, argvlen);
            if (reply2 && reply2->type == REDIS_REPLY_STRING)
            {
                Z_NamePlusRecord *npr = 0;
                char *v_buf = reply2->str;
                int v_len = reply2->len;
                ODR odr = odr_createmem(ODR_DECODE);

                odr_setbuf(odr, v_buf, v_len, 0);
                if (z_NamePlusRecord(odr, &npr, 0, 0))
                    nmem_transfer(odr_getmem(r->record_odr), odr_getmem(odr));
                else
                    npr = 0; /* partially decoded; treat as cache miss */
                odr_destroy(odr);
                if (npr)
                    yaz_log(r->connection->log_details, "returned redis copy");
                freeReplyObject(reply2);
                freeReplyObject(reply1);
                return npr;
            }
            freeReplyObject(reply2);
        }
        freeReplyObject(reply1);
    }
#endif
#if HAVE_LIBMEMCACHED
    if (r->connection && r->connection->mc_st)
    {
        WRBUF k = wrbuf_alloc();
        char *sha1_buf;
        size_t sha1_len;
        uint32_t flags;
        memcached_return_t rc;

        ZOOM_memcached_record_key(k, r, pos, syntax, elementSetName, schema);

        yaz_log(r->connection->log_details, "%p lookup record %d of set %p",
                r->connection, pos, r);
        sha1_buf = memcached_get(r->connection->mc_st,
                                 wrbuf_buf(k), wrbuf_len(k),
                                 &sha1_len, &flags, &rc);

        wrbuf_destroy(k);
        if (sha1_buf)
        {
            size_t v_len;
            char *v_buf;

            v_buf = memcached_get(r->connection->mc_st, sha1_buf, sha1_len,
                                  &v_len, &flags, &rc);
            free(sha1_buf);
            if (v_buf)
            {
                Z_NamePlusRecord *npr = 0;
                ODR odr = odr_createmem(ODR_DECODE);

                odr_setbuf(odr, v_buf, v_len, 0);
                if (z_NamePlusRecord(odr, &npr, 0, 0))
                    nmem_transfer(odr_getmem(r->record_odr), odr_getmem(odr));
                else
                    npr = 0; /* partially decoded; treat as cache miss */
                odr_destroy(odr);
                free(v_buf);
                if (npr)
                    yaz_log(r->connection->log_details,
                            "returned memcached copy");
                return npr;
            }
        }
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

