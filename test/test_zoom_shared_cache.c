/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
/* Which results ZOOM shares with other sessions by memcached or redis, and
   under which key. This does not need a cache server */
#if HAVE_CONFIG_H
#include <config.h>
#endif
#include <string.h>
#include <yaz/proto.h>
#include <yaz/test.h>
#include <yaz/wrbuf.h>
#include <yaz/yaz-util.h>
#include <yaz/diagbib1.h>
#include <yaz/cookie.h>
#include <yaz/otherinfo.h>
#include "../src/zoom-p.h"

/* connection for which requests are left pending */
static ZOOM_connection mk_connection(const char *host, const char *name,
                                     const char *value)
{
    ZOOM_connection c = ZOOM_connection_create(0);

    ZOOM_connection_option_set(c, "async", "1");
    ZOOM_connection_option_set(c, "user", "u");
    ZOOM_connection_option_set(c, "password", "secret");
    if (name)
        ZOOM_connection_option_set(c, name, value);
    ZOOM_connection_connect(c, host, 0);
    /* no network. Otherwise, the protocol is set when connecting */
    ZOOM_connection_remove_tasks(c);
    if (!strncmp(host, "http:", 5))
        c->proto = PROTO_HTTP;
    return c;
}

static ZOOM_query mk_query(const char *pqf, const char *cql,
                           const char *strategy, const char *sort)
{
    ZOOM_query q = ZOOM_query_create();

    YAZ_CHECK_EQ(pqf ? ZOOM_query_prefix(q, pqf) : ZOOM_query_cql(q, cql), 0);
    if (sort)
        YAZ_CHECK_EQ(ZOOM_query_sortby2(q, strategy, sort), 0);
    return q;
}

/* result is the key, or "" if the result is not shared */
static void get_key(WRBUF w, const char *host, const char *name,
                    const char *value, ZOOM_query q)
{
    ZOOM_connection c = mk_connection(host, name, value);
    ZOOM_resultset r = ZOOM_connection_search(c, q);

    wrbuf_rewind(w);
    if (r->mc_key)
        wrbuf_puts(w, wrbuf_cstr(r->mc_key));
    ZOOM_resultset_destroy(r);
    ZOOM_connection_destroy(c);
}

static void tst_options(const char *host)
{
    static const char *options[][2] = {
        {"databaseName", "a"},
        {"databaseName", "a+b"},
        {"user", "u2"},
        {"user", ""},
        {"group", "g"},
        {"password", "x"},
        {"proxy", "localhost:1"},
        {"charset", "latin-1"},
        {"rpnCharset", "latin-1"},
        {"cookie", "c"},
        {"clientIP", "1.2.3.4"},
        {"extraArgs", "a=b"},
        {"facets", "@attr 1=4"},
        {"otherInfo0", "1.2.840.10003.10.1000.81.1:x"},
        {"sru_version", "1.1"},
        {"authenticationMode", "url"},
        {"maximumRecordSize", "1000"},
        {"preferredMessageSize", "1000"},
        {0, 0}
    };
    ZOOM_query q = mk_query("water", 0, 0, 0);
    WRBUF none = wrbuf_alloc();
    WRBUF k1 = wrbuf_alloc();
    WRBUF k2 = wrbuf_alloc();
    int i;

    get_key(none, host, 0, 0, q);
    YAZ_CHECK(wrbuf_len(none));
    YAZ_CHECK(!strstr(wrbuf_cstr(none), "secret"));
    /* same everything: shared */
    get_key(k1, host, 0, 0, q);
    YAZ_CHECK(!strcmp(wrbuf_cstr(none), wrbuf_cstr(k1)));
    /* of no importance for the result */
    get_key(k1, host, "step", "5", q);
    YAZ_CHECK(!strcmp(wrbuf_cstr(none), wrbuf_cstr(k1)));

    for (i = 0; options[i][0]; i++)
    {
        get_key(k2, host, options[i][0], options[i][1], q);
        YAZ_CHECK(wrbuf_len(k2));
        if (!strcmp(wrbuf_cstr(none), wrbuf_cstr(k2))
            || !strcmp(wrbuf_cstr(k1), wrbuf_cstr(k2)))
        {
            fprintf(stderr, "option %s=%s ignored\n",
                    options[i][0], options[i][1]);
            YAZ_CHECK(0);
        }
        wrbuf_rewind(k1);
        wrbuf_puts(k1, wrbuf_cstr(k2));
    }
    wrbuf_destroy(none);
    wrbuf_destroy(k1);
    wrbuf_destroy(k2);
    ZOOM_query_destroy(q);
}

/* Nothing is shared with these options */
static void tst_not_shared(void)
{
    static const struct {
        const char *name;
        int empty_shared; /* whether empty value is the same as none */
    } options[] = {
        {"cert_fname", 1},
        {"smallSetElementSetName", 0},
        {"mediumSetElementSetName", 0},
        {"largeSetLowerBound", 1},
        {"smallSetUpperBound", 1},
        {"mediumSetPresentNumber", 1},
        {0, 0}
    };
    ZOOM_query q = mk_query("water", 0, 0, 0);
    WRBUF k = wrbuf_alloc();
    int i;

    for (i = 0; options[i].name; i++)
    {
        get_key(k, "localhost:1", options[i].name, "1", q);
        YAZ_CHECK_EQ(wrbuf_len(k), 0);
        get_key(k, "localhost:1", options[i].name, "", q);
        YAZ_CHECK_EQ(wrbuf_len(k) > 0, options[i].empty_shared);
    }
    wrbuf_destroy(k);
    ZOOM_query_destroy(q);
}

/* A query in extraArgs may refer to a result set */
static void tst_extra_args(void)
{
    static const struct {
        const char *value;
        int shared;
    } args[] = {
        {"", 1},
        {"a=b&xquery=1", 1},
        {"a=query", 1},
        {"query=cql.resultSetId%3D1", 0},
        {"a=b&x-pquery=%40set%201", 0},
        {"?queryType=pqf", 0},
        {"qu%65ry=cql.resultSetId%3D1", 0},
        {"startRecord=2", 0},
        {"a=b&start%52ecord=2", 0},
        {"start=0", 0}, /* Solr */
        {"st%61rt=0", 0},
        {0, 0}
    };
    ZOOM_query q = mk_query(0, "water", 0, 0);
    WRBUF k = wrbuf_alloc();
    int i;

    for (i = 0; args[i].value; i++)
    {
        get_key(k, "http://localhost:1/db", "extraArgs", args[i].value, q);
        YAZ_CHECK_EQ(wrbuf_len(k) > 0, args[i].shared);
    }
    wrbuf_destroy(k);
    ZOOM_query_destroy(q);
}

/* Parameters in the URL of the target, or in the database */
static void tst_url_args(void)
{
    static const struct {
        const char *host;
        const char *database;
        int shared;
    } args[] = {
        {"http://localhost:1/select", 0, 1},
        {"http://localhost:1/select?", 0, 1},
        {"http://localhost:1/select?fq=start", 0, 1},
        {"http://localhost:1/select?a=b#&start=0", 0, 1},
        {"http://localhost:1/select?start=0", 0, 0},
        {"http://localhost:1/select?a=b&st%61rt=0", 0, 0},
        {"http://localhost:1/db?startRecord=2", 0, 0},
        {"http://localhost:1/db?query=cql.resultSetId%3D1", 0, 0},
        {"http://localhost:1/db?a b&start=0", 0, 0},
        {"http://localhost:1/db", "db?start=0", 0},
        {"http://localhost:1/db?start=0", "db", 1}, /* replaces path */
        {"localhost:1/db?start=0", 0, 1}, /* Z39.50 */
        {0, 0, 0}
    };
    ZOOM_query q = mk_query(0, "water", 0, 0);
    WRBUF k = wrbuf_alloc();
    int i;

    for (i = 0; args[i].host; i++)
    {
        get_key(k, args[i].host, "databaseName", args[i].database, q);
        if ((wrbuf_len(k) > 0) != args[i].shared)
            fprintf(stderr, "host %s\n", args[i].host);
        YAZ_CHECK_EQ(wrbuf_len(k) > 0, args[i].shared);
    }
    wrbuf_destroy(k);
    ZOOM_query_destroy(q);
}

/* Records that are asked for in different ways */
static void tst_record_key(void)
{
    static const char *recs[][3] = { /* syntax, element set name, schema */
        {0, 0, 0},
        {0, 0, ""},
        {0, "", 0},
        {"", 0, 0},
        {0, "B", "foo;bar"},
        {0, "B;foo", "bar"},
        {0, "B", 0},
        {"B", 0, 0},
        {0, 0, "B"}
    };
    ZOOM_query q = mk_query("water", 0, 0, 0);
    ZOOM_connection c = mk_connection("localhost:1", 0, 0);
    ZOOM_resultset r = ZOOM_connection_search(c, q);
    WRBUF k[10];
    int i, j;

    for (i = 0; i < 9; i++)
    {
        k[i] = wrbuf_alloc();
        ZOOM_memcached_record_key(k[i], r, 1, recs[i][0], recs[i][1],
                                  recs[i][2]);
        for (j = 0; j < i; j++)
            YAZ_CHECK(strcmp(wrbuf_cstr(k[i]), wrbuf_cstr(k[j])));
    }
    k[i] = wrbuf_alloc();
    ZOOM_memcached_record_key(k[i], r, 2, 0, 0, 0);
    YAZ_CHECK(strcmp(wrbuf_cstr(k[i]), wrbuf_cstr(k[0])));
    for (; i >= 0; i--)
        wrbuf_destroy(k[i]);
    ZOOM_resultset_destroy(r);
    ZOOM_connection_destroy(c);
    ZOOM_query_destroy(q);
}

/* For SRU, the database is the path: these are all different */
static void tst_sru_database(void)
{
    static const char *databases[] = {0, "", "a+b", "a++b", "a+b+"};
    ZOOM_query q = mk_query("water", 0, 0, 0);
    WRBUF k[5];
    int i, j;

    for (i = 0; i < 5; i++)
    {
        k[i] = wrbuf_alloc();
        get_key(k[i], "http://localhost:1/db",
                databases[i] ? "databaseName" : 0, databases[i], q);
        YAZ_CHECK(wrbuf_len(k[i]) > 0);
        for (j = 0; j < i; j++)
            YAZ_CHECK(strcmp(wrbuf_cstr(k[i]), wrbuf_cstr(k[j])));
    }
    while (--i >= 0)
        wrbuf_destroy(k[i]);
    ZOOM_query_destroy(q);
}

/* Whether the configured host is SRU, before connecting */
static void tst_is_http(void)
{
    static const struct {
        const char *host;
        int http;
    } hosts[] = {
        {"localhost:1", 0},
        {"tcp:localhost:1/http:", 0},
        {"http://localhost:1/db", 1},
        {"connect:localhost:2,http://localhost:1/db", 1},
        {"connect:localhost:2,tcp:localhost:1", 0},
#ifndef _WIN32
        {"unix:/tmp/yaz.sock", 0},
        {"unix:/tmp/yaz.sock:http://localhost/db", 1},
#endif
#if HAVE_GNUTLS_H
        {"ssl:localhost:1", 0},
        {"https://localhost:1/db", 1},
#endif
        {0, 0}
    };
    int i;

    for (i = 0; hosts[i].host; i++)
    {
        ZOOM_connection c = ZOOM_connection_create(0);

        YAZ_CHECK(!ZOOM_connection_is_http(c));
        ZOOM_connection_option_set(c, "async", "1");
        ZOOM_connection_connect(c, hosts[i].host, 0);
        YAZ_CHECK_EQ(ZOOM_connection_is_http(c), hosts[i].http);
        ZOOM_connection_destroy(c);
    }
}

/* Sort keys must not be left from the previous sort strategy */
static void tst_sort_strategy(void)
{
    ZOOM_query q = mk_query(0, "water", "sru11", "title ia");

    YAZ_CHECK(ZOOM_query_get_sru11(q));
    YAZ_CHECK_EQ(ZOOM_query_sortby2(q, "z3950", "1=4 ia"), 0);
    YAZ_CHECK(!ZOOM_query_get_sru11(q));
    ZOOM_query_destroy(q);
}

/* A sort specification that is refused leaves the previous sort keys in
   effect, so these queries are not the same */
static void tst_sort_refused(void)
{
    static const char *sort[] = {"title ia", "title id"};
    WRBUF k[2];
    int i;

    for (i = 0; i < 2; i++)
    {
        ZOOM_query q = mk_query(0, "water", "sru11", sort[i]);

        YAZ_CHECK(ZOOM_query_sortby2(q, "sru11", "title") < 0);
        YAZ_CHECK(ZOOM_query_get_sru11(q));
        k[i] = wrbuf_alloc();
        get_key(k[i], "http://localhost:1/db", 0, 0, q);
        YAZ_CHECK(wrbuf_len(k[i]) > 0);
        ZOOM_query_destroy(q);
    }
    YAZ_CHECK(strcmp(wrbuf_cstr(k[0]), wrbuf_cstr(k[1])));
    wrbuf_destroy(k[0]);
    wrbuf_destroy(k[1]);
}

/* This query can not be sent, so it must not get the result of "water" */
static void tst_invalid_query(void)
{
    ZOOM_query q = mk_query(0, "water", 0, 0);
    WRBUF k = wrbuf_alloc();

    YAZ_CHECK(ZOOM_query_sortby2(q, "sru11", "1=4 ia"));
    get_key(k, "http://localhost:1/db", 0, 0, q);
    YAZ_CHECK_EQ(wrbuf_len(k), 0);
    wrbuf_destroy(k);
    ZOOM_query_destroy(q);
}

static void tst_queries(void)
{
    static const struct {
        const char *pqf;
        const char *cql;
        const char *strategy;
        const char *sort;
        int shared;
    } queries[] = {
        {"water", 0, 0, 0, 1},
        {"fire", 0, 0, 0, 1},
        {0, "water", 0, 0, 1},
        {"water", 0, "z3950", "1=4 ia", 1},
        {"water", 0, "z3950", "1=4 sa", 1}, /* case-sensitive */
        {"water", 0, "z3950", "1=4 id", 1},
        {"water", 0, "embed", "1=4 ia", 1},
        {"@set 1", 0, 0, 0, 0},
        {"@and @set 1 water", 0, 0, 0, 0},
        {"@or @and water @set 1 fire", 0, 0, 0, 0},
        {0, "cql.resultSetId=1 and water", 0, 0, 0},
        {0, "water and CQL.RESULTSETID=1", 0, 0, 0},
        {0, 0, 0, 0, 0}
    };
    WRBUF k[20];
    int i, j;

    for (i = 0; queries[i].pqf || queries[i].cql; i++)
    {
        ZOOM_query q = mk_query(queries[i].pqf, queries[i].cql,
                                queries[i].strategy, queries[i].sort);

        k[i] = wrbuf_alloc();
        get_key(k[i], "localhost:1", 0, 0, q);
        YAZ_CHECK_EQ(wrbuf_len(k[i]) > 0, queries[i].shared);
        for (j = 0; j < i; j++)
            if (queries[i].shared)
                YAZ_CHECK(strcmp(wrbuf_cstr(k[i]), wrbuf_cstr(k[j])));
        ZOOM_query_destroy(q);
    }
    while (--i >= 0)
        wrbuf_destroy(k[i]);
}

/* A result set named by the application must be on the target */
static void tst_setname(void)
{
    ZOOM_query q = mk_query("water", 0, 0, 0);
    WRBUF k = wrbuf_alloc();

    get_key(k, "localhost:1", "setname", "a", q);
    YAZ_CHECK_EQ(wrbuf_len(k), 0);
    wrbuf_destroy(k);
    ZOOM_query_destroy(q);
}

/* Changes made after the search, before the next request */
static void tst_changed(void)
{
    ZOOM_query q = mk_query("water", 0, 0, 0);
    ZOOM_connection c = mk_connection("http://localhost:1/db", 0, 0);
    ZOOM_resultset r = ZOOM_connection_search(c, q);

    ZOOM_memcached_search(c, r);
    YAZ_CHECK(r->mc_key);
    ZOOM_connection_option_set(c, "databaseName", "other");
    ZOOM_memcached_search(c, r);
    YAZ_CHECK(!r->mc_key);
    ZOOM_resultset_destroy(r);

    r = ZOOM_connection_search(c, q);
    ZOOM_memcached_search(c, r);
    YAZ_CHECK(r->mc_key);
    /* the result set has its own copy of the query */
    YAZ_CHECK_EQ(ZOOM_query_prefix(q, "fire"), 0);
    ZOOM_memcached_search(c, r);
    YAZ_CHECK(r->mc_key);
    ZOOM_resultset_destroy(r);

    r = ZOOM_connection_search(c, q);
    ZOOM_connection_option_set(c, "user", "other");
    ZOOM_connection_connect(c, "http://localhost:1/db", 0);
    ZOOM_memcached_search(c, r);
    YAZ_CHECK(!r->mc_key);
    ZOOM_resultset_destroy(r);

    /* the protocol is not known before the connection is made */
    c->proto = PROTO_Z3950;
    ZOOM_connection_option_set(c, "databaseName", 0);
    r = ZOOM_connection_search(c, q);
    YAZ_CHECK(r->mc_key);
    c->proto = PROTO_HTTP;
    ZOOM_memcached_search(c, r);
    YAZ_CHECK(r->mc_key);
    ZOOM_resultset_destroy(r);

    ZOOM_connection_destroy(c);
    ZOOM_query_destroy(q);
}

/* An option is changed when only a record is from the cache (live_set 0), when
   the hit count is too (live_set 1), or when the set is on the target
   (live_set 2). detached: a request has failed before that */
static void tst_changed_after_hit(int live_set, int immediate, int detached)
{
    ZOOM_query q = mk_query("water", 0, "z3950", "1=4 ia");
    ZOOM_connection c = mk_connection("localhost:1", 0, 0);
    ZOOM_resultset r = ZOOM_connection_search(c, q);
    int keep = live_set == 2;

    r->live_set = live_set;
    r->size = 3;
    ZOOM_resultset_option_set(r, "searchresult.size", "1");
    ZOOM_resultset_option_set(r, "other", "x");
    ZOOM_resultset_option_set(r, "searchresult.0.subquery.term", "water");
    ZOOM_record_cache_add(r, zget_surrogateDiagRec(r->record_odr, "Default",
                                                   1, 0), 0, 0, 0, 0, 0);
    ZOOM_memcached_search(c, r);
    YAZ_CHECK(r->mc_key);
    YAZ_CHECK_EQ(r->live_set, live_set);

    /* does not matter */
    YAZ_CHECK_EQ(ZOOM_query_prefix(q, "fire"), 0);
    YAZ_CHECK_EQ(ZOOM_query_sortby2(q, "sru11", "title ia"), 0);
    if (detached)
        ZOOM_memcached_detach(r);
    YAZ_CHECK(ZOOM_resultset_record_immediate(r, 0));
    YAZ_CHECK_EQ(r->mc_key != 0, !detached);
    YAZ_CHECK_EQ(r->live_set, live_set);

    ZOOM_connection_option_set(c, "rpnCharset", "latin-1");
    if (keep)
        ZOOM_memcached_search(c, r);
    else
        YAZ_CHECK(immediate ? !ZOOM_resultset_record_immediate(r, 0) :
                  !ZOOM_resultset_record(r, 0));
    YAZ_CHECK(r->r_sort_spec); /* still to be sent */
    YAZ_CHECK(!r->mc_key);
    YAZ_CHECK_EQ(r->live_set, keep ? live_set : 0);
    YAZ_CHECK_EQ(ZOOM_resultset_size(r), keep ? 3 : 0);
    YAZ_CHECK_EQ(ZOOM_resultset_option_get(r, "searchresult.size") != 0, keep);
    YAZ_CHECK_EQ(ZOOM_resultset_option_get(r, "searchresult.0.subquery.term")
                 != 0, keep);
    YAZ_CHECK(ZOOM_resultset_option_get(r, "other"));
    YAZ_CHECK_EQ(ZOOM_resultset_record_immediate(r, 0) != 0, keep);
    ZOOM_resultset_destroy(r);
    ZOOM_connection_destroy(c);
    ZOOM_query_destroy(q);
}

/* status: -1 if resultSetStatus is absent */
static void check_search_response(int success, int status, int diag,
                                  int shared)
{
    ZOOM_query q = mk_query("water", 0, "z3950", success ? 0 : "1=4 ia");
    ZOOM_connection c = mk_connection("localhost:1", 0, 0);
    ZOOM_resultset r = ZOOM_connection_search(c, q);
    Z_APDU *apdu = zget_APDU(c->odr_in, Z_APDU_searchResponse);
    Z_SearchResponse *res = apdu->u.searchResponse;

    *res->searchStatus = success;
    if (status != -1)
        res->resultSetStatus = odr_intdup(c->odr_in, status);
    if (diag)
    {
        res->records = (Z_Records *)
            odr_malloc(c->odr_in, sizeof(*res->records));
        res->records->which = Z_Records_NSD;
        res->records->u.nonSurrogateDiagnostic =
            zget_DefaultDiagFormat(c->odr_in, YAZ_BIB1_TEMPORARY_SYSTEM_ERROR,
                                   0);
    }
    ZOOM_connection_remove_tasks(c);
    ZOOM_resultset_records(r, 0, 0, 0);
    c->request_sent = Z_APDU_searchRequest;
    ZOOM_handle_Z3950_apdu(c, apdu);
    if (!success && (status == -1 || status == Z_SearchResponse_none))
    {
        YAZ_CHECK_EQ(r->live_set, 3);
        YAZ_CHECK(!r->r_sort_spec);
    }
    YAZ_CHECK_EQ(r->mc_key != 0, shared);
    YAZ_CHECK_EQ(ZOOM_connection_errcode(c) != 0, diag);
    ZOOM_resultset_destroy(r);
    ZOOM_connection_destroy(c);
    ZOOM_query_destroy(q);
}

static int put_any(COMSTACK cs, char *buf, int len)
{
    return 0;
}

static void close_any(COMSTACK cs)
{
}

static int is_shared(ZOOM_connection c)
{
    ZOOM_query q = mk_query("water", 0, 0, 0);
    ZOOM_resultset r = ZOOM_connection_search(c, q);
    int ret = r->mc_key != 0;

    ZOOM_connection_remove_tasks(c);
    ZOOM_resultset_destroy(r);
    ZOOM_query_destroy(q);
    return ret;
}

/* After a cached hit, a record is missing, so the search is sent. If the
   query or an option is then changed, the set still is what was sent */
static void tst_changed_while_pending(void)
{
    ZOOM_query q = mk_query("water", 0, 0, 0);
    ZOOM_connection c = mk_connection("localhost:1", 0, 0);
    ZOOM_resultset r = ZOOM_connection_search(c, q);
    struct comstack cs;
    Z_APDU *apdu = zget_APDU(c->odr_in, Z_APDU_searchResponse);

    memset(&cs, 0, sizeof(cs));
    cs.f_put = put_any;
    cs.f_close = close_any;
    c->cs = &cs;
    ZOOM_connection_remove_tasks(c);
    r->live_set = 1;
    r->size = 3;
    ZOOM_record_cache_add(r, zget_surrogateDiagRec(r->record_odr, "Default",
                                                   1, 0), 0, 0, 0, 0, 0);
    ZOOM_resultset_records(r, 0, 1, 1);
    ZOOM_connection_exec_task(c);
    YAZ_CHECK_EQ(c->request_sent, Z_APDU_searchRequest);

    YAZ_CHECK_EQ(ZOOM_query_prefix(q, "fire"), 0);
    ZOOM_connection_option_set(c, "rpnCharset", "latin-1");
    YAZ_CHECK(ZOOM_resultset_record(r, 0));
    YAZ_CHECK(ZOOM_resultset_record_immediate(r, 0));
    YAZ_CHECK_EQ(r->live_set, 1);
    YAZ_CHECK_EQ(ZOOM_resultset_size(r), 3);

    *apdu->u.searchResponse->searchStatus = 1;
    *apdu->u.searchResponse->resultCount = 3;
    ZOOM_handle_Z3950_apdu(c, apdu);
    YAZ_CHECK_EQ(r->live_set, 2);
    YAZ_CHECK_EQ(c->request_sent, Z_APDU_presentRequest);
    YAZ_CHECK(!r->mc_key); /* no longer shared */
    YAZ_CHECK(ZOOM_resultset_record(r, 0));
    c->cs = 0; /* the test owns this in-memory transport */
    ZOOM_resultset_destroy(r);
    ZOOM_connection_destroy(c);
    ZOOM_query_destroy(q);
}

/* The connection is used for an SRU target first */
static void tst_protocol(void)
{
    ZOOM_connection c = mk_connection("http://localhost:1/db", 0, 0);

    YAZ_CHECK_EQ(c->proto, PROTO_HTTP);
    ZOOM_connection_connect(c, "localhost:1/db", 0);
    ZOOM_connection_exec_task(c);
    YAZ_CHECK(c->cs);
    YAZ_CHECK_EQ(c->proto, PROTO_Z3950);
    ZOOM_connection_destroy(c);
}

/* The certificate is in use until the connection is closed */
static void tst_cert_used(void)
{
    ZOOM_connection c = ZOOM_connection_create(0);

    ZOOM_connection_option_set(c, "async", "1");
    ZOOM_connection_option_set(c, "cert_fname", "cert.pem");
    ZOOM_connection_connect(c, "localhost:1", 0);
    ZOOM_connection_exec_task(c);
    YAZ_CHECK(c->cs);
    ZOOM_connection_option_set(c, "cert_fname", 0);
    YAZ_CHECK(!is_shared(c));
    ZOOM_connection_close(c);
    YAZ_CHECK(is_shared(c));
    ZOOM_connection_destroy(c);
}

/* Init may have selected another target than the option does now */
static void tst_init_other_info(void)
{
    static const char a[] = "1.2.840.10003.10.1000.81.1:a";
    static const char b[] = "1.2.840.10003.10.1000.81.1:b";
    ZOOM_connection c = mk_connection("localhost:1", "otherInfo0", a);
    struct comstack cs;

    memset(&cs, 0, sizeof(cs));
    cs.f_put = put_any;
    cs.f_close = close_any;
    c->cs = &cs;
    YAZ_CHECK(is_shared(c));
    ZOOM_connection_Z3950_send_init(c);
    YAZ_CHECK_EQ(c->request_sent, Z_APDU_initRequest);
    YAZ_CHECK(is_shared(c));
    ZOOM_connection_option_set(c, "otherInfo0", b);
    YAZ_CHECK(!is_shared(c));
    ZOOM_connection_option_set(c, "otherInfo0", a);
    YAZ_CHECK(is_shared(c));
    ZOOM_connection_option_set(c, "otherInfo1", b);
    YAZ_CHECK(!is_shared(c));
    ZOOM_connection_close(c);
    YAZ_CHECK(is_shared(c));
    ZOOM_connection_destroy(c);
}

/* Records are only dropped if the target is asked to sort the set */
static void check_sort(int live_set, int sorted)
{
    ZOOM_query q = mk_query("water", 0, 0, 0);
    ZOOM_connection c = mk_connection("localhost:1", 0, 0);
    ZOOM_resultset r = ZOOM_connection_search(c, q);
    struct comstack cs;

    memset(&cs, 0, sizeof(cs));
    cs.f_put = put_any;
    cs.f_close = close_any;
    c->cs = &cs;
    ZOOM_connection_remove_tasks(c);
    r->setname = odr_strdup(r->odr, "1");
    r->size = 1;
    r->live_set = 2;
    ZOOM_record_cache_add(r, zget_surrogateDiagRec(r->record_odr, "Default",
                                                   1, 0), 0, 0, 0, 0, 0);
    YAZ_CHECK(ZOOM_resultset_record_immediate(r, 0));
    ZOOM_resultset_sort(r, "yaz", "1=4 ia");
    r->live_set = live_set; /* may be replaced while the sort is queued */
    ZOOM_connection_exec_task(c);
    YAZ_CHECK_EQ(c->request_sent == Z_APDU_sortRequest, sorted);
    YAZ_CHECK_EQ(ZOOM_connection_errcode(c) != 0, !sorted);
    YAZ_CHECK_EQ(ZOOM_resultset_record_immediate(r, 0) != 0, !sorted);
    YAZ_CHECK_EQ(r->mc_key != 0, !sorted);
    c->cs = 0; /* the test owns this in-memory transport */
    ZOOM_resultset_destroy(r);
    ZOOM_connection_destroy(c);
    ZOOM_query_destroy(q);
}

/* A search is not shared before it is also sorted. records is the number of
   records in the search response. They would not be sorted */
static void check_sorted(int status, int records, int shared)
{
    ZOOM_query q = mk_query("water", 0, "z3950", "1=4 ia");
    ZOOM_connection c = mk_connection("localhost:1", 0, 0);
    ZOOM_resultset r = ZOOM_connection_search(c, q);
    struct comstack cs;
    Z_APDU *apdu = zget_APDU(c->odr_in, Z_APDU_searchResponse);
    Z_SearchResponse *res = apdu->u.searchResponse;
    int i;

    memset(&cs, 0, sizeof(cs));
    cs.f_put = put_any;
    cs.f_close = close_any;
    c->cs = &cs;
    r->setname = odr_strdup(r->odr, "1");
    *res->searchStatus = 1;
    *res->resultCount = 3;
    yaz_oi_set_string_oid(&res->additionalSearchInfo, c->odr_in,
                          yaz_oid_userinfo_client_ip, 1, "info");
    if (records >= 0)
    {
        Z_NamePlusRecordList *l = (Z_NamePlusRecordList *)
            odr_malloc(c->odr_in, sizeof(*l));
        l->num_records = records;
        l->records = (Z_NamePlusRecord **)
            odr_malloc(c->odr_in, (records + 1) * sizeof(*l->records));
        for (i = 0; i < records; i++)
            l->records[i] = zget_surrogateDiagRec(c->odr_in, "Default", 1, 0);
        res->records = (Z_Records *)
            odr_malloc(c->odr_in, sizeof(*res->records));
        res->records->which = Z_Records_DBOSD;
        res->records->u.databaseOrSurDiagnostics = l;
    }
    ZOOM_connection_remove_tasks(c);
    ZOOM_resultset_records(r, 0, 0, 0);
    c->request_sent = Z_APDU_searchRequest;
    ZOOM_handle_Z3950_apdu(c, apdu);
    YAZ_CHECK_EQ(c->request_sent, Z_APDU_sortRequest);
    YAZ_CHECK_EQ(r->hitcount_pending, records <= 0);
    YAZ_CHECK_EQ(r->mc_key != 0, records <= 0);

    /* the information must still be there when the response is gone */
    odr_reset(c->odr_in);
    if (r->hitcount_pending)
    {
        char *info = yaz_oi_get_string_oid(&r->hitcount_oi,
                                           yaz_oid_userinfo_client_ip, 1, 0);
        YAZ_CHECK(info && !strcmp(info, "info"));
        /* and what the application does with the options is of no importance */
        ZOOM_resultset_option_set(r, "resultCountPrecision", 0);
        YAZ_CHECK(!strcmp(r->hitcount_precision, "exact"));
    }
    apdu = zget_APDU(c->odr_in, Z_APDU_sortResponse);
    *apdu->u.sortResponse->sortStatus = status;
    ZOOM_handle_Z3950_apdu(c, apdu);
    YAZ_CHECK(!r->hitcount_pending);
    YAZ_CHECK_EQ(r->mc_key != 0, shared);
    c->cs = 0; /* the test owns this in-memory transport */
    ZOOM_resultset_destroy(r);
    ZOOM_connection_destroy(c);
    ZOOM_query_destroy(q);
}

#if YAZ_HAVE_XML2
static int connect_ready(COMSTACK cs)
{
    cs->event = CS_DATA;
    cs->io_pending = 0;
    return 0;
}

/* The result of a redirect is not shared. The request may have a cookie */
static void check_redirect(const char *cookie)
{
    ZOOM_query q = mk_query(0, "water", 0, 0);
    ZOOM_connection c = mk_connection("http://localhost:1/db", 0, 0);
    ZOOM_resultset r = ZOOM_connection_search(c, q);
    struct comstack cs;

    memset(&cs, 0, sizeof(cs));
    cs.event = CS_CONNECT;
    cs.f_rcvconnect = connect_ready;
    cs.f_put = put_any;
    cs.f_close = close_any;
    ZOOM_connection_remove_tasks(c);
    ZOOM_resultset_records(r, 0, 0, 0);
    ZOOM_connection_remove_task(c); /* connect */
    YAZ_CHECK(c->tasks && c->tasks->which == ZOOM_TASK_SEARCH);
    c->tasks->running = 1;
    c->cs = &cs;
    c->no_redirects = 1;
    c->location = xstrdup("http://localhost:1/other");
    if (cookie)
    {
        Z_HTTP_Response *hres =
            z_get_HTTP_Response(c->odr_in, 302)->u.HTTP_Response;
        z_HTTP_header_add(c->odr_in, &hres->headers, "Set-Cookie", cookie);
        yaz_cookies_response(c->cookies, hres);
    }
    ZOOM_connection_set_mask(c, ZOOM_SELECT_WRITE|ZOOM_SELECT_EXCEPT);
    ZOOM_connection_fire_event_socket(c, ZOOM_SELECT_WRITE);
    YAZ_CHECK_EQ(ZOOM_connection_errcode(c), 0);
    YAZ_CHECK(!c->location); /* sent */
    YAZ_CHECK(!r->mc_key);
    c->cs = 0; /* the test owns this in-memory transport */
    ZOOM_resultset_destroy(r);
    ZOOM_connection_destroy(c);
    ZOOM_query_destroy(q);
}

/* hits is 0 if numberOfRecords is absent */
static void check_sru_response(int code, int hits, const char *precision,
                               int shared)
{
    ZOOM_query q = mk_query(0, "water", 0, 0);
    ZOOM_connection c = mk_connection("http://localhost:1/db", 0, 0);
    ZOOM_resultset r = ZOOM_connection_search(c, q);
    Z_HTTP_Response *hres =
        z_get_HTTP_Response(c->odr_in, code)->u.HTTP_Response;
    zoom_ret cret = zoom_pending;
    char *addinfo = 0;
    WRBUF w = wrbuf_alloc();

    ZOOM_connection_remove_tasks(c);
    ZOOM_resultset_records(r, 0, 0, 0);
    ZOOM_connection_remove_task(c); /* connect */
    YAZ_CHECK(c->tasks && c->tasks->which == ZOOM_TASK_SEARCH);
    wrbuf_puts(w, "<searchRetrieveResponse xmlns="
               "\"http://docs.oasis-open.org/ns/search-ws/sruResponse\">"
               "<version>2.0</version>");
    if (hits)
        wrbuf_printf(w, "<numberOfRecords>%d</numberOfRecords>", hits);
    if (precision)
        wrbuf_printf(w, "<resultCountPrecision>%s</resultCountPrecision>",
                     precision);
    wrbuf_puts(w, "</searchRetrieveResponse>");
    hres->headers = 0;
    z_HTTP_header_add_content_type(c->odr_in, &hres->headers, "text/xml", 0);
    hres->content_buf = (char *) wrbuf_buf(w);
    hres->content_len = (int) wrbuf_len(w);
    YAZ_CHECK_EQ(ZOOM_handle_sru(c, hres, &cret, &addinfo), 0);
    YAZ_CHECK_EQ(ZOOM_resultset_size(r), hits);
    YAZ_CHECK_EQ(r->mc_key != 0, shared);
    wrbuf_destroy(w);
    ZOOM_resultset_destroy(r);
    ZOOM_connection_destroy(c);
    ZOOM_query_destroy(q);
}
#endif

int main(int argc, char **argv)
{
    YAZ_CHECK_INIT(argc, argv);
    YAZ_CHECK_LOG();
    tst_options("localhost:1");
    tst_options("http://localhost:1/db");
    tst_not_shared();
    tst_extra_args();
    tst_url_args();
    tst_record_key();
    tst_sru_database();
    tst_is_http();
    tst_sort_strategy();
    tst_sort_refused();
    tst_invalid_query();
    tst_queries();
    tst_setname();
    tst_changed();
    tst_changed_after_hit(0, 0, 0);
    tst_changed_after_hit(0, 0, 1);
    tst_changed_after_hit(0, 1, 0);
    tst_changed_after_hit(0, 1, 1);
    tst_changed_after_hit(1, 0, 0);
    tst_changed_after_hit(1, 0, 1);
    tst_changed_after_hit(1, 1, 0);
    tst_changed_after_hit(1, 1, 1);
    tst_changed_after_hit(2, 0, 0);
    tst_changed_after_hit(2, 0, 1);
    tst_changed_while_pending();
    tst_protocol();
    tst_cert_used();
    tst_init_other_info();
    check_sort(2, 1);
    check_sort(3, 0);

    check_search_response(1, -1, 0, 1);
    check_search_response(1, Z_SearchResponse_estimate, 0, 1);
    check_search_response(1, Z_SearchResponse_subset, 0, 0);
    check_search_response(0, Z_SearchResponse_none, 1, 0);
    check_search_response(0, -1, 0, 0);
    check_search_response(1, -1, 1, 0);
    check_sorted(Z_SortResponse_success, -1, 1);
    check_sorted(Z_SortResponse_success, 0, 1);
    check_sorted(Z_SortResponse_success, 1, 0);
    check_sorted(Z_SortResponse_failure, -1, 0);
#if YAZ_HAVE_XML2
    check_sru_response(200, 3, 0, 1);
    check_sru_response(200, 3, "exact", 1);
    check_sru_response(
        200, 3, "info:srw/vocabulary/resultCountPrecision/1/estimate", 1);
    check_sru_response(200, 3, "minimum", 0);
    check_sru_response(500, 3, 0, 0);
    check_sru_response(200, 0, 0, 0);
    check_redirect(0);
    check_redirect("a=b");
#endif
    YAZ_CHECK_TERM;
}

/*
 * Local variables:
 * c-basic-offset: 4
 * c-file-style: "Stroustrup"
 * indent-tabs-mode: nil
 * End:
 * vim: shiftwidth=4 tabstop=8 expandtab
 */
