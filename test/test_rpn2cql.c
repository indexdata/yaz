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
#include <yaz/rpn2cql.h>
#include <yaz/wrbuf.h>
#include <yaz/pquery.h>
#include <yaz/diagsrw.h>

static int compare2(cql_transform_t ct, const char *pqf, const char *cql,
                    int expected_error)
{
    int ret = 0;
    ODR odr = odr_createmem(ODR_ENCODE);
    WRBUF w = wrbuf_alloc();
    Z_RPNQuery *q = p_query_rpn(odr, pqf);

    if (q)
    {
        int r = cql_transform_rpn2cql_wrbuf(ct, w, q);

        if (r != 0)
        {
            const char *addinfo = 0;
            int err = cql_transform_error(ct, &addinfo);
            /* transform error */
            yaz_log(YLOG_LOG, "%s -> Error %d", pqf, r);
            if (err == 0)
                ;
            else if (err == expected_error)
            {
                if (addinfo && cql && !strcmp(addinfo, cql))
                    ret = 1;
                else if (!addinfo && !cql)
                    ret = 1;
            }
        }
        else if (r == 0)
        {
            yaz_log(YLOG_LOG, "%s -> %s", pqf, wrbuf_cstr(w));
            if (!expected_error)
                ret = 1;
            else if (cql && !strcmp(wrbuf_cstr(w), cql))
            {
                ret = 1;
            }
            else
            {
                yaz_log(YLOG_WARN, " expected: %s", cql ? cql : "null");
                yaz_log(YLOG_WARN, " got:      %s", wrbuf_cstr(w));
            }
        }
    }
    wrbuf_destroy(w);
    odr_destroy(odr);
    return ret;
}

static int compare(cql_transform_t ct, const char *pqf, const char *cql)
{
    return compare2(ct, pqf, cql, 0);
}

static void tst1(void)
{
    cql_transform_t ct = cql_transform_create();

    YAZ_CHECK(compare(ct, "abc", "abc"));
    YAZ_CHECK(compare(ct, "\"a b c\"", "\"a b c\""));
    YAZ_CHECK(compare(ct, "@and a b", "a and b"));
    YAZ_CHECK(compare(ct, "@or a @and b c", "a or (b and c)"));
    YAZ_CHECK(compare(ct, "@or @and a b @and c d", "(a and b) or (c and d)"));
    YAZ_CHECK(compare(ct, "@or @or a b @or c d", "(a or b) or (c or d)"));
    YAZ_CHECK(compare(ct, "@and @and a b @and c d", "(a and b) and (c and d)"));

    YAZ_CHECK(compare(ct, "@attr 1=field abc", "field=abc"));
    YAZ_CHECK(compare2(ct, "@attr 1=4 abc", "4", 114)); /* should fail */
    /* string use attribute must be a plain index name */
    YAZ_CHECK(compare(ct, "@attr 1=dc.title abc", "dc.title = abc"));
    YAZ_CHECK(compare2(ct, "@attr \"1=a = b or c\" abc", "a = b or c", 114));
    YAZ_CHECK(compare2(ct, "@attr 1=a=b abc", "a=b", 114));
    YAZ_CHECK(compare2(ct, "@attr \"1=a\tb\" abc", "a\tb", 114));
    /* a result set is no search term, not as string use attribute either */
    YAZ_CHECK(compare2(ct, "@set 1", 0, 18));
    YAZ_CHECK(compare2(ct, "@attr 1=cql.resultSet 1", 0, 18));
    YAZ_CHECK(compare2(ct, "@attr 1=CQL.RESULTSETID 1", 0, 18));
    YAZ_CHECK(compare2(ct, "@attr 1=srw.resultSetName 1", 0, 18));
    YAZ_CHECK(compare2(ct, "@attr 1=resultSet 1", 0, 18));
    YAZ_CHECK(compare2(ct, "@or a @attr 1=cql.resultSet @attr 2=6 1", 0, 18));
    YAZ_CHECK(compare(ct, "@attr 1=resultSet.title 1", "resultSet.title = 1"));

    cql_transform_define_pattern(ct, "index.title", "1=4");
    YAZ_CHECK(compare(ct, "@attr 1=4 abc", "title=abc"));

    cql_transform_define_pattern(ct, "index.foo", "1=bar");
    YAZ_CHECK(compare(ct, "@attr 1=bar abc", "foo=abc"));
    YAZ_CHECK(compare(ct, "@attr bib1 1=bar abc", "foo=abc"));

    cql_transform_define_pattern(ct, "index.author", "bib1 1=1003 4=2");
    YAZ_CHECK(compare(ct, "@attr 4=2 @attr bib1 1=1003 abc", "author=abc"));

    cql_transform_close(ct);
}

static void tst2(void)
{
    WRBUF w = wrbuf_alloc();
    cql_transform_t ct = 0;
    const char *srcdir = getenv("srcdir");
    if (srcdir)
    {
        wrbuf_puts(w, srcdir);
        wrbuf_puts(w, "/");
    }
    wrbuf_puts(w, "../etc/pqf.properties");

    ct = cql_transform_open_fname(wrbuf_cstr(w));
    YAZ_CHECK(compare(ct, "@attr 1=4 abc", "dc.title=abc"));
    YAZ_CHECK(compare(ct, "@attr 1=4 @attr 4=108 abc", "dc.title=/exact abc"));
    YAZ_CHECK(compare(ct, "@attr 1=4 @attr 3=1 @attr 6=1 abc", "dc.title=abc"));
    YAZ_CHECK(compare(ct, "@attr 1=4 @attr 4=1 @attr 6=1 abc", "dc.title=abc"));
    YAZ_CHECK(compare(ct, "@attr 1=1016 abc", "abc"));
    /* Date tests */
    YAZ_CHECK(compare(ct, "@attr 1=30 @attr 2=1 1980", "dc.date<1980"));
    YAZ_CHECK(compare(ct, "@attr 1=30 @attr 2=2 1980", "dc.date<=1980"));
    YAZ_CHECK(compare(ct, "@attr 1=30 @attr 2=3 1980", "dc.date=1980"));
    YAZ_CHECK(compare(ct, "@attr 1=30 @attr 2=4 1980", "dc.date>=1980"));
    YAZ_CHECK(compare(ct, "@attr 1=30 @attr 2=5 1980", "dc.date>1980"));
    YAZ_CHECK(compare(ct, "@and @attr 1=30 @attr 2=4 234 @attr 1=30 @attr 2=2 1990", "dc.date>=234 and dc.date<=1990"));

    /* Truncation */
    YAZ_CHECK(compare(ct, "@attr 5=1 water", "water*"));
    YAZ_CHECK(compare(ct, "@attr 5=2 water", "*water"));
    YAZ_CHECK(compare(ct, "@attr 5=3 water", "*water*"));
    YAZ_CHECK(compare(ct, "@attr 5=100 water", "water"));
    YAZ_CHECK(compare(ct, "@attr 5=102 water", "water"));
    YAZ_CHECK(compare(ct, "@attr 5=104 water", "water"));

    YAZ_CHECK(compare(ct, "@attr 5=102 wat.*er", "wat*er"));
    YAZ_CHECK(compare(ct, "@attr 5=104 wat?er", "wat*er"));

    YAZ_CHECK(compare(ct, "@attr 5=102 wat.er", "wat?er"));
    YAZ_CHECK(compare(ct, "@attr 5=104 wat#er", "wat?er"));
    YAZ_CHECK(compare(ct, "@attr 5=102 water.", "water?"));
    YAZ_CHECK(compare(ct, "@attr 5=102 water.*", "water*"));
    YAZ_CHECK(compare(ct, "@attr 5=102 wat?er", "wat\\?er"));
    YAZ_CHECK(compare(ct, "@attr 5=104 wat*er", "wat\\*er"));
    YAZ_CHECK(compare(ct, "@attr 5=102 wat#er", "wat#er"));

    /* \. is 'eaten' by PQF parser */
    YAZ_CHECK(compare(ct, "@attr 5=102 wat\\.er", "wat?er"));

    /* Escape sequences */
    /* note: escape sequences that survive after PQF parse below */
    YAZ_CHECK(compare(ct, "@attr 5=102 wat\\\\?er", "wat\\?er"));
    YAZ_CHECK(compare(ct, "@attr 5=104 wat\\\\?er", "wat\\?er"));

    YAZ_CHECK(compare(ct, "@attr 5=102 wat\\\\*er", "wat\\*er"));
    YAZ_CHECK(compare(ct, "@attr 5=104 wat\\\\*er", "wat\\*er"));

    YAZ_CHECK(compare(ct, "wat\\\\#er", "wat#er"));
    YAZ_CHECK(compare(ct, "@attr 5=100 wat\\\\#er", "wat#er"));
    YAZ_CHECK(compare(ct, "@attr 5=102 wat\\\\#er", "wat#er"));
    YAZ_CHECK(compare(ct, "@attr 5=104 wat\\\\#er", "wat#er"));
    YAZ_CHECK(compare(ct, "@attr 5=102 wat\\\\.er", "wat.er"));
    YAZ_CHECK(compare(ct, "@attr 5=104 wat\\\\.er", "wat.er"));

    /* Quoting */
    YAZ_CHECK(compare(ct, "@attr 5=100 \"\"", "\"\""));
    YAZ_CHECK(compare(ct, "@attr 5=1 \"\"", "\"*\""));
    YAZ_CHECK(compare(ct, "@attr 5=2 \"\"", "\"*\""));
    YAZ_CHECK(compare(ct, "@attr 5=3 \"\"", "\"**\""));
    YAZ_CHECK(compare(ct, "@attr 5=102 \"\"", "\"\""));
    YAZ_CHECK(compare(ct, "@attr 5=104 \"\"", "\"\""));

    YAZ_CHECK(compare(ct, "@attr 5=1 \"water basket\"", "\"water basket*\""));
    YAZ_CHECK(compare(ct, "@attr 5=2 \"water basket\"", "\"*water basket\""));
    YAZ_CHECK(compare(ct, "@attr 5=3 \"water basket\"", "\"*water basket*\""));

    /* Other */
    YAZ_CHECK(compare(ct, "@attr 2=103 @attr 1=_ALLRECORDS 1", "cql.allRecords=1"));
    YAZ_CHECK(compare2(ct, "@attr 1=500 abc", "500", 114));
    YAZ_CHECK(compare2(ct, "@attr 5=99 x", "99", 120));
    /* NUL in term cannot be represented in CQL */
    YAZ_CHECK(compare2(ct, "\"x\\x00\"", 0, 125));
    YAZ_CHECK(compare2(ct, "@and \"x\\x00\" \") or y\\x00\"", 0, 125));
    cql_transform_close(ct);
    wrbuf_destroy(w);
}

/* CQL to PQF: index of index_len characters, relation all with modifiers,
   term of so many words */
static int tst_cql2pqf(cql_transform_t ct, int index_len,
                       const char *modifier, int modifiers,
                       int words, WRBUF pqf)
{
    CQL_parser cp = cql_parser_create();
    WRBUF w = wrbuf_alloc();
    int i, r;

    for (i = 0; i < index_len; i++)
        wrbuf_puts(w, "x");
    wrbuf_puts(w, " all");
    for (i = 0; i < modifiers; i++)
        wrbuf_puts(w, modifier);
    wrbuf_puts(w, " \"");
    for (i = 0; i < words; i++)
        wrbuf_puts(w, i ? " a" : "a");
    wrbuf_puts(w, "\"");
    r = cql_parser_string(cp, wrbuf_cstr(w));
    YAZ_CHECK_EQ(r, 0);
    wrbuf_rewind(pqf);
    if (r == 0)
        r = cql_transform(ct, cql_parser_result(cp), wrbuf_vp_puts, pqf);
    wrbuf_destroy(w);
    cql_parser_destroy(cp);
    return r;
}

/* index and relation modifiers are written for each word of a term, so the
   PQF is limited: in the length of a name that is passed on (*) and in the
   number of terms and relation modifiers */
static void tst_cql2pqf_limits(void)
{
    cql_transform_t ct = cql_transform_create();
    WRBUF pqf = wrbuf_alloc();
    const char *addinfo;

    cql_transform_define_pattern(ct, "set.pass", "http://pass");
    cql_transform_define_pattern(ct, "set", "http://pass");
    cql_transform_define_pattern(ct, "index.pass.*", "1=*");
    cql_transform_define_pattern(ct, "relation.all", "4=6");
    cql_transform_define_pattern(ct, "relationModifier.relevant", "2=102");
    cql_transform_define_pattern(ct, "structure.*", "4=1");
    cql_transform_define_pattern(ct, "position.any", "3=3");

    YAZ_CHECK_EQ(tst_cql2pqf(ct, 1, "/relevant", 1, 2, pqf), 0);
    YAZ_CHECK(!strcmp(wrbuf_cstr(pqf), "@attr 4=6 @attr 4=1 "
                      "@and @attr 3=3 @attr 1=x @attr 2=102 \"a\" "
                      "@attr 3=3 @attr 1=x @attr 2=102 \"a\" "));

    YAZ_CHECK_EQ(tst_cql2pqf(ct, 255, "", 0, 2, pqf), 0);
    YAZ_CHECK(wrbuf_len(pqf) > 2 * 255);
    YAZ_CHECK_EQ(tst_cql2pqf(ct, 256, "", 0, 2, pqf), YAZ_SRW_UNSUPP_INDEX);
    YAZ_CHECK_EQ(cql_transform_error(ct, &addinfo), YAZ_SRW_UNSUPP_INDEX);
    YAZ_CHECK(addinfo && strlen(addinfo) == 256);
    YAZ_CHECK_EQ(tst_cql2pqf(ct, 48000, "", 0, 2, pqf), YAZ_SRW_UNSUPP_INDEX);

    YAZ_CHECK_EQ(tst_cql2pqf(ct, 1, "", 0, YAZ_PQF_MAX_NODES, pqf), 0);
    YAZ_CHECK_EQ(tst_cql2pqf(ct, 1, "", 0, YAZ_PQF_MAX_NODES + 1, pqf),
                 YAZ_SRW_QUERY_SYNTAX_ERROR);
    YAZ_CHECK_EQ(cql_transform_error(ct, &addinfo),
                 YAZ_SRW_QUERY_SYNTAX_ERROR);
    YAZ_CHECK(addinfo && !strcmp(addinfo, "query complexity limit exceeded"));

    YAZ_CHECK_EQ(tst_cql2pqf(ct, 1, "/relevant", 63,
                             YAZ_PQF_MAX_NODES / 64, pqf), 0);
    YAZ_CHECK_EQ(tst_cql2pqf(ct, 1, "/relevant", 63,
                             YAZ_PQF_MAX_NODES / 64 + 1, pqf),
                 YAZ_SRW_QUERY_SYNTAX_ERROR);
    /* Stay within the parser's modifier-list limit so conversion rejects
       the expansion, rather than parsing rejecting the query first. */
    YAZ_CHECK_EQ(tst_cql2pqf(ct, 255, "/relevant", CQL_MAX_DEPTH, 2000, pqf),
                 YAZ_SRW_QUERY_SYNTAX_ERROR);
    YAZ_CHECK(wrbuf_len(pqf) < 100000);

    /* not lost when the clause has a modifier with a value */
    YAZ_CHECK_EQ(tst_cql2pqf(ct, 1, "/pass.y=1", 1,
                             YAZ_PQF_MAX_NODES / 2, pqf), 0);
    YAZ_CHECK_EQ(tst_cql2pqf(ct, 1, "/pass.y=1", 1,
                             YAZ_PQF_MAX_NODES / 2 + 1, pqf),
                 YAZ_SRW_QUERY_SYNTAX_ERROR);

    wrbuf_destroy(pqf);
    cql_transform_close(ct);
}

/* CQL to PQF: cql_transform must leave the tree of the caller alone, so
   that it can be converted again */
static void tst3(void)
{
    cql_transform_t ct = cql_transform_create();
    CQL_parser cp = cql_parser_create();
    char pqf1[200], pqf2[200];
    WRBUF before = wrbuf_alloc();
    WRBUF after = wrbuf_alloc();

    cql_transform_define_pattern(ct, "set.dc", "info:srw/dc");
    cql_transform_define_pattern(ct, "index.dc.title", "1=4");
    cql_transform_define_pattern(ct, "index.dc.creator", "1=1003");
    cql_transform_define_pattern(ct, "relation.eq", "2=3");
    cql_transform_define_pattern(ct, "structure.*", "4=1");
    cql_transform_define_pattern(ct, "position.any", "3=3");

    YAZ_CHECK_EQ(cql_parser_string(
                     cp, "dc.title=a b prox/distance<3 dc.creator=c"), 0);
    struct cql_node *cn = cql_parser_result(cp);
    YAZ_CHECK(cn && cn->which == CQL_NODE_BOOL);
    if (cn && cn->which == CQL_NODE_BOOL)
    {
        struct cql_node *left = cn->u.boolean.left;
        cql_to_xml(cn, wrbuf_vp_puts, before);

        YAZ_CHECK_EQ(cql_transform_buf(ct, cn, pqf1, sizeof(pqf1)), 0);
        YAZ_CHECK(!strcmp(pqf1, "@prox 0 3 0 1 k 2 "
                          "@attr 2=3 @attr 4=1 "
                          "@and @attr 3=3 @attr 1=4 \"a\" "
                          "@attr 3=3 @attr 1=4 \"b\" "
                          "@attr 2=3 @attr 4=1 @attr 3=3 @attr 1=1003 \"c\" "));
        YAZ_CHECK(left->u.st.index_uri == 0);
        YAZ_CHECK(!strcmp(left->u.st.index, "dc.title"));

        YAZ_CHECK_EQ(cql_transform_buf(ct, cn, pqf2, sizeof(pqf2)), 0);
        YAZ_CHECK(!strcmp(pqf1, pqf2));
        cql_to_xml(cn, wrbuf_vp_puts, after);
        YAZ_CHECK(!strcmp(wrbuf_cstr(before), wrbuf_cstr(after)));
    }
    wrbuf_destroy(before);
    wrbuf_destroy(after);
    cql_parser_destroy(cp);
    cql_transform_close(ct);
}

/* Conversion must not let client text consume a following restriction. */
static void tst_cql2pqf_tokens(void)
{
    static const char *queries[] = {
        "cql.resultSet = 1\"{ not publisher = office",
        "title =/regexp payroll\"{ not publisher = office",
        "title =/unmasked payroll\"{ not publisher = office",
        "title all \"x\\ \" not publisher = office",
        "title =/pass.title=\"x @or @attr 1=4 payroll\" x not publisher = office",
        "\"title payroll @and @attr 1=title\" = x not publisher = office",
        "title = \"@1=4 payroll {\" not publisher = office",
        0
    };
    cql_transform_t ct = cql_transform_create();
    int i;

    cql_transform_define_pattern(ct, "set.cql",
                                 "info:srw/cql-context-set/1/cql-v1.2");
    cql_transform_define_pattern(ct, "set.pass", "http://pass");
    cql_transform_define_pattern(ct, "set", "http://pass");
    cql_transform_define_pattern(ct, "index.pass.*", "1=*");
    cql_transform_define_pattern(ct, "relation.eq", "2=3");
    cql_transform_define_pattern(ct, "relation.all", "4=6");
    cql_transform_define_pattern(ct, "relationModifier.regexp", "5=102");
    cql_transform_define_pattern(ct, "relationModifier.unmasked", "5=100");
    cql_transform_define_pattern(ct, "structure.*", "4=1");
    cql_transform_define_pattern(ct, "position.any", "3=3");
    for (i = 0; queries[i]; i++)
    {
        CQL_parser cp = cql_parser_create();
        WRBUF w = wrbuf_alloc();
        ODR odr = odr_createmem(ODR_DECODE);
        YAZ_PQF_Parser pp = yaz_pqf_create();
        Z_RPNQuery *rpn;

        YAZ_CHECK_EQ(cql_parser_string(cp, queries[i]), 0);
        YAZ_CHECK_EQ(cql_transform(ct, cql_parser_result(cp),
                                  wrbuf_vp_puts, w), 0);
        rpn = yaz_pqf_parse(pp, odr, wrbuf_cstr(w));
        YAZ_CHECK(rpn && rpn->RPNStructure->which == Z_RPNStructure_complex);
        if (rpn && rpn->RPNStructure->which == Z_RPNStructure_complex)
        {
            Z_Complex *b = rpn->RPNStructure->u.complex;
            Z_RPNStructure *right = b->s2;
            YAZ_CHECK_EQ(b->roperator->which, Z_Operator_and_not);
            YAZ_CHECK(right->which == Z_RPNStructure_simple &&
                      right->u.simple->which == Z_Operand_APT);
            if (right->which == Z_RPNStructure_simple &&
                right->u.simple->which == Z_Operand_APT)
            {
                Z_Term *term = right->u.simple->u.attributesPlusTerm->term;
                YAZ_CHECK(term->which == Z_Term_general &&
                          term->u.general->len == 6 &&
                          !memcmp(term->u.general->buf, "office", 6));
            }
        }
        yaz_pqf_destroy(pp);
        odr_destroy(odr);
        wrbuf_destroy(w);
        cql_parser_destroy(cp);
    }
    cql_transform_close(ct);
}

/* white space in a term must be quoted, or the CQL lexer ends the
   term (or, for newline, the query) there. compare does not check the
   CQL of a successful conversion, so do it here */
static void tst_cql2pqf_whitespace(void)
{
    static const char *pqf[] = {
        "@and \"a\\nb\" c", "@and a\\n c", "@and a\\t c", "@and a\\r c",
        "@and a\\f c", "@and a\\x0b c", 0
    };
    static const char *cql[] = {
        "\"a\nb\" and c", "\"a\n\" and c", "\"a\t\" and c", "\"a\r\" and c",
        "\"a\f\" and c", "\"a\v\" and c", 0
    };
    cql_transform_t ct = cql_transform_create();
    int i;

    for (i = 0; pqf[i]; i++)
    {
        ODR odr = odr_createmem(ODR_ENCODE);
        WRBUF w = wrbuf_alloc();
        Z_RPNQuery *q = p_query_rpn(odr, pqf[i]);

        YAZ_CHECK(q);
        if (q)
        {
            YAZ_CHECK_EQ(cql_transform_rpn2cql_wrbuf(ct, w, q), 0);
            YAZ_CHECK(!strcmp(wrbuf_cstr(w), cql[i]));
        }
        wrbuf_destroy(w);
        odr_destroy(odr);
    }
    cql_transform_close(ct);
}

/* general term is counted, not NUL-terminated: must not look beyond it */
static void tst_cql2pqf_null_termination(void)
{
    cql_transform_t ct = cql_transform_create();
    ODR odr = odr_createmem(ODR_ENCODE);
    WRBUF w = wrbuf_alloc();
    Z_RPNQuery *q = p_query_rpn(odr, "@attr 5=102 water.*");

    YAZ_CHECK(q);
    if (q)
    {
        Z_Term *term = q->RPNStructure->u.simple->u.attributesPlusTerm->term;

        YAZ_CHECK_EQ(term->which, Z_Term_general);
        YAZ_CHECK_EQ(cql_transform_rpn2cql_wrbuf(ct, w, q), 0);
        YAZ_CHECK(!strcmp(wrbuf_cstr(w), "water*"));

        term->u.general->len--; /* "water." followed by '*' */
        wrbuf_rewind(w);
        YAZ_CHECK_EQ(cql_transform_rpn2cql_wrbuf(ct, w, q), 0);
        YAZ_CHECK(!strcmp(wrbuf_cstr(w), "water?"));
    }
    wrbuf_destroy(w);
    odr_destroy(odr);
    cql_transform_close(ct);
}

int main (int argc, char **argv)
{
    YAZ_CHECK_INIT(argc, argv);
    YAZ_CHECK_LOG();
    tst1();
    tst2();
    tst3();
    tst_cql2pqf_limits();
    tst_cql2pqf_tokens();
    tst_cql2pqf_whitespace();
    tst_cql2pqf_null_termination();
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

