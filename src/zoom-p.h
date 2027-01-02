/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
/**
 * \file zoom-p.h
 * \brief Internal header for ZOOM implementation
 */
#include <yaz/proto.h>
#include <yaz/oid_db.h>
#include <yaz/comstack.h>
#include <yaz/wrbuf.h>
#include <yaz/zoom.h>
#include <yaz/srw.h>
#include <yaz/cookie.h>
#include <yaz/mutex.h>
#include <yaz/odr.h>
#if HAVE_LIBMEMCACHED
#include <libmemcached/memcached.h>
#endif
#if HAVE_HIREDIS
#include <hiredis/hiredis.h>
#endif

typedef struct ZOOM_Event_p *ZOOM_Event;

typedef enum {
    zoom_sru_error,
    zoom_sru_soap,
    zoom_sru_get,
    zoom_sru_post,
    zoom_sru_solr
} zoom_sru_mode;


typedef struct ZOOM_task_p *ZOOM_task;

#define STATE_IDLE 0
#define STATE_CONNECTING 1
#define STATE_ESTABLISHED 2

struct ZOOM_connection_p {
    enum oid_proto proto;
    COMSTACK cs;
    char *host_port; /* without the login for a CONNECT proxy */
    char *connect_auth; /* user:password for CONNECT proxy of host_port */
    WRBUF session_key; /* what cs was made with; NULL if there is no session,
                          say because Init was rejected */
    WRBUF target_key; /* same, but for the last call of connect */
    int error;
    char *addinfo;
    char *diagset;
    int state;
    int mask;
    int reconnect_ok;
    ODR odr_in;
    ODR odr_out;
    ODR odr_print;
    ODR odr_save;

    char *buf_in;
    int len_in;
    char *buf_out;
    int len_out;
    char *proxy;
    char *tproxy;
    int proxy_mode;
    int check_cert;
    char *charset;
    char *lang;
    char *cookie_out;
    char *cookie_in;
    char *client_IP;
    char *sru_version;
    char *sru_version_option; /* set by the application; null when unset */

    char *user;
    char *group;
    char *password;
    int url_authentication;

    int async;
    int support_named_resultsets;
    int last_event;
    int cert_used; /* client certificate was given for cs */
    WRBUF init_other_info; /* otherInfo of Init; NULL if it is not sent */
    int request_sent; /* Z_APDU_.. of request awaiting response; 0 if none */

    int maximum_record_size;
    int preferred_message_size;

    ZOOM_task tasks;
    ZOOM_options options;
    ZOOM_resultset resultsets;
    ZOOM_Event m_queue_front;
    ZOOM_Event m_queue_back;
    zoom_sru_mode sru_mode;
    int no_redirects; /* 0 for no redirects. >0 for number of redirects */
    yaz_cookies_t cookies;
    char *location;
    char *peer_url; /* URL of last connect. Cookies are from its origin */

    int log_details;
    int log_api;
    WRBUF saveAPDU_wrbuf;
#if HAVE_LIBMEMCACHED
    memcached_st *mc_st;
#endif
#if HAVE_HIREDIS
    redisContext *redis_c;
#endif
    int expire_search;
    int expire_record;
};

typedef struct ZOOM_record_cache_p *ZOOM_record_cache;

#define RECORD_HASH_SIZE  131

struct ZOOM_resultset_p {
    Z_SortKeySpecList *r_sort_spec;
    ZOOM_query query;
    int refcount;
    Odr_int size;
    int step;
    int piggyback;
    char *setname;
    ODR odr;
    ODR record_odr; /* cache entries and the records they refer to */
    ZOOM_record_cache *record_hash;
    size_t record_hash_size; /* buckets; initially RECORD_HASH_SIZE */
    size_t record_hash_count; /* records in all buckets */
    ZOOM_options options;
    ZOOM_options old_options; /* holds what options inherited from before
                                 release, 0 if not released. Not read, but
                                 the application may have values from it */
    ZOOM_connection connection;
    char **databaseNames;
    int num_databaseNames;
    YAZ_MUTEX mutex;
    ZOOM_resultset next;
    char *req_facets;
    ZOOM_facet_field *res_facets;
    int num_res_facets;
    char **facets_names; /* redundant. For ZOOM_resultset_facets_names only */
    WRBUF mc_key; /* key in memcached/redis; NULL if not to be shared */
    WRBUF mc_contents; /* if no longer shared: key of hit count and records
                          that are from the cache; otherwise NULL */
    int hitcount_pending; /* hit count is shared when sort has succeeded */
    Z_OtherInformation *hitcount_oi; /* to be shared with it; part of odr */
    const char *hitcount_precision; /* as above, but static */
    int live_set; /* 0=no hit count, 1=cached hit, 2=hits + real set,
                     3=hits, but real set is replaced by a later search,
                       or was for another session,
                     4=as 3, but that search is not answered yet */
};

struct facet_term_p {
    char *term;
    Odr_int frequency;
};

struct ZOOM_facet_field_p {
    char *facet_name;
    int num_terms;
    struct facet_term_p *facet_terms;
};

struct ZOOM_scanset_p {
    int refcount;
    ODR odr;
    ZOOM_options options;
    ZOOM_connection connection;
    ZOOM_query query;
    Z_ScanResponse *scan_response;
    Z_SRW_scanResponse *srw_scan_response;

    char **databaseNames;
    int num_databaseNames;
};

struct ZOOM_package_p {
    int refcount;
    ODR odr_out;
    ZOOM_options options;
    ZOOM_connection connection;
    char *buf_out;
    int len_out;
};

struct ZOOM_task_p {
    int running;
    int which;
    union {
#define ZOOM_TASK_SEARCH 1
        struct {
            Odr_int count;
            Odr_int start;
            ZOOM_resultset resultset;
            char *syntax;
            char *elementSetName;
            char *schema;
        } search;
#define ZOOM_TASK_CONNECT 3
#define ZOOM_TASK_SCAN 4
        struct {
            ZOOM_scanset scan;
        } scan;
#define ZOOM_TASK_PACKAGE 5
        ZOOM_package package;
#define ZOOM_TASK_SORT 6
        struct {
            ZOOM_resultset resultset;
            ZOOM_query q;
        } sort;
    } u;
    ZOOM_task next;
};

typedef enum {
    zoom_pending,
    zoom_complete
} zoom_ret;

void ZOOM_options_addref (ZOOM_options opt);
ZOOM_options ZOOM_options_detach(ZOOM_options opt);

void ZOOM_handle_Z3950_apdu(ZOOM_connection c, Z_APDU *apdu);

void ZOOM_set_dset_error(ZOOM_connection c, int error,
                         const char *dset,
                         const char *addinfo, const char *addinfo2);

void ZOOM_set_dset_error2(ZOOM_connection c, Odr_int error, int error2,
                          const char *dset,
                          const char *addinfo, const char *addinfo2);
void ZOOM_set_error(ZOOM_connection c, int error, const char *addinfo);

ZOOM_Event ZOOM_Event_create(int kind);
void ZOOM_connection_put_event(ZOOM_connection c, ZOOM_Event event);

zoom_ret ZOOM_connection_Z3950_search(ZOOM_connection c);
zoom_ret ZOOM_connection_Z3950_send_scan(ZOOM_connection c);
zoom_ret ZOOM_send_buf(ZOOM_connection c);
zoom_ret send_Z3950_sort(ZOOM_connection c, ZOOM_resultset resultset);
char **ZOOM_connection_get_databases(ZOOM_connection con, ZOOM_options options,
                                     int *num, ODR odr);
zoom_ret ZOOM_connection_Z3950_send_init(ZOOM_connection c);

ZOOM_task ZOOM_connection_add_task(ZOOM_connection c, int which);
void ZOOM_connection_remove_task(ZOOM_connection c);
void ZOOM_connection_remove_tasks(ZOOM_connection c);
WRBUF ZOOM_connection_session_key(ZOOM_connection c, const char *logical_url);
int ZOOM_test_reconnect(ZOOM_connection c);

ZOOM_record ZOOM_record_cache_lookup(ZOOM_resultset r, int pos,
                                     const char *syntax,
                                     const char *elementSetName,
                                     const char *schema);
void ZOOM_record_cache_add(ZOOM_resultset r, Z_NamePlusRecord *npr,
                           int pos,
                           const char *syntax, const char *elementSetName,
                           const char *schema,
                           Z_SRW_diagnostic *diag);

Z_Query *ZOOM_query_get_Z_Query(ZOOM_query s);
Z_SortKeySpecList *ZOOM_query_get_sortspec(ZOOM_query s);
ZOOM_query ZOOM_query_snapshot(ZOOM_query s);
const char *ZOOM_query_get_query_string(ZOOM_query s);
const char *ZOOM_query_get_sru11(ZOOM_query s);
void ZOOM_query_get_hash(ZOOM_query s, WRBUF w);
int ZOOM_query_refers_to_set(ZOOM_query s);

int ZOOM_uri_to_code(const char *uri);
int ZOOM_connection_is_http(ZOOM_connection c);

zoom_ret ZOOM_connection_srw_send_search(ZOOM_connection c);
zoom_ret ZOOM_connection_srw_send_scan(ZOOM_connection c);

int ZOOM_handle_sru(ZOOM_connection c, Z_HTTP_Response *hres,
                    zoom_ret *cret, char **addinfo);

void ZOOM_set_HTTP_error(ZOOM_connection c, int error,
                         const char *addinfo, const char *addinfo2);

ZOOM_Event ZOOM_connection_get_event(ZOOM_connection c);
void ZOOM_connection_remove_events(ZOOM_connection c);
void ZOOM_Event_destroy(ZOOM_Event event);
zoom_ret ZOOM_send_GDU(ZOOM_connection c, Z_GDU *gdu);
void ZOOM_handle_facet_list(ZOOM_resultset r, Z_FacetList *fl);

void ZOOM_memcached_init(ZOOM_connection c);
int ZOOM_memcached_configure(ZOOM_connection c);
void ZOOM_memcached_destroy(ZOOM_connection c);
void ZOOM_memcached_resultset(ZOOM_resultset r);
void ZOOM_memcached_detach(ZOOM_resultset r);
int ZOOM_memcached_revalidate(ZOOM_connection c, ZOOM_resultset r);
void ZOOM_memcached_init_sent(ZOOM_connection c);
void ZOOM_key_other_info(WRBUF w, ZOOM_connection c);
void ZOOM_memcached_search(ZOOM_connection c, ZOOM_resultset r);
void ZOOM_memcached_hitcount(ZOOM_connection c, ZOOM_resultset result,
                             Z_OtherInformation *oi, const char *precision);
void ZOOM_memcached_record_key(WRBUF w, ZOOM_resultset r, int pos,
                               const char *syntax, const char *elementSetName,
                               const char *schema);
void ZOOM_memcached_add(ZOOM_resultset r, Z_NamePlusRecord *npr,
                        int pos,
                        const char *syntax, const char *elementSetName,
                        const char *schema,
                        Z_SRW_diagnostic *diag);
Z_NamePlusRecord *ZOOM_memcached_lookup(ZOOM_resultset r, int pos,
                                        const char *syntax,
                                        const char *elementSetName,
                                        const char *schema);
ZOOM_record ZOOM_record_cache_lookup_i(ZOOM_resultset r, Odr_int pos,
                                       const char *syntax,
                                       const char *elementSetName,
                                       const char *schema);
void ZOOM_handle_facet_result(ZOOM_connection c, ZOOM_resultset r,
                              Z_OtherInformation *o);
void ZOOM_handle_search_result(ZOOM_connection c, ZOOM_resultset resultset,
                               Z_OtherInformation *o);

void ZOOM_options_set_odr_int(ZOOM_options opt, const char *name, Odr_int value);
void ZOOM_options_remove_prefix(ZOOM_options opt, const char *prefix);


/*
 * Local variables:
 * c-basic-offset: 4
 * c-file-style: "Stroustrup"
 * indent-tabs-mode: nil
 * End:
 * vim: shiftwidth=4 tabstop=8 expandtab
 */

