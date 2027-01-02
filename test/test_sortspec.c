/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <stdio.h>
#include <string.h>
#include <yaz/wrbuf.h>
#include <yaz/sortspec.h>
#include <yaz/pquery.h>
#include <yaz/querytowrbuf.h>
#include <yaz/log.h>
#include <yaz/test.h>
#include <yaz/zoom.h>

static int cql(const char *arg, const char *expected_result)
{
    ODR odr = odr_createmem(ODR_ENCODE);
    Z_SortKeySpecList *sort_spec = yaz_sort_spec(odr, arg);
    int ret = 0;

    if (!sort_spec)
    {
        yaz_log(YLOG_WARN, "yaz_sort_spec : parse error: %s", arg);
    }
    else
    {
        WRBUF w = wrbuf_alloc();
        int r = yaz_sort_spec_to_cql(sort_spec, w);

        if (!expected_result && r)
            ret = 1;
        else if (expected_result && r == 0)
        {
            if (strcmp(wrbuf_cstr(w), expected_result) == 0)
                ret = 1;
            else
            {
                yaz_log(YLOG_WARN, "sort: diff: %s", arg);
                yaz_log(YLOG_WARN, " expected %s", expected_result);
                yaz_log(YLOG_WARN, " got      %s", wrbuf_cstr(w));
            }
        }
        else if (r)
        {
            yaz_log(YLOG_WARN, "sort: diff %s", arg);
            yaz_log(YLOG_WARN, " expected %s", expected_result);
            yaz_log(YLOG_WARN, " got error %d", r);
        }
        else if (r == 0)
        {
            yaz_log(YLOG_WARN, "sort: diff %s", arg);
            yaz_log(YLOG_WARN, " expected error");
            yaz_log(YLOG_WARN, " got %s", wrbuf_cstr(w));
        }
        wrbuf_destroy(w);
    }
    odr_destroy(odr);
    return ret;
}

static int type7(const char *arg, const char *expected_result)
{
    ODR odr = odr_createmem(ODR_ENCODE);
    Z_SortKeySpecList *sort_spec = yaz_sort_spec(odr, arg);
    int ret = 0;

    if (!sort_spec)
    {
        yaz_log(YLOG_WARN, "yaz_sort_spec : parse error: %s", arg);
    }
    else
    {
        WRBUF w = wrbuf_alloc();

        wrbuf_puts(w, "q");
        int r = yaz_sort_spec_to_type7(sort_spec, w);

        if (!expected_result && r)
            ret = 1;
        else if (expected_result && r == 0)
        {
            if (strcmp(wrbuf_cstr(w), expected_result) == 0)
                ret = 1;
            else
            {
                yaz_log(YLOG_WARN, "sort: diff: %s", arg);
                yaz_log(YLOG_WARN, " expected %s", expected_result);
                yaz_log(YLOG_WARN, " got      %s", wrbuf_cstr(w));
            }
        }
        else if (r)
        {
            yaz_log(YLOG_WARN, "sort: diff %s", arg);
            yaz_log(YLOG_WARN, " expected %s", expected_result);
            yaz_log(YLOG_WARN, " got error %d", r);
        }
        else if (r == 0)
        {
            yaz_log(YLOG_WARN, "sort: diff %s", arg);
            yaz_log(YLOG_WARN, " expected error");
            yaz_log(YLOG_WARN, " got %s", wrbuf_cstr(w));
        }
        wrbuf_destroy(w);
    }
    odr_destroy(odr);
    return ret;
}

static int strategy_sortkeys(const char *arg, const char *expected_result, int (*strategy) (Z_SortKeySpecList *, WRBUF))
{
    ODR odr = odr_createmem(ODR_ENCODE);
    Z_SortKeySpecList *sort_spec = yaz_sort_spec(odr, arg);
    int ret = 0;

    if (!sort_spec)
    {
        yaz_log(YLOG_WARN, "yaz_sort_spec : parse error: %s", arg);
    }
    else
    {
        WRBUF w = wrbuf_alloc();
        int r = (strategy)(sort_spec, w);

        if (!expected_result && r)
            ret = 1;
        else if (expected_result && r == 0)
        {
            if (strcmp(wrbuf_cstr(w), expected_result) == 0)
                ret = 1;
            else
            {
                yaz_log(YLOG_WARN, "sort: diff: %s", arg);
                yaz_log(YLOG_WARN, " expected %s", expected_result);
                yaz_log(YLOG_WARN, " got      %s", wrbuf_cstr(w));
            }
        }
        else if (r)
        {
            yaz_log(YLOG_WARN, "sort: diff %s", arg);
            yaz_log(YLOG_WARN, " expected %s", expected_result);
            yaz_log(YLOG_WARN, " got error %d", r);
        }
        else if (r == 0)
        {
            yaz_log(YLOG_WARN, "sort: diff %s", arg);
            yaz_log(YLOG_WARN, " expected error");
            yaz_log(YLOG_WARN, " got %s", wrbuf_cstr(w));
        }
        wrbuf_destroy(w);
    }
    odr_destroy(odr);
    return ret;
}

static int srw_sortkeys(const char *arg, const char *expected_result) {
    return strategy_sortkeys(arg, expected_result, yaz_sort_spec_to_srw_sortkeys);
}

static int solr_sortkeys(const char *arg, const char *expected_result) {
    return strategy_sortkeys(arg, expected_result, yaz_sort_spec_to_solr_sortkeys);
}



static int check_sortkeys_to_sort_spec(const char *arg,
                                           const char *expected_result, int (*sort_strategy)(const char *, WRBUF))
{
    WRBUF w = wrbuf_alloc();
    int ret = 0;
    int r = sort_strategy(arg, w);

    if (!expected_result && r)
        ret = 1;
    else if (expected_result && r == 0)
    {
        if (strcmp(wrbuf_cstr(w), expected_result) == 0)
            ret = 1;
        else
        {
            yaz_log(YLOG_WARN, "sort: diff: %s", arg);
            yaz_log(YLOG_WARN, " expected %s", expected_result);
            yaz_log(YLOG_WARN, " got      %s", wrbuf_cstr(w));
        }
    }
    else if (r)
    {
        yaz_log(YLOG_WARN, "sort: diff %s", arg);
        yaz_log(YLOG_WARN, " expected %s", expected_result);
        yaz_log(YLOG_WARN, " got error %d", r);
    }
    else if (r == 0)
    {
        yaz_log(YLOG_WARN, "sort: diff %s", arg);
        yaz_log(YLOG_WARN, " expected error");
        yaz_log(YLOG_WARN, " got %s", wrbuf_cstr(w));
    }
    wrbuf_destroy(w);
    return ret;
}

static int check_srw_sortkeys_to_sort_spec(const char *arg, const char *expected_result) {
    return check_sortkeys_to_sort_spec(arg, expected_result, yaz_srw_sortkeys_to_sort_spec);
}

static int check_solr_sortkeys_to_sort_spec(const char *arg, const char *expected_result) {
    return check_sortkeys_to_sort_spec(arg, expected_result, yaz_solr_sortkeys_to_sort_spec);
}

static void tst_limits(void)
{
    ODR odr = odr_createmem(ODR_ENCODE);
    WRBUF w = wrbuf_alloc();
    ZOOM_query query = ZOOM_query_create();

    YAZ_CHECK(yaz_sort_spec(odr, "") == 0);
    for (int i = 1; i <= 1000; i++)
    {
        wrbuf_printf(w, "field%d a ", i);
        if (i == 19 || i == 20 || i == 21 || i == 1000)
        {
            Z_SortKeySpecList *spec = yaz_sort_spec(odr, wrbuf_cstr(w));
            if (i <= 20)
            {
                YAZ_CHECK(spec != 0);
                if (spec)
                {
                    YAZ_CHECK_EQ(spec->num_specs, i);
                    for (int j = 0; j < spec->num_specs; j++)
                    {
                        char field[32];
                        sprintf(field, "field%d", j + 1);
                        YAZ_CHECK(!strcmp(spec->specs[j]->sortElement->
                                          u.generic->u.sortField, field));
                    }
                }
            }
            else
                YAZ_CHECK(spec == 0);
            YAZ_CHECK_EQ(ZOOM_query_sortby(query, wrbuf_cstr(w)),
                         i <= 20 ? 0 : -2);
            odr_reset(odr);
        }
    }
    YAZ_CHECK_EQ(ZOOM_query_sortby(query, "title a"), 0);
    ZOOM_query_destroy(query);
    wrbuf_destroy(w);
    odr_destroy(odr);
}

/* sort field and relation as a Sort request may hold them: the result is
   still the original query and one sort operand after parsing it */
static int type7_field(const char *field, int relation,
                       const char *expected_result,
                       const char *expected_parsed)
{
    ODR odr = odr_createmem(ODR_ENCODE);
    Z_SortKeySpecList *sort_spec = yaz_sort_spec(odr, "title a");
    WRBUF w = wrbuf_alloc();
    int ret = 0;
    int r;

    sort_spec->specs[0]->sortElement->u.generic->u.sortField =
        odr_strdup(odr, field);
    *sort_spec->specs[0]->sortRelation = relation;

    wrbuf_puts(w, "q");
    r = yaz_sort_spec_to_type7(sort_spec, w);
    if (!expected_result)
        ret = r ? 1 : 0;
    else if (r == 0 && !strcmp(wrbuf_cstr(w), expected_result))
    {
        YAZ_PQF_Parser parser = yaz_pqf_create();
        Z_RPNQuery *rpn = yaz_pqf_parse(parser, odr, wrbuf_cstr(w));

        if (rpn)
        {
            wrbuf_rewind(w);
            yaz_rpnquery_to_wrbuf(w, rpn);
            if (!strcmp(wrbuf_cstr(w), expected_parsed))
                ret = 1;
        }
        yaz_pqf_destroy(parser);
    }
    if (!ret)
    {
        yaz_log(YLOG_WARN, "sort: diff: field %s relation %d", field,
                relation);
        yaz_log(YLOG_WARN, " expected %s",
                expected_result ? expected_result : "error");
        yaz_log(YLOG_WARN, " got      %s (%d)", wrbuf_cstr(w), r);
    }
    wrbuf_destroy(w);
    odr_destroy(odr);
    return ret;
}

/* keys that a conversion cannot express must make it fail; if they are
   left out, type-7 is left with a plain search term in the query */
static void tst_unsupported(void)
{
    ODR odr = odr_createmem(ODR_ENCODE);
    WRBUF w = wrbuf_alloc();
    int i;

    for (i = 0; i < 2; i++)
    {
        Z_SortKeySpecList *spec = yaz_sort_spec(odr, "title a");

        YAZ_CHECK(spec != 0);
        if (!spec)
            break;
        if (i == 0)
            *spec->specs[0]->sortRelation = Z_SortKeySpec_ascendingByFrequency;
        else
            spec->specs[0]->sortElement->u.generic->which =
                Z_SortKey_elementSpec;

        wrbuf_rewind(w);
        wrbuf_puts(w, "q");
        YAZ_CHECK_EQ(yaz_sort_spec_to_type7(spec, w), -1);
        wrbuf_rewind(w);
        YAZ_CHECK_EQ(yaz_sort_spec_to_cql(spec, w), -1);
        wrbuf_rewind(w);
        YAZ_CHECK_EQ(yaz_sort_spec_to_srw_sortkeys(spec, w), -1);
        wrbuf_rewind(w);
        YAZ_CHECK_EQ(yaz_sort_spec_to_solr_sortkeys(spec, w), -1);
        odr_reset(odr);
    }
    wrbuf_destroy(w);
    odr_destroy(odr);
}

/* One key with any field and missing value (if len >= 0), as a Sort request
   may hold them. It is still one key in the result, or an error (0) */
static int one_key(int (*convert)(Z_SortKeySpecList *, WRBUF),
                   const char *field, const char *missing, int len,
                   const char *expected_result)
{
    ODR odr = odr_createmem(ODR_ENCODE);
    Z_SortKeySpecList *sksl =
        yaz_sort_spec(odr, len >= 0 ? "title a=x" : "title a");
    WRBUF w = wrbuf_alloc();
    int ret, r;

    sksl->specs[0]->sortElement->u.generic->u.sortField =
        odr_strdup(odr, field);
    if (len >= 0)
    {
        sksl->specs[0]->u.missingValueData->buf =
            odr_strdupn(odr, missing, len);
        sksl->specs[0]->u.missingValueData->len = len;
    }
    r = convert(sksl, w);
    if (expected_result)
        ret = r == 0 && !strcmp(wrbuf_cstr(w), expected_result);
    else
        ret = r == -1;
    if (!ret)
    {
        yaz_log(YLOG_WARN, "sort: diff: field %s", field);
        yaz_log(YLOG_WARN, " expected %s",
                expected_result ? expected_result : "error");
        yaz_log(YLOG_WARN, " got      %s (%d)", wrbuf_cstr(w), r);
    }
    wrbuf_destroy(w);
    odr_destroy(odr);
    return ret;
}

#define CQL_FIELD(f, e) one_key(yaz_sort_spec_to_cql, f, 0, -1, e)
#define CQL_MISSING(m, e) one_key(yaz_sort_spec_to_cql, "t", m, strlen(m), \
                  " SORTBY t/ascending/ignoreCase/missingValue=" e)
#define SRU_FIELD(f, e) one_key(yaz_sort_spec_to_srw_sortkeys, f, 0, -1, e)
#define SRU_MISSING(m, e) one_key(yaz_sort_spec_to_srw_sortkeys, "t", m, \
                                  strlen(m), e)
#define SOLR_FIELD(f, e) one_key(yaz_sort_spec_to_solr_sortkeys, f, 0, -1, e)

static void tst_one_key(void)
{
    YAZ_CHECK(CQL_FIELD("dc.title", " SORTBY dc.title/ascending/ignoreCase"));
    YAZ_CHECK(CQL_FIELD("salary/descending", 0));
    YAZ_CHECK(CQL_FIELD("a b", 0));
    YAZ_CHECK(CQL_FIELD("a\tb", 0));
    YAZ_CHECK(CQL_FIELD("\"salary\"", 0));
    YAZ_CHECK(CQL_FIELD("a=b", 0));
    YAZ_CHECK(CQL_FIELD("a\\", 0));
    YAZ_CHECK(CQL_FIELD("", 0));
    YAZ_CHECK(CQL_MISSING("1900", "1900"));
    YAZ_CHECK(CQL_MISSING("none salary", "\"none salary\""));
    YAZ_CHECK(CQL_MISSING("\"none\"salary", "\"\\\"none\\\"salary\""));
    YAZ_CHECK(CQL_MISSING("n/a", "\"n/a\""));
    YAZ_CHECK(CQL_MISSING("a\\", "\"a\\\\\""));
    YAZ_CHECK(CQL_MISSING("\"a\\\"", "\"\\\"a\\\\\\\"\""));
    YAZ_CHECK(CQL_MISSING("\"", "\"\\\"\""));
    YAZ_CHECK(CQL_MISSING("\"n a\"", "\"n a\""));
    YAZ_CHECK(CQL_MISSING("", "\"\""));
    YAZ_CHECK(one_key(yaz_sort_spec_to_cql, "t", "a\0b", 3, 0));

    YAZ_CHECK(SRU_FIELD("/record/title", "/record/title,,1,0,highValue"));
    YAZ_CHECK(SRU_FIELD("salary,name_sort", 0));
    YAZ_CHECK(SRU_FIELD("salary,,0 name_sort", 0));
    YAZ_CHECK(SRU_FIELD("salary\tname", 0));
    YAZ_CHECK(SRU_FIELD("\"salary\"", 0));
    YAZ_CHECK(SRU_FIELD("", 0));
    YAZ_CHECK(SRU_MISSING("\"omit\"", "t,,1,0,\"omit\""));
    YAZ_CHECK(SRU_MISSING("omit", "t,,1,0,\"omit\""));
    YAZ_CHECK(SRU_MISSING("omits", "t,,1,0,omits"));
    YAZ_CHECK(CQL_MISSING("omit", "omit"));
    YAZ_CHECK(SRU_MISSING("a,b", "t,,1,0,\"a,b\""));
    YAZ_CHECK(SRU_MISSING("", "t,,1,0,\"\""));
    YAZ_CHECK(SRU_MISSING("none salary,,1", 0));
    YAZ_CHECK(SRU_MISSING("\"none salary,,1\"", 0));
    YAZ_CHECK(one_key(yaz_sort_spec_to_srw_sortkeys, "t", "a\0b", 3, 0));

    YAZ_CHECK(SOLR_FIELD("title_s-1.x", "title_s-1.x asc"));
    YAZ_CHECK(SOLR_FIELD("department asc,salary", 0));
    YAZ_CHECK(SOLR_FIELD("a,b", 0));
    YAZ_CHECK(SOLR_FIELD("sum(a)", 0));
    YAZ_CHECK(SOLR_FIELD("$q", 0));
    YAZ_CHECK(SOLR_FIELD("{!func}a", 0));
    YAZ_CHECK(SOLR_FIELD("a\xE3\x80\x80""desc", 0));
    YAZ_CHECK(SOLR_FIELD("", 0));
}

/* a missing value is the same after conversion to SRU 1.1 and back */
static int sru_round_trip(const char *missing)
{
    ODR odr = odr_createmem(ODR_ENCODE);
    Z_SortKeySpecList *sksl = yaz_sort_spec(odr, "t d=x u a");
    WRBUF sru = wrbuf_alloc();
    WRBUF spec = wrbuf_alloc();
    int ret = 0;

    sksl->specs[0]->u.missingValueData->buf = odr_strdup(odr, missing);
    sksl->specs[0]->u.missingValueData->len = strlen(missing);
    if (!yaz_sort_spec_to_srw_sortkeys(sksl, sru) &&
        !yaz_srw_sortkeys_to_sort_spec(wrbuf_cstr(sru), spec))
    {
        sksl = yaz_sort_spec(odr, wrbuf_cstr(spec));
        if (sksl && sksl->num_specs == 2 &&
            *sksl->specs[0]->sortRelation == Z_SortKeySpec_descending &&
            sksl->specs[0]->which == Z_SortKeySpec_missingValueData &&
            sksl->specs[0]->u.missingValueData->len == strlen(missing) &&
            !strcmp((const char *) sksl->specs[0]->u.missingValueData->buf,
                    missing))
            ret = 1;
    }
    if (!ret)
        yaz_log(YLOG_WARN, "sort: diff: missing %s sru %s spec %s", missing,
                wrbuf_cstr(sru), wrbuf_cstr(spec));
    wrbuf_destroy(spec);
    wrbuf_destroy(sru);
    odr_destroy(odr);
    return ret;
}

static void tst_sru_round_trip(void)
{
    YAZ_CHECK(sru_round_trip("1900"));
    YAZ_CHECK(sru_round_trip("a,b"));
    YAZ_CHECK(sru_round_trip(","));
    YAZ_CHECK(sru_round_trip(""));
    YAZ_CHECK(sru_round_trip("a\\"));
    YAZ_CHECK(sru_round_trip("a\\,\"b"));
    YAZ_CHECK(sru_round_trip("\""));
    YAZ_CHECK(sru_round_trip("\"a\"b"));
    YAZ_CHECK(sru_round_trip("x=y"));
    YAZ_CHECK(sru_round_trip("omit"));
    YAZ_CHECK(sru_round_trip("abort"));
    YAZ_CHECK(sru_round_trip("lowValue"));
    YAZ_CHECK(sru_round_trip("highValue"));
}

/* a word of any length is one word */
static void tst_long_word(void)
{
    ODR odr = odr_createmem(ODR_ENCODE);
    WRBUF w = wrbuf_alloc();
    Z_SortKeySpecList *sksl;
    int i;

    for (i = 0; i < 200; i++)
        wrbuf_putc(w, 'x');
    wrbuf_insert(w, 0, "title\ta=", 8);
    wrbuf_puts(w, "salary\n year d ");
    sksl = yaz_sort_spec(odr, wrbuf_cstr(w));
    YAZ_CHECK(sksl);
    if (sksl)
    {
        YAZ_CHECK_EQ(sksl->num_specs, 2);
        YAZ_CHECK_EQ(sksl->specs[0]->which, Z_SortKeySpec_missingValueData);
        YAZ_CHECK_EQ(sksl->specs[0]->u.missingValueData->len, 206);
        YAZ_CHECK(!strcmp(sksl->specs[1]->sortElement->u.generic->u.sortField,
                          "year"));
        YAZ_CHECK_EQ(*sksl->specs[1]->sortRelation, Z_SortKeySpec_descending);
    }
    wrbuf_destroy(w);
    odr_destroy(odr);
}

static void tst(void)
{
    YAZ_CHECK(cql("title a",
                  " SORTBY title/ascending/ignoreCase"));
    YAZ_CHECK(cql("title a date ds",
                  " SORTBY title/ascending/ignoreCase"
                  " date/descending/respectCase"));
    YAZ_CHECK(cql("1=4,2=3 a", 0));
    YAZ_CHECK(cql("date a=1900",
                  " SORTBY date/ascending/ignoreCase/missingValue=1900"));

    YAZ_CHECK(type7("title a",
                  "@or q @attr 1=title @attr 7=1 0"));
    YAZ_CHECK(type7("title a date ds",
                    "@or @or q @attr 1=title @attr 7=1 0"
                    " @attr 1=date @attr 7=2 1"));
    YAZ_CHECK(type7("1=4,2=3 a",
                  "@or q @attr 1=4 @attr 2=3 @attr 7=1 0"));
    YAZ_CHECK(type7("date a=1900",
                  "@or q @attr 1=date @attr 7=1 0"));
    YAZ_CHECK(type7_field("title", Z_SortKeySpec_descending,
                          "@or q @attr 1=title @attr 7=2 0",
                          "@attrset Bib-1 @or q @attr 7=2 @attr 1=title 0"));
    YAZ_CHECK(type7_field("4 @or payroll", Z_SortKeySpec_ascending,
                          "@or q @attr \"1=4 @or payroll\" @attr 7=1 0",
                          "@attrset Bib-1 @or q @attr 7=1 "
                          "@attr \"1=4 @or payroll\" 0"));
    YAZ_CHECK(type7_field("a\"{b\\", Z_SortKeySpec_ascending,
                          "@or q @attr \"1=a\\\"{b\\\\\" @attr 7=1 0",
                          "@attrset Bib-1 @or q @attr 7=1 "
                          "@attr \"1=a\\\"{b\\\\\" 0"));
    YAZ_CHECK(type7_field("a\\b", Z_SortKeySpec_ascending,
                          "@or q @attr 1=a\\\\b @attr 7=1 0",
                          "@attrset Bib-1 @or q @attr 7=1 @attr 1=a\\\\b 0"));
    YAZ_CHECK(type7_field("title", Z_SortKeySpec_ascendingByFrequency, 0, 0));
    YAZ_CHECK(type7_field("4 payroll", 99, 0, 0));

    YAZ_CHECK(srw_sortkeys("title a",
                           "title,,1,0,highValue"));
    YAZ_CHECK(srw_sortkeys("title a date ds",
                           "title,,1,0,highValue "
                           "date,,0,1,highValue"));
    YAZ_CHECK(srw_sortkeys("1=4,2=3 a", 0));
    YAZ_CHECK(srw_sortkeys("date a=1900",
                           "date,,1,0,1900"));
    YAZ_CHECK(check_srw_sortkeys_to_sort_spec(
                  "date,,1,0,1900",
                  "date ai=1900"));
    YAZ_CHECK(check_srw_sortkeys_to_sort_spec(
                  "/record/title,,0 date", "/record/title di date ai"));
    YAZ_CHECK(check_srw_sortkeys_to_sort_spec("a\ta\tb,,1", 0));
    YAZ_CHECK(check_srw_sortkeys_to_sort_spec("1=9001_sort", 0));
    YAZ_CHECK(check_srw_sortkeys_to_sort_spec("\"salary\"", 0));
    YAZ_CHECK(check_srw_sortkeys_to_sort_spec(",,1", 0));
    YAZ_CHECK(check_srw_sortkeys_to_sort_spec(
                  "a,\"s,t\",0,1,\"x,\\\"y\",z b,,1,0,omit",
                  "a ds=x,\"y b ai"));
    YAZ_CHECK(check_srw_sortkeys_to_sort_spec("a,,1,0,abort", "a ai!"));
    YAZ_CHECK(check_srw_sortkeys_to_sort_spec("a,,1,0,\"x", 0));
    YAZ_CHECK(check_srw_sortkeys_to_sort_spec("a,,1,0,\"x y\"", 0));
    YAZ_CHECK(check_srw_sortkeys_to_sort_spec("a,,1,0,\"x\"y", 0));
    YAZ_CHECK(check_srw_sortkeys_to_sort_spec("a,,1,0,\"x\\\"", 0));
    YAZ_CHECK(check_srw_sortkeys_to_sort_spec("a,,1,0,z\tb\td", 0));

    YAZ_CHECK(solr_sortkeys("title a",
                           "title asc"));
    YAZ_CHECK(solr_sortkeys("title a date ds",
                           "title asc"
                            ",date desc"));
    YAZ_CHECK(solr_sortkeys("1=4,2=3 a", 0));

    YAZ_CHECK(check_solr_sortkeys_to_sort_spec(
                  "date asc",
                  "date ai"));
    YAZ_CHECK(check_solr_sortkeys_to_sort_spec("date", 0));
    YAZ_CHECK(check_solr_sortkeys_to_sort_spec("a\ta\tb asc", 0));
    YAZ_CHECK(check_solr_sortkeys_to_sort_spec("1=9001_sort asc", 0));
    YAZ_CHECK(check_solr_sortkeys_to_sort_spec(" asc", 0));
    YAZ_CHECK(check_solr_sortkeys_to_sort_spec("title asc,date asx", 0));

}

int main(int argc, char **argv)
{
    YAZ_CHECK_INIT(argc, argv);
    YAZ_CHECK_LOG();
    tst();
    tst_one_key();
    tst_sru_round_trip();
    tst_long_word();
    tst_limits();
    tst_unsupported();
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

