/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif
#include <string.h>
#include <yaz/comstack.h>
#include <yaz/srw.h>
#include <yaz/tcpip.h>
#include <yaz/yaz-util.h>
#include <yaz/test.h>

static int refuse_connect;
static int target_protocol = PROTO_Z3950;
static int num_sent;
static int last_sent; /* Z_APDU_.. or -1 if not a Z39.50 package */
static int num_sru_updates; /* SRU updates sent with expected content */

static COMSTACK test_create_host2(const char *vhost, int flags, void **vp,
                                  const char *proxy_host, int *proxy_mode);

/* Run client commands with a connection that does not use the network */
/* config.h is already loaded and has no include guard. */
#undef HAVE_CONFIG_H
#define main client_main
#define cs_create_host2 test_create_host2
#include "../client/client.c"
#undef cs_create_host2
#undef main

static int test_connect(COMSTACK cs, void *address)
{
    return 0;
}

#if YAZ_HAVE_XML2
/* Checks an update made by cmd_update("insert 1 abc") */
static void check_sru_update(ODR odr)
{
    Z_GDU *gdu = 0;
    Z_SRW_PDU *sr = 0;
    Z_SOAP *soap = 0;
    char *charset = 0;

    YAZ_CHECK(z_GDU(odr, &gdu, 0, 0));
    if (!gdu || gdu->which != Z_GDU_HTTP_Request
        || yaz_srw_decode(gdu->u.HTTP_Request, &sr, &soap, odr, &charset)
        || !sr || sr->which != Z_SRW_update_request)
    {
        YAZ_CHECK(!"SRU update request");
        return;
    }
    Z_SRW_updateRequest *req = sr->u.update_request;
    int id_ok = req->recordId && !strcmp(req->recordId, "1");
    int record_ok = req->record && req->record->recordData_len == 3
        && !memcmp(req->record->recordData_buf, "abc", 3);

    YAZ_CHECK(id_ok);
    YAZ_CHECK(record_ok);
    if (id_ok && record_ok)
        num_sru_updates++;
}
#endif

static int test_put(COMSTACK cs, char *buf, int size)
{
    ODR odr = odr_createmem(ODR_DECODE);
    Z_APDU *apdu = 0;

    odr_setbuf(odr, buf, size, 0);
    num_sent++;
#if YAZ_HAVE_XML2
    if (cs->protocol == PROTO_HTTP)
    {
        last_sent = -1;
        check_sru_update(odr);
        odr_destroy(odr);
        return 0;
    }
#endif
    last_sent = z_APDU(odr, &apdu, 0, 0) ? apdu->which : -1;
    odr_destroy(odr);
    return 0;
}

/* A target with target_protocol, or one that can not be resolved */
static COMSTACK test_create_host2(const char *vhost, int flags, void **vp,
                                  const char *proxy_host, int *proxy_mode)
{
    COMSTACK cs;

    *vp = 0;
    *proxy_mode = 0;
    if (refuse_connect)
        return 0;
    cs = cs_createbysocket(-1, tcpip_type, flags, target_protocol);
    YAZ_CHECK(cs);
    if (cs)
    {
        cs->f_connect = test_connect;
        cs->f_put = test_put;
    }
    return cs;
}

/* not connected; the previous connection used this protocol */
static void disconnected(int previous_protocol)
{
    close_session();
    protocol = previous_protocol;
    num_sent = 0;
    last_sent = -1;
    num_sru_updates = 0;
}

#if YAZ_HAVE_XML2
/* An SRU command connects, but the target is Z39.50. Only Init is sent */
static void tst_sru_to_z3950(void)
{
    static const struct {
        int (*cmd)(const char *arg);
        const char *arg;
    } cmds[] = {
        {cmd_update, "insert 1 abc"},
        {cmd_find, "computer"},
        {cmd_show, "1"},
        {cmd_scan, "computer"},
        {cmd_explain, ""}
    };
    size_t i;

    for (i = 0; i < sizeof(cmds) / sizeof(*cmds); i++)
    {
        disconnected(PROTO_HTTP);
        YAZ_CHECK_EQ(cmds[i].cmd(cmds[i].arg), 0);
        YAZ_CHECK_EQ(num_sent, 1);
        YAZ_CHECK_EQ(last_sent, Z_APDU_initRequest);
    }
    /* update can be repeated, now for Z39.50 */
    disconnected(PROTO_HTTP);
    YAZ_CHECK_EQ(cmd_update("insert 1 abc"), 0);
    YAZ_CHECK_EQ(cmd_update("insert 1 abc"), 2);
    YAZ_CHECK_EQ(num_sent, 2);
    YAZ_CHECK_EQ(last_sent, Z_APDU_extendedServicesRequest);
}
#endif

#if YAZ_HAVE_XML2
/* Connecting must not discard the record ID and the record of the update */
static void tst_sru_reconnect(void)
{
    target_protocol = PROTO_HTTP;
    disconnected(PROTO_HTTP);
    YAZ_CHECK_EQ(cmd_update("insert 1 abc"), 2);
    YAZ_CHECK_EQ(num_sent, 1);
    YAZ_CHECK_EQ(num_sru_updates, 1);
    target_protocol = PROTO_Z3950;
}
#endif

/* The record of an update that is not sent must not be kept */
static void tst_update_not_connected(int previous_protocol)
{
    int i;

    disconnected(previous_protocol);
    refuse_connect = 1;
    for (i = 0; i < 3; i++)
    {
        cmd_update("insert 1 abc");
        YAZ_CHECK_EQ(odr_total(out), 0);
    }
    YAZ_CHECK_EQ(num_sent, 0);
    refuse_connect = 0;
}

static long file_size(const char *fname)
{
    long sz = -1;
    FILE *f = fopen(fname, "rb");

    if (f)
    {
        if (!fseek(f, 0L, SEEK_END))
            sz = ftell(f);
        fclose(f);
    }
    return sz;
}

/* Displays a record of unknown type. Returns number of bytes that it adds to
   stderr, which is the file fname */
static long display_unknown(const char *fname)
{
    Z_External *r = (Z_External *) odr_malloc(in, sizeof(*r));
    long before;

    memset(r, 0, sizeof(*r));
    r->direct_reference = odr_oiddup(in, yaz_oid_userinfo_oclc_userinfo);
    r->which = Z_External_single;
    r->u.single_ASN1_type = odr_create_Odr_oct(in, "abc", 3);

    fflush(stderr);
    before = file_size(fname);
    display_record(r);
    record_last = 0;
    fflush(stderr);
    return file_size(fname) - before;
}

/* Records are printed to stderr when the APDU log has been closed.
   stderr is not restored, so this must be the last test */
static void tst_closed_apdufile(void)
{
    static const char *err_fname = "test_client_connect_stderr.log";
    static const char *apdu_fname = "test_client_connect_apdu.log";
    /* log turned off; log that can not be opened */
    static const char *args[] = {"", "test_client_connect.none/apdu.log"};
    size_t i;

    if (!freopen(err_fname, "w", stderr))
    {
        YAZ_CHECK(!"freopen");
        return;
    }
    for (i = 0; i < sizeof(args) / sizeof(*args); i++)
    {
        remove(apdu_fname);
        cmd_set_apdufile(apdu_fname);
        YAZ_CHECK(apdu_file);
        /* in the log while that is open */
        YAZ_CHECK_EQ(display_unknown(err_fname), 0);

        cmd_set_apdufile(args[i]);
        YAZ_CHECK(!apdu_file);
        long log_size = file_size(apdu_fname);
        YAZ_CHECK(log_size > 0);
        YAZ_CHECK(display_unknown(err_fname) > 0);
        YAZ_CHECK_EQ(file_size(apdu_fname), log_size);
    }
    remove(apdu_fname);
}

int main(int argc, char **argv)
{
    int i;

    YAZ_CHECK_INIT(argc, argv);
    YAZ_CHECK_LOG();
    cur_host = wrbuf_alloc();
    wrbuf_puts(cur_host, "target.example");
    peer_url = wrbuf_alloc();
    out = odr_createmem(ODR_ENCODE);
    in = odr_createmem(ODR_DECODE);
    print = odr_createmem(ODR_PRINT);
    for (i = 0; i < maxOtherInfosSupported; i++)
        extraOtherInfos[i].oid[0] = -1;
    set_base("Default");
    auto_wait = 0; /* there is no response */

#if YAZ_HAVE_XML2
    tst_sru_to_z3950();
    tst_sru_reconnect();
    tst_update_not_connected(PROTO_HTTP);
#endif
    tst_update_not_connected(PROTO_Z3950);
    tst_closed_apdufile();

    close_session();
    odr_destroy(print);
    odr_destroy(in);
    odr_destroy(out);
    wrbuf_destroy(peer_url);
    wrbuf_destroy(cur_host);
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
