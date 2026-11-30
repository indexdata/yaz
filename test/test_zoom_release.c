/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif
#include <yaz/test.h>
#include <yaz/diagbib1.h>
#include "../src/zoom-p.h"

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

int main(int argc, char **argv)
{
    YAZ_CHECK_INIT(argc, argv);
    YAZ_CHECK_LOG();
    check_response_after_release();
    YAZ_CHECK_TERM;
}
