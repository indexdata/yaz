/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif
#include <yaz/nmem.h>
#include <yaz/test.h>
#include <yaz/diagbib1.h>
#include <yaz/thread_create.h>
#include "../src/zoom-p.h"

#if YAZ_POSIX_THREADS || defined(_WIN32)
#define HAVE_THREADS 1
#endif

/* A search response that arrives after ZOOM_resultset_release */
static void check_response_after_release(void)
{
    ZOOM_connection c = ZOOM_connection_create(0);
    ZOOM_resultset r;
    ZOOM_Event event;
    Z_APDU *apdu;
    Z_SearchResponse *sr;
    Z_NamePlusRecordList *list;
    int recv_record = 0;

    c->async = 1; /* the search task stays pending */
    ZOOM_connection_option_set(c, "count", "1");
    r = ZOOM_connection_search_pqf(c, "computer");
    YAZ_CHECK(r);
    if (!r)
    {
        ZOOM_connection_destroy(c);
        return;
    }
    YAZ_CHECK(c->tasks && c->tasks->which == ZOOM_TASK_SEARCH);

    /* Simulate a request already sent before the result set is released. */
    c->request_sent = Z_APDU_searchRequest;
    ZOOM_resultset_release(r);
    YAZ_CHECK(!r->connection);
    YAZ_CHECK(c->tasks && c->tasks->which == ZOOM_TASK_SEARCH);

    apdu = zget_APDU(c->odr_in, Z_APDU_searchResponse);
    sr = apdu->u.searchResponse;
    *sr->resultCount = 1;
    *sr->numberOfRecordsReturned = 1;
    list = (Z_NamePlusRecordList *) odr_malloc(c->odr_in, sizeof(*list));
    list->num_records = 1;
    list->records = (Z_NamePlusRecord **)
        odr_malloc(c->odr_in, sizeof(*list->records));
    list->records[0] = zget_surrogateDiagRec(
        c->odr_in, 0, YAZ_BIB1_SYSTEM_ERROR_IN_PRESENTING_RECORDS, 0);
    sr->records = (Z_Records *) odr_malloc(c->odr_in, sizeof(*sr->records));
    sr->records->which = Z_Records_DBOSD;
    sr->records->u.databaseOrSurDiagnostics = list;

    ZOOM_handle_Z3950_apdu(c, apdu);
    YAZ_CHECK_EQ(ZOOM_connection_error(c, 0, 0), 0);

    /* the record is cached, but the connection is not told about it */
    YAZ_CHECK(!c->tasks);
    YAZ_CHECK_EQ(ZOOM_resultset_size(r), 1);
    YAZ_CHECK(ZOOM_resultset_record_immediate(r, 0));
    while ((event = ZOOM_connection_get_event(c)))
    {
        if (ZOOM_connection_last_event(c) == ZOOM_EVENT_RECV_RECORD)
            recv_record++;
        ZOOM_Event_destroy(event);
    }
    YAZ_CHECK_EQ(recv_record, 0);

    ZOOM_resultset_destroy(r);
    ZOOM_connection_destroy(c);
}

static int check_option(ZOOM_resultset r, const char *name, const char *expect)
{
    const char *v = ZOOM_resultset_option_get(r, name);
    return v && !strcmp(v, expect);
}

static const char *my_callback(void *handle, const char *name)
{
    return strcmp(name, "fromcallback") ? 0 : (const char *) handle;
}

/* A released result set has its own copy of the options */
static void check_options_after_release(void)
{
    ZOOM_options o = ZOOM_options_create();
    ZOOM_options_set(o, "a", "a1");
    ZOOM_options_set_callback(o, my_callback, "x");
    ZOOM_connection c = ZOOM_connection_create(o);
    c->async = 1; /* nothing is sent */
    ZOOM_connection_option_set(c, "b", "b1");

    ZOOM_resultset r1 = ZOOM_connection_search_pqf(c, "computer");
    ZOOM_resultset r2 = ZOOM_connection_search_pqf(c, "water");
    ZOOM_resultset_option_set(r1, "own", "1");
    const char *own = ZOOM_resultset_option_get(r1, "own");

    ZOOM_connection_option_set(c, "b", "b2");
    YAZ_CHECK(check_option(r1, "b", "b2")); /* not released yet */
    ZOOM_resultset_release(r1);
    ZOOM_options_set(o, "a", "a2");
    ZOOM_connection_option_set(c, "b", "b3");

    YAZ_CHECK(check_option(r1, "a", "a1"));
    YAZ_CHECK(check_option(r1, "b", "b2"));
    YAZ_CHECK(check_option(r1, "fromcallback", "x"));
    YAZ_CHECK(ZOOM_resultset_option_get(r1, "own") == own);

    ZOOM_connection_destroy(c);
    ZOOM_options_destroy(o);
    YAZ_CHECK(check_option(r1, "a", "a1"));
    YAZ_CHECK(check_option(r2, "a", "a2"));
    YAZ_CHECK(check_option(r2, "b", "b3"));
    ZOOM_resultset_destroy(r1);
    ZOOM_resultset_destroy(r2);
}

/* Release also copies the options if the connection is already destroyed */
static void check_release_after_connection(void)
{
    ZOOM_options o = ZOOM_options_create();
    ZOOM_options_set(o, "a", "a1");
    ZOOM_connection c = ZOOM_connection_create(o);
    c->async = 1; /* nothing is sent */
    ZOOM_resultset r = ZOOM_connection_search_pqf(c, "computer");

    ZOOM_connection_option_set(c, "b", "b1");
    const char *b = ZOOM_resultset_option_get(r, "b");
    ZOOM_connection_destroy(c);
    ZOOM_options_set(o, "a", "a2");
    YAZ_CHECK(check_option(r, "a", "a2")); /* not released yet */
    ZOOM_resultset_release(r);
    /* what the application got before release must remain valid, too */
    YAZ_CHECK(b && !strcmp(b, "b1"));
    const char *a = ZOOM_resultset_option_get(r, "a");
    ZOOM_options_set(o, "a", "a3");
    YAZ_CHECK(check_option(r, "a", "a2"));
    /* once is enough. What the application got must remain valid */
    ZOOM_resultset_release(r);
    YAZ_CHECK(ZOOM_resultset_option_get(r, "a") == a);

    ZOOM_options_destroy(o);
    ZOOM_resultset_destroy(r);
}

/* Options that are reached by many paths are only copied once. Otherwise
   this makes 2^40 copies */
static void check_shared_parents(void)
{
    ZOOM_options o = ZOOM_options_create();
    ZOOM_options_set(o, "a", "a1");
    for (int i = 0; i < 40; i++)
    {
        ZOOM_options p = o;
        o = ZOOM_options_create_with_parent2(p, p);
        ZOOM_options_destroy(p);
    }
    ZOOM_options d = ZOOM_options_dup(o);
    ZOOM_options old = ZOOM_options_detach(o);
    /* options that are not set would be looked up by all paths */
    YAZ_CHECK(!strcmp(ZOOM_options_get(o, "a"), "a1"));
    YAZ_CHECK(!strcmp(ZOOM_options_get(d, "a"), "a1"));
    ZOOM_options_destroy(old);
    ZOOM_options_destroy(o);
    ZOOM_options_destroy(d);
}

#if HAVE_THREADS
#define NO_SETS 500

static void *destroy_sets(void *arg)
{
    ZOOM_resultset *sets = (ZOOM_resultset *) arg;
    void *ret = arg;
    for (int i = 0; i < NO_SETS; i++)
    {
        if (!check_option(sets[i], "elementSetName", "F"))
            ret = 0;
        ZOOM_resultset_destroy(sets[i]);
    }
    return ret;
}

static void make_sets(ZOOM_connection c, ZOOM_query q, ZOOM_resultset *sets)
{
    for (int i = 0; i < NO_SETS; i++)
    {
        ZOOM_connection_option_set(c, "elementSetName", "F");
        sets[i] = ZOOM_connection_search(c, q);
        ZOOM_resultset_release(sets[i]);
        ZOOM_connection_option_set(c, "elementSetName", "B");
        ZOOM_connection_remove_tasks(c);
    }
}

/* One thread destroys released result sets while another uses the connection
   and the query that they were made from */
static void check_release_threads(void)
{
    static ZOOM_resultset sets[2][NO_SETS];
    char before[256], after[256];

    /* the memory counters are shared by the threads */
    nmem_get_status(before, sizeof(before));
    ZOOM_connection c = ZOOM_connection_create(0);
    ZOOM_query q = ZOOM_query_create();

    c->async = 1; /* nothing is sent */
    ZOOM_query_prefix(q, "computer");
    make_sets(c, q, sets[0]);
    for (int i = 0; i < 40; i++)
    {
        void *ret = 0;
        yaz_thread_t t = yaz_thread_create(destroy_sets, sets[i & 1]);
        make_sets(c, q, sets[!(i & 1)]);
        yaz_thread_join(&t, &ret);
        YAZ_CHECK(ret);
    }
    YAZ_CHECK(destroy_sets(sets[0]));
    ZOOM_query_destroy(q);
    ZOOM_connection_destroy(c);
    nmem_get_status(after, sizeof(after));
    YAZ_CHECK(!strcmp(before, after));
}

static void *use_options(void *arg)
{
    for (int i = 0; i < 2000; i++)
    {
        ZOOM_connection c = ZOOM_connection_create((ZOOM_options) arg);
        const char *v = ZOOM_connection_option_get(c, "a");
        if (!v || strcmp(v, "a1"))
            arg = 0;
        ZOOM_connection_destroy(c);
        if (!arg)
            break;
    }
    return arg;
}

/* Connections in different threads are made from the same options */
static void check_options_threads(void)
{
    ZOOM_options o = ZOOM_options_create();
    void *ret = 0;

    ZOOM_options_set(o, "a", "a1");
    yaz_thread_t t = yaz_thread_create(use_options, o);
    YAZ_CHECK(use_options(o));
    yaz_thread_join(&t, &ret);
    YAZ_CHECK(ret);
    YAZ_CHECK(!strcmp(ZOOM_options_get(o, "a"), "a1"));
    ZOOM_options_destroy(o);
}
#endif

int main(int argc, char **argv)
{
    YAZ_CHECK_INIT(argc, argv);
    YAZ_CHECK_LOG();
    check_response_after_release();
    check_options_after_release();
    check_release_after_connection();
    check_shared_parents();
#if HAVE_THREADS
    check_release_threads();
    check_options_threads();
#endif
    YAZ_CHECK_TERM;
}
