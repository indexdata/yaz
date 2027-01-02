/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <string.h>
#include <yaz/test.h>
#include <yaz/xmalloc.h>
#include <yaz/oid_db.h>
#include "../src/session.h"

static const int *input;
static int input_num, input_pos;
static int responses;

static int delete_sets(void *handle, bend_delete_rr *rr)
{
    rr->delete_status = Z_DeleteStatus_success;
    return 0;
}

static int es_requests;

static int esrequest(void *handle, bend_esrequest_rr *rr)
{
    YAZ_CHECK(rr->esr->taskSpecificParameters &&
              !rr->esr->taskSpecificParameters->direct_reference);
    es_requests++;
    return 0;
}

static bend_initresult *init(bend_initrequest *rr)
{
    static bend_initresult result;
    rr->bend_delete = delete_sets;
    rr->bend_esrequest = esrequest;
    return &result;
}

/* In-memory COMSTACK: each call delivers the next APDU of one input event. */
static int get(COMSTACK cs, char **buf, int *size)
{
    ODR enc = odr_createmem(ODR_ENCODE);
    Z_APDU *apdu = zget_APDU(enc, input[input_pos++]);
    char *pdu;
    int len = 0;
    if (apdu->which == Z_APDU_extendedServicesRequest)
    {   /* task parameters without the optional direct-reference */
        Z_ExtendedServicesRequest *es = apdu->u.extendedServicesRequest;
        es->packageType = odr_oiddup(enc, yaz_oid_extserv_database_update);
        es->taskSpecificParameters =
            z_ext_record_oid(enc, yaz_oid_recsyn_usmarc, "abc", 3);
        es->taskSpecificParameters->direct_reference = 0;
    }
    YAZ_CHECK(z_APDU(enc, &apdu, 0, 0));
    pdu = odr_getbuf(enc, &len, 0);
    xfree(*buf);
    *buf = xmalloc(len);
    memcpy(*buf, pdu, len);
    *size = len;
    odr_destroy(enc);
    return len;
}

static int more(COMSTACK cs)
{
    return input_pos < input_num;
}

static int put(COMSTACK cs, char *buf, int size)
{
    YAZ_CHECK(size > 0);
    responses++;
    return 0;
}

static const char *addrstr(COMSTACK cs)
{
    return "127.0.0.1";
}

/* Request structures that have been released and wait for reuse. */
static int idle_requests(association *assoc)
{
    request *req;
    int n = 0;
    for (req = assoc->incoming.list; req; req = req->next)
        n++;
    return n;
}

/* Pass the APDUs in one input event. Returns the number of responses. */
static int exchange(association *assoc, const int *apdus, int num)
{
    responses = 0;
    input = apdus;
    input_num = num;
    input_pos = 0;
    ir_session(assoc->client_chan, EVENT_INPUT);
    YAZ_CHECK_EQ(input_pos, num);
    while (request_head(&assoc->outgoing))
    {
        YAZ_CHECK_EQ(assoc->outgoing.num, 1);
        ir_session(assoc->client_chan, EVENT_OUTPUT);
    }
    YAZ_CHECK(!request_head(&assoc->incoming));
    return responses;
}

static void tst_no_response(void)
{
    static const int init_only[] = { Z_APDU_initRequest };
    static const int es_only[] = { Z_APDU_extendedServicesRequest };
    static const int trigger_only[] = { Z_APDU_triggerResourceControlRequest };
    static const int trigger_first[] = {
        Z_APDU_triggerResourceControlRequest,
        Z_APDU_triggerResourceControlRequest,
        Z_APDU_deleteResultSetRequest
    };
    static const int trigger_last[] = {
        Z_APDU_deleteResultSetRequest,
        Z_APDU_triggerResourceControlRequest
    };
    static const int close_first[] = {
        Z_APDU_close,
        Z_APDU_triggerResourceControlRequest,
        Z_APDU_deleteResultSetRequest
    };
    struct comstack cs;
    IOCHAN chan = iochan_create(-1, ir_session, EVENT_INPUT, 0);
    association *assoc;
    int i;

    memset(&cs, 0, sizeof(cs));
    cs.protocol = PROTO_Z3950;
    cs.f_get = get;
    cs.f_more = more;
    cs.f_put = put;
    cs.f_addrstr = addrstr;
    assoc = create_association(chan, &cs, 0);
    assoc->cs_get_mask = EVENT_INPUT;
    iochan_setdata(chan, assoc);

    YAZ_CHECK_EQ(exchange(assoc, init_only, 1), 1);
    YAZ_CHECK_EQ(idle_requests(assoc), 1);

    YAZ_CHECK_EQ(exchange(assoc, es_only, 1), 1);
    YAZ_CHECK_EQ(es_requests, 1);

    /* triggerResourceControl has no response. The request behind it is
       still handled, and it does not follow the response ahead of it. */
    YAZ_CHECK_EQ(exchange(assoc, trigger_first, 3), 1);
    YAZ_CHECK_EQ(exchange(assoc, trigger_last, 2), 1);
    for (i = 0; i < 10; i++)
        YAZ_CHECK_EQ(exchange(assoc, trigger_only, 1), 0);
    /* Only one released request is cached; the others are freed. */
    YAZ_CHECK_EQ(idle_requests(assoc), 1);

    /* Close is answered; the requests behind it are purged and released */
    YAZ_CHECK_EQ(exchange(assoc, close_first, 3), 1);
    YAZ_CHECK_EQ(idle_requests(assoc), 1);

    destroy_association(assoc);
    xfree(chan);
}

/* The last APDU makes the server close, but its Close can not be encoded */
static void tst_close_not_encoded(const int *apdus, int num)
{
    static const int init_only[] = { Z_APDU_initRequest };
    struct comstack cs;
    IOCHAN chan = iochan_create(-1, ir_session, EVENT_INPUT, 0);
    association *assoc;

    memset(&cs, 0, sizeof(cs));
    cs.protocol = PROTO_Z3950;
    cs.f_get = get;
    cs.f_more = more;
    cs.f_put = put;
    cs.f_addrstr = addrstr;
    assoc = create_association(chan, &cs, 0);
    assoc->cs_get_mask = EVENT_INPUT;
    iochan_setdata(chan, assoc);

    YAZ_CHECK_EQ(exchange(assoc, init_only, 1), 1);

    /* The 17 bytes of "Bad APDU received" end inside a UCS-4 unit */
    YAZ_CHECK_EQ(odr_set_charset(assoc->encode, "UTF-8", "UCS4"), 0);
    assoc->version = 3;
    YAZ_CHECK_EQ(exchange(assoc, apdus, num), num - 1);

    /* No response is pending and a request is back on the free list */
    YAZ_CHECK(!request_head(&assoc->outgoing));
    YAZ_CHECK_EQ(assoc->cs_put_mask, 0);
    YAZ_CHECK_EQ(assoc->state, ASSOC_DEAD);
    YAZ_CHECK_EQ(chan->force_event, EVENT_TIMEOUT);
    YAZ_CHECK_EQ(idle_requests(assoc), 1);

    destroy_association(assoc);
    xfree(chan);
}

/* Stand-in for a TLS accept: cs->user tells what the next step blocks on. */
static COMSTACK accept_step(COMSTACK cs)
{
    cs->io_pending = *(unsigned *) cs->user;
    return cs;
}

static void tst_accept_mask(void)
{
    struct comstack cs;
    IOCHAN chan = iochan_create(-1, ir_session, EVENT_INPUT, 0);
    association *assoc;
    unsigned want;

    memset(&cs, 0, sizeof(cs));
    cs.protocol = PROTO_Z3950;
    cs.f_accept = accept_step;
    cs.user = &want;
    assoc = create_association(chan, &cs, 0);
    assoc->cs_accept_mask = EVENT_INPUT;
    iochan_setdata(chan, assoc);

    /* The channel may only wait for the event that cs_accept needs next */
    want = CS_WANT_WRITE;
    ir_session(chan, EVENT_INPUT);
    YAZ_CHECK_EQ(iochan_getflags(chan), EVENT_OUTPUT);
    want = CS_WANT_READ;
    ir_session(chan, EVENT_OUTPUT);
    YAZ_CHECK_EQ(iochan_getflags(chan), EVENT_INPUT);
    want = CS_WANT_WRITE;
    ir_session(chan, EVENT_INPUT);
    YAZ_CHECK_EQ(iochan_getflags(chan), EVENT_OUTPUT);
    want = 0;
    ir_session(chan, EVENT_OUTPUT);
    YAZ_CHECK_EQ(iochan_getflags(chan), EVENT_INPUT);
    YAZ_CHECK_EQ(assoc->cs_accept_mask, 0);
    YAZ_CHECK_EQ(assoc->cs_get_mask, EVENT_INPUT);

    destroy_association(assoc);
    xfree(chan);
}

int main(int argc, char **argv)
{
    static const int bad_last[] = {
        Z_APDU_deleteResultSetRequest,
        Z_APDU_initResponse
    };
    YAZ_CHECK_INIT(argc, argv);
    YAZ_CHECK_LOG();
    statserv_getcontrol()->bend_init = init;
    tst_no_response();
    tst_close_not_encoded(bad_last, 2);
    tst_close_not_encoded(bad_last + 1, 1);
    tst_accept_mask();
    YAZ_CHECK_TERM;
}
