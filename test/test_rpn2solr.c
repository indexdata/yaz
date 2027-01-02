/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <stdlib.h>
#include <stdio.h>

#include <yaz/test.h>
#include <yaz/log.h>
#include <yaz/rpn2solr.h>
#include <yaz/wrbuf.h>
#include <yaz/pquery.h>

static int compare(solr_transform_t ct, const char *pqf, const char *solr)
{
    int ret = 0;
    ODR odr = odr_createmem(ODR_ENCODE);
    WRBUF w = wrbuf_alloc();
    Z_RPNQuery *q = p_query_rpn(odr, pqf);

    if (q)
    {
        int r = solr_transform_rpn2solr_wrbuf(ct, w, q);

        if (r != 0)
        {
            /* transform error */
            yaz_log(YLOG_LOG, "%s -> Error %d", pqf, r);
            if (!solr) /* also expected error? */
                ret = 1;
        }
        else if (r == 0)
        {
            yaz_log(YLOG_LOG, "%s -> %s", pqf, wrbuf_cstr(w));
            if (solr && !strcmp(wrbuf_cstr(w), solr))
                ret = 1;
            else
            {
                yaz_log(YLOG_WARN, " expected: %s", solr ? solr : "null");
                yaz_log(YLOG_WARN, " got:      %s", wrbuf_cstr(w));
            }
        }
    }
    wrbuf_destroy(w);
    odr_destroy(odr);
    return ret;
}

/* query must fail without additional info */
static int no_addinfo(solr_transform_t ct, const char *pqf)
{
    int ret = 0;
    ODR odr = odr_createmem(ODR_ENCODE);
    WRBUF w = wrbuf_alloc();
    Z_RPNQuery *q = p_query_rpn(odr, pqf);

    if (q)
    {
        const char *addinfo = "";
        int r = solr_transform_rpn2solr_wrbuf(ct, w, q);

        if (r != 0 && solr_transform_error(ct, &addinfo) == r && !addinfo)
            ret = 1;
        else
            yaz_log(YLOG_WARN, "%s -> %d addinfo: %s", pqf, r,
                    addinfo ? addinfo : "null");
    }
    wrbuf_destroy(w);
    odr_destroy(odr);
    return ret;
}

static void tst1(void)
{
    solr_transform_t ct = solr_transform_create();

    YAZ_CHECK(compare(ct, "@or a @and b c", "a OR (b AND c)"));
    YAZ_CHECK(compare(ct, "abc", "abc"));
    YAZ_CHECK(compare(ct, "\"a b c\"", "\"a b c\""));
    YAZ_CHECK(compare(ct, "\"\"", "\"\""));
    YAZ_CHECK(compare(ct, "@and \"a\\nOR\\tb\" c", "\"a\nOR\tb\" AND c"));
    YAZ_CHECK(compare(ct, "@not a b", "a AND NOT b"));
    YAZ_CHECK(compare(ct, "@and @or a b c", "(a OR b) AND c"));
    YAZ_CHECK(compare(ct, "@and a b", "a AND b"));
    YAZ_CHECK(compare(ct, "@or a b", "a OR b"));
    YAZ_CHECK(compare(ct, "@or a @and b c", "a OR (b AND c)"));
    YAZ_CHECK(compare(ct, "@or @and a b @and c d", "(a AND b) OR (c AND d)"));
    YAZ_CHECK(compare(ct, "@or @or a b @or c d", "(a OR b) OR (c OR d)"));
    YAZ_CHECK(compare(ct, "@or @or @or a b @or c d @or e f", "((a OR b) OR (c OR d)) OR (e OR f)"));
    YAZ_CHECK(compare(ct, "@and @and a b @and c d", "(a AND b) AND (c AND d)"));
    YAZ_CHECK(compare(ct, "@attr 1=field abc", "field:abc"));
    YAZ_CHECK(compare(ct, "@attr 1=field \"a b c\"", "field:\"a b c\""));
    YAZ_CHECK(compare(ct, "@attr 1=4 abc", 0)); /* should fail */
    /* string use attribute must be a plain field name */
    YAZ_CHECK(compare(ct, "@attr 1=dc-title abc", "dc-title:abc"));
    YAZ_CHECK(compare(ct, "@attr \"1=a:b OR c\" abc", 0));
    YAZ_CHECK(compare(ct, "@attr 1=a:b abc", 0));
    YAZ_CHECK(compare(ct, "@attr 1=-a abc", 0));
    YAZ_CHECK(compare(ct, "@attr 1=a\xE3\x80\x80OR\xE3\x80\x80title abc", 0));
    YAZ_CHECK(compare(ct, "@attr 1=\xC3\xA5r abc", "\xC3\xA5r:abc"));
    /* nor may it be a magic field name */
    YAZ_CHECK(compare(ct, "@attr 1=_query_ abc", 0));
    YAZ_CHECK(compare(ct, "@attr 1=_val_ abc", 0));
    YAZ_CHECK(compare(ct, "@or a @attr 1=_query_ @attr 2=4 abc", 0));
    YAZ_CHECK(compare(ct, "@attr 1=\xE3\x80\x80_query_ abc", 0));
    YAZ_CHECK(compare(ct, "@attr 1=a\xE2\x80\x83_val_ abc", 0));
    YAZ_CHECK(compare(ct, "@attr 1=_text_ abc", "_text_:abc"));

    /* Solr takes U+3000 (ideographic space) for white space too */
    YAZ_CHECK(compare(ct, "@and c a\xE3\x80\x80OR\xE3\x80\x80x",
                      "c AND \"a\xE3\x80\x80OR\xE3\x80\x80x\""));
    YAZ_CHECK(compare(ct, "@attr 1=field \xE3\\\\\x80\\\\\x80x",
                      "field:\"\xE3\x80\x80x\""));
    YAZ_CHECK(compare(ct, "@and @attr 2=4 \xE3\x80\x80x @attr 2=2 y",
                      "[\"\xE3\x80\x80x\" TO y]"));
    YAZ_CHECK(compare(ct, "\xE3\x80\x81", "\xE3\x80\x81"));
    YAZ_CHECK(compare(ct, "@attr 1=field a\xE2\x80\x83OR",
                      "field:\"a\xE2\x80\x83OR\""));

    /* operand before the one that fails is not part of addinfo */
    YAZ_CHECK(no_addinfo(ct, "@and @attr 1=field secret @attr 2=100 abc"));
    YAZ_CHECK(no_addinfo(ct, "@and @attr 1=field secret @set 1"));
    YAZ_CHECK(no_addinfo(ct, "@prox 0 1 0 2 k 2 secret abc"));

    solr_transform_define_pattern(ct, "index.title", "1=4");
    YAZ_CHECK(compare(ct, "@attr 1=4 abc", "title:abc"));

    solr_transform_define_pattern(ct, "index.foo", "1=bar");
    YAZ_CHECK(compare(ct, "@attr 1=bar abc", "foo:abc"));

    /* the configuration may still name a magic field */
    solr_transform_define_pattern(ct, "index._query_", "1=nested");
    YAZ_CHECK(compare(ct, "@attr 1=nested abc", "_query_:abc"));

    /* Truncation */
    YAZ_CHECK(compare(ct, "@attr 5=1 water", "water*"));
    YAZ_CHECK(compare(ct, "@attr 5=2 water", "*water"));
    YAZ_CHECK(compare(ct, "@attr 5=3 water", "*water*"));
    YAZ_CHECK(compare(ct, "@attr 5=100 water", "water"));
    YAZ_CHECK(compare(ct, "@attr 5=101 water", 0));
    YAZ_CHECK(compare(ct, "@attr 5=104 w#ter", "w?ter"));
    YAZ_CHECK(compare(ct, "@attr 5=104 w#t?r", "w?t*r"));
    YAZ_CHECK(compare(ct, "@attr 5=104 w#te?", "w?te*"));
    YAZ_CHECK(compare(ct, "@attr 5=104 w\\#te?", "w?te*")); /* PQF eats # */
    YAZ_CHECK(compare(ct, "@attr 5=104 w\\\\#te?", "w#te*"));

    /* reserved characters */
    YAZ_CHECK(compare(ct, "@attr 5=104 \\\"\\\\\\\\",
                      "\\\"" "\\\\"));
    YAZ_CHECK(compare(ct, "@attr 5=104 \\\"\\\\\\\\\\\"",
                      "\\\"" "\\\\" "\\\""));
    YAZ_CHECK(compare(ct, "@attr 5=104 \\\"\\\\", "\\\"\\\\"));

    YAZ_CHECK(compare(ct, "@attr 5=104 \\{:\\}", "\\{\\:\\}"));

    /* slash starts a regular expression or a comment in Solr */
    YAZ_CHECK(compare(ct, "tcp/ip", "tcp\\/ip"));
    YAZ_CHECK(compare(ct, "\\\\/x", "\\/x"));
    YAZ_CHECK(compare(ct, "@attr 5=1 /", "\\/*"));
    YAZ_CHECK(compare(ct, "@attr 5=2 /x", "*\\/x"));
    YAZ_CHECK(compare(ct, "@attr 5=104 /?", "\\/*"));
    YAZ_CHECK(compare(ct, "@attr 1=field \"a /b\"", "field:\"a \\/b\""));

    YAZ_CHECK(compare(ct, "@attr 5=104 \\\"\\\\\\\\\\\"",
                      "\\\"" "\\\\" "\\\""));

    YAZ_CHECK(compare(ct, "@attr 1=date @attr 2=1 1980", "date:[* TO 1980}"));
    YAZ_CHECK(compare(ct, "@attr 1=date @attr 2=2 1980", "date:[* TO 1980]"));
    YAZ_CHECK(compare(ct, "@attr 1=date @attr 2=3 1980", "date:1980"));
    YAZ_CHECK(compare(ct, "@attr 1=date @attr 2=4 1980", "date:[1980 TO *]"));
    YAZ_CHECK(compare(ct, "@attr 1=date @attr 2=5 1980", "date:{1980 TO *]"));
    YAZ_CHECK(compare(ct, "@and @attr 1=date @attr 2=2 234 @attr 1=date @attr 2=4 1990", "date:[1990 TO 234]"));
    YAZ_CHECK(compare(ct, "@and @attr 1=date @attr 2=2 345 @attr 1=date @attr 2=4 234",  "date:[234 TO 345]"));
    YAZ_CHECK(compare(ct, "@and @attr 1=date @attr 2=5 234 @attr 1=titl @attr 2=2 1990", "date:{234 TO *] AND titl:[* TO 1990]"));
    YAZ_CHECK(compare(ct, "@and @attr 1=date @attr 2=5 234 @attr 1=date @attr 2=2 1990", "date:{234 TO 1990]"));
    YAZ_CHECK(compare(ct, "@and @attr 1=date @attr 2=4 234 @attr 1=date @attr 2=2 1990", "date:[234 TO 1990]"));
    YAZ_CHECK(compare(ct, "@and @attr 1=date @attr 2=5 234 @attr 1=date @attr 2=1 1990", "date:{234 TO 1990}"));
    YAZ_CHECK(compare(ct, "@and @attr 1=date @attr 2=4 234 @attr 1=date @attr 2=2 1990", "date:[234 TO 1990]"));
    YAZ_CHECK(compare(ct, "@or  @attr 1=date @attr 2=4 234 @attr 1=date @attr 2=2 1990", "date:[234 TO *] OR date:[* TO 1990]"));
    YAZ_CHECK(compare(ct, "@or  @attr 1=date @attr 2=2 234 @attr 1=date @attr 2=4 1990", "date:[* TO 234] OR date:[1990 TO *]"));
    YAZ_CHECK(compare(ct, "@attr 1=date @attr 2=1 1980", "date:[* TO 1980}"));
    YAZ_CHECK(compare(ct, "@attr 1=date @attr 2=2 1980", "date:[* TO 1980]"));
    YAZ_CHECK(compare(ct, "@and @attr 1=date @attr 2=2 234 @attr 1=date @attr 2=4 1990", "date:[1990 TO 234]"));

    /* NUL in term cannot be represented in Solr query */
    YAZ_CHECK(compare(ct, "\"a b\\x00\"", 0));
    YAZ_CHECK(compare(ct, "@and @attr 1=date @attr 2=2 23\\x004 @attr 1=date @attr 2=4 1990", 0));

    solr_transform_close(ct);
}

static void tst2(void)
{
    WRBUF w = wrbuf_alloc();
    solr_transform_t ct = 0;
    const char *srcdir = getenv("srcdir");
    if (srcdir)
    {
        wrbuf_puts(w, srcdir);
        wrbuf_puts(w, "/");
    }
    wrbuf_puts(w, "../etc/pqf.properties");

    ct = solr_transform_open_fname(wrbuf_cstr(w));
    YAZ_CHECK(compare(ct, "@attr 1=4 abc", "dc.title:abc"));
    /* the structure attribute is not written: a slash opens a Solr regexp */
    YAZ_CHECK(compare(ct, "@attr 1=4 @attr 4=108 abc", "dc.title:abc"));
    YAZ_CHECK(compare(ct, "@attr 1=4 @attr 4=2 abc", "dc.title:abc"));
    YAZ_CHECK(compare(ct, "@attr 1=field @attr 4=2 abc", "field:abc"));
    YAZ_CHECK(compare(ct, "@attr 1=4 @attr 4=2 @attr 2=1 a",
                      "dc.title:[* TO a}"));
    YAZ_CHECK(compare(ct, "@and @attr 1=30 @attr 4=2 @attr 2=4 234 "
                      "@attr 1=30 @attr 2=2 1990", "dc.date:[234 TO 1990]"));

    YAZ_CHECK(compare(ct, "@attr 1=4 @attr 3=1 @attr 6=1 abc", "dc.title:abc"));
    YAZ_CHECK(compare(ct, "@attr 1=4 @attr 4=1 @attr 6=1 abc", "dc.title:abc"));

    YAZ_CHECK(compare(ct, "@attr 1=1016 abc", "abc"));
    /* Date check */
    YAZ_CHECK(compare(ct, "@attr 1=30 @attr 2=1 1980", "dc.date:[* TO 1980}"));
    YAZ_CHECK(compare(ct, "@attr 1=30 @attr 2=2 1980", "dc.date:[* TO 1980]"));
    YAZ_CHECK(compare(ct, "@attr 1=30 @attr 2=3 1980", "dc.date:1980"));
    YAZ_CHECK(compare(ct, "@attr 1=30 @attr 2=4 1980", "dc.date:[1980 TO *]"));
    YAZ_CHECK(compare(ct, "@attr 1=30 @attr 2=5 1980", "dc.date:{1980 TO *]"));
    YAZ_CHECK(compare(ct, "@and @attr 1=30 @attr 2=2 234 @attr 1=30 @attr 2=4 1990", "dc.date:[1990 TO 234]"));
    YAZ_CHECK(compare(ct, "@and @attr 1=30 @attr 2=2 345 @attr 1=30 @attr 2=4 234", "dc.date:[234 TO 345]"));
    YAZ_CHECK(compare(ct, "@and @attr 1=30 @attr 2=5 234 @attr 1=4  @attr 2=2 1990", "dc.date:{234 TO *] AND dc.title:[* TO 1990]"));
    YAZ_CHECK(compare(ct, "@and @attr 1=30 @attr 2=5 234 @attr 1=30 @attr 2=2 1990", "dc.date:{234 TO 1990]"));
    YAZ_CHECK(compare(ct, "@and @attr 1=30 @attr 2=4 234 @attr 1=30 @attr 2=2 1990", "dc.date:[234 TO 1990]"));
    YAZ_CHECK(compare(ct, "@and @attr 1=30 @attr 2=5 234 @attr 1=30 @attr 2=1 1990", "dc.date:{234 TO 1990}"));
    YAZ_CHECK(compare(ct, "@and @attr 1=30 @attr 2=4 234 @attr 1=30 @attr 2=2 1990", "dc.date:[234 TO 1990]"));
    YAZ_CHECK(compare(ct, "@or  @attr 1=30 @attr 2=4 234 @attr 1=30 @attr 2=2 1990", "dc.date:[234 TO *] OR dc.date:[* TO 1990]"));
    YAZ_CHECK(compare(ct, "@or  @attr 1=30 @attr 2=2 234 @attr 1=30 @attr 2=4 1990", "dc.date:[* TO 234] OR dc.date:[1990 TO *]"));

#if 0
    YAZ_CHECK(compare(ct, "@attr 2=103 @attr 1=_ALLRECORDS 1", "solr.allRecords=1"));
#endif
    YAZ_CHECK(compare(ct, "@attr 1=500 abc", 0));
    solr_transform_close(ct);
    wrbuf_destroy(w);
}

int main (int argc, char **argv)
{
    YAZ_CHECK_INIT(argc, argv);
    YAZ_CHECK_LOG();
    tst1();
    tst2();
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

