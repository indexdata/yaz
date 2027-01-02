/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <stdlib.h>
#include <stdio.h>
#include <limits.h>
#include <string.h>

#include <yaz/log.h>
#include <yaz/wrbuf.h>
#include <yaz/querytowrbuf.h>
#include <yaz/pquery.h>
#include <yaz/facet.h>
#include <yaz/oid_db.h>
#include <yaz/test.h>

int expect_pqf(const char *pqf, const char *expect_pqf, int expect_error)
{
    YAZ_PQF_Parser parser = yaz_pqf_create();
    int res = 0;
    ODR odr = odr_createmem(ODR_ENCODE);

    if (!parser)
        return 0;

    if (!odr)
        return 0;

    Z_RPNQuery *rpn = yaz_pqf_parse(parser, odr, pqf);

    if (!rpn)
    {
        const char *msg;
        size_t offset;
        int got_error = yaz_pqf_error (parser, &msg, &offset);

        if (expect_error == got_error)
            res = 1;
    }
    else if (expect_error == YAZ_PQF_ERROR_NONE)
    {
        WRBUF wrbuf = wrbuf_alloc();

        if (wrbuf)
        {
            yaz_rpnquery_to_wrbuf(wrbuf, rpn);

            if (!strcmp(wrbuf_cstr(wrbuf), expect_pqf))
            {
                res = 1;
            }
            wrbuf_destroy(wrbuf);
        }
    }
    yaz_pqf_destroy(parser);
    odr_destroy(odr);
    return res;
}

static void tst(void)
{
    YAZ_CHECK(expect_pqf("a", "@attrset Bib-1 a", YAZ_PQF_ERROR_NONE));
    YAZ_CHECK(expect_pqf("@attr 1=4 a", "@attrset Bib-1 @attr 1=4 a", YAZ_PQF_ERROR_NONE));
    YAZ_CHECK(expect_pqf("@attr 1=title a", "@attrset Bib-1 @attr 1=title a", YAZ_PQF_ERROR_NONE));
    YAZ_CHECK(expect_pqf("@attr \"1=a b\" x", "@attrset Bib-1 @attr \"1=a b\" x", YAZ_PQF_ERROR_NONE));
    YAZ_CHECK(expect_pqf("@attr 1=a\\ @or\\ b x", "@attrset Bib-1 @attr \"1=a @or b\" x", YAZ_PQF_ERROR_NONE));
    YAZ_CHECK(expect_pqf("@attr 1=a\\\\b x", "@attrset Bib-1 @attr 1=a\\\\b x", YAZ_PQF_ERROR_NONE));
    YAZ_CHECK(expect_pqf("a b", "", YAZ_PQF_ERROR_EXTRA));
    YAZ_CHECK(expect_pqf("@and a", "", YAZ_PQF_ERROR_MISSING));
    YAZ_CHECK(expect_pqf("@attr p=q a", "", YAZ_PQF_ERROR_BAD_INTEGER));
    /* an attribute is parsed from its own token, never from later ones */
    YAZ_CHECK(expect_pqf("@attr gils 1=4 a",
                         "@attrset Bib-1 @attr GILS 1=4 a",
                         YAZ_PQF_ERROR_NONE));
    YAZ_CHECK(expect_pqf("@attr gils \"1=4\" a",
                         "@attrset Bib-1 @attr GILS 1=4 a",
                         YAZ_PQF_ERROR_NONE));
    YAZ_CHECK(expect_pqf("@attr gils 1 a",
                         "",
                         YAZ_PQF_ERROR_BADATTR));
    YAZ_CHECK(expect_pqf("@attr gils 1 =5",
                         "",
                         YAZ_PQF_ERROR_BADATTR));
    YAZ_CHECK(expect_pqf("@or @attr gils 1 a =5",
                         "",
                         YAZ_PQF_ERROR_BADATTR));
    YAZ_CHECK(expect_pqf("@attr 1= a",
                         "@attrset Bib-1 @attr 1=0 a",
                         YAZ_PQF_ERROR_NONE));
    YAZ_CHECK(expect_pqf("@attr 1= 5",
                         "@attrset Bib-1 @attr 1=0 5",
                         YAZ_PQF_ERROR_NONE));
    YAZ_CHECK(expect_pqf("@prox 0 0 0 0 k 0 a b",
                         "@attrset Bib-1 @prox 0 0 0 0 k 0 a b",
                         YAZ_PQF_ERROR_NONE));
    YAZ_CHECK(expect_pqf("@prox 0 0 0 0 3 0 a b", "",
                         YAZ_PQF_ERROR_PROXIMITY));
    YAZ_CHECK(expect_pqf("@attr 1=12345678901 x", "@attrset Bib-1 @attr 1=12345678901 x", YAZ_PQF_ERROR_NONE));
    YAZ_CHECK(expect_pqf("@attr 1=1234567890.1 x", "@attrset Bib-1 @attr 1=1234567890.1 x", YAZ_PQF_ERROR_NONE));
    YAZ_CHECK(expect_pqf("@1=4 a", "@attrset Bib-1 @attr 1=4 a", YAZ_PQF_ERROR_NONE));
    /* quoted term is a term, even if it looks like attribute short form */
    YAZ_CHECK(expect_pqf("\"@1=4\"", "@attrset Bib-1 \\@1=4", YAZ_PQF_ERROR_NONE));
    YAZ_CHECK(expect_pqf("{@1=4}", "@attrset Bib-1 \\@1=4", YAZ_PQF_ERROR_NONE));
    YAZ_CHECK(expect_pqf("\"@1=4 a @and b\"", "@attrset Bib-1 \"@1=4 a @and b\"", YAZ_PQF_ERROR_NONE));
    YAZ_CHECK(expect_pqf("@not @attr 1=4 \"@1=4 a @and b\" @attr 1=1018 c",
                         "@attrset Bib-1 @not @attr 1=4 \"@1=4 a @and b\" @attr 1=1018 c",
                         YAZ_PQF_ERROR_NONE));
    /* a term with NUL is written whole, and so is what follows it */
    YAZ_CHECK(expect_pqf("\\x00", "@attrset Bib-1 \"\\x00\"", YAZ_PQF_ERROR_NONE));
    YAZ_CHECK(expect_pqf("@not a\\x0012 b", "@attrset Bib-1 @not \"a\\x0012\" b", YAZ_PQF_ERROR_NONE));
    YAZ_CHECK(expect_pqf("@not \"a \\\\\\x00\" b", "@attrset Bib-1 @not \"a \\\\\\x00\" b", YAZ_PQF_ERROR_NONE));
    /* a null term is separated from the operand that follows it */
    YAZ_CHECK(expect_pqf("@and @term null a @term general \"b c\"",
                         "@attrset Bib-1 @and @term null x \"b c\"",
                         YAZ_PQF_ERROR_NONE));
    YAZ_CHECK(expect_pqf("@and @term null a @attr 1=4 @term string b",
                         "@attrset Bib-1 @and @term null x @attr 1=4 @term string b",
                         YAZ_PQF_ERROR_NONE));
}

static void tst_term_type(void)
{
    YAZ_PQF_Parser parser = yaz_pqf_create();
    ODR odr = odr_createmem(ODR_ENCODE);
    Odr_oid *set = 0;
    Z_AttributesPlusTerm *apt;
    Z_RPNQuery *rpn;

    /* @term applies to the query that follows it and nothing else */
    YAZ_CHECK(expect_pqf("@not @attr 1=4 @term numeric 2026 @attr 1=1044 office",
                         "@attrset Bib-1 @not @attr 1=4 @term numeric 2026 "
                         "@attr 1=1044 office", YAZ_PQF_ERROR_NONE));
    YAZ_CHECK(expect_pqf("@and @term string a b",
                         "@attrset Bib-1 @and @term string a b",
                         YAZ_PQF_ERROR_NONE));
    YAZ_CHECK(expect_pqf("@and @term numeric @or 1 @term general a b",
                         "@attrset Bib-1 @and @or @term numeric 1 a b",
                         YAZ_PQF_ERROR_NONE));
    YAZ_CHECK(expect_pqf("@term numeric @and 1 2",
                         "@attrset Bib-1 @and @term numeric 1 @term numeric 2",
                         YAZ_PQF_ERROR_NONE));

    /* .. and does not carry over to the next query of the same parser */
    apt = yaz_pqf_scan(parser, odr, &set, "@attr 1=4 @term numeric 7");
    YAZ_CHECK(apt && apt->term && apt->term->which == Z_Term_numeric);
    apt = yaz_pqf_scan(parser, odr, &set, "@attr 1=4 a");
    YAZ_CHECK(apt && apt->term && apt->term->which == Z_Term_general);
    YAZ_CHECK(!yaz_pqf_parse(parser, odr, "@term numeric @and 1"));
    rpn = yaz_pqf_parse(parser, odr, "a");
    YAZ_CHECK(rpn && rpn->RPNStructure->which == Z_RPNStructure_simple &&
              rpn->RPNStructure->u.simple->u.attributesPlusTerm->term->which
              == Z_Term_general);

    odr_destroy(odr);
    yaz_pqf_destroy(parser);
}

static void tst_term_create(void)
{
    ODR o = odr_createmem(ODR_ENCODE);
    const char data[] = { 'a', '\0', 'b' };
    Z_Term *term = z_Term_create(o, Z_Term_general, data, sizeof(data));

    YAZ_CHECK(term);
    YAZ_CHECK_EQ(term->which, Z_Term_general);
    YAZ_CHECK_EQ(term->u.general->len, sizeof(data));
    YAZ_CHECK(memcmp(term->u.general->buf, data, sizeof(data)) == 0);
    YAZ_CHECK(!z_Term_create(o, Z_Term_general, "", (size_t) INT_MAX + 1));
    YAZ_CHECK_EQ(odr_geterror(o), OLENOV);
    odr_reset(o);
    YAZ_CHECK(!z_Term_create(o, Z_Term_general, "", (size_t) -1));
    YAZ_CHECK_EQ(odr_geterror(o), OLENOV);
    odr_destroy(o);
}

static void check_complexity(YAZ_PQF_Parser parser, ODR odr,
                             WRBUF query, int allowed)
{
    Z_RPNQuery *rpn = yaz_pqf_parse(parser, odr, wrbuf_cstr(query));
    const char *msg;
    size_t offset;
    int error = yaz_pqf_error(parser, &msg, &offset);
    YAZ_CHECK_EQ(rpn != 0, allowed);
    YAZ_CHECK_EQ(error, allowed ? YAZ_PQF_ERROR_NONE : YAZ_PQF_ERROR_COMPLEXITY);
    YAZ_CHECK(offset <= wrbuf_len(query));
    if (!allowed)
    {
        YAZ_CHECK(!strcmp(msg, "query complexity limit exceeded"));
        YAZ_CHECK(offset > 0);
    }
    odr_reset(odr);
    /* Both parser entry points must apply the same bounds. */
    YAZ_CHECK_EQ(p_query_rpn(odr, wrbuf_cstr(query)) != 0, allowed);
    odr_reset(odr);
    /* A rejected query must not poison later uses of the same parser. */
    YAZ_CHECK(yaz_pqf_parse(parser, odr, "@and a b") != 0);
    YAZ_CHECK_EQ(yaz_pqf_error(parser, &msg, &offset), YAZ_PQF_ERROR_NONE);
    odr_reset(odr);
}

static void balanced_query(WRBUF query, unsigned int nodes)
{
    if (nodes == 1)
        wrbuf_puts(query, "x ");
    else
    {
        unsigned int left = (nodes - 1) / 2;
        if (!(left & 1))
            left--;
        wrbuf_puts(query, "@and ");
        balanced_query(query, left);
        balanced_query(query, nodes - 1 - left);
    }
}

static void tst_complexity(void)
{
    static const char *prefix[] = {
        "@and ", "@or ", "@not ", "@prox 0 0 0 0 k 0 ",
        "@term general ", "@attr 1=4 "
    };
    YAZ_PQF_Parser parser = yaz_pqf_create();
    ODR odr = odr_createmem(ODR_ENCODE);
    WRBUF query = wrbuf_alloc();
    int extra, right;
    unsigned int i;
    for (size_t kind = 0; kind < sizeof(prefix) / sizeof(*prefix); kind++)
        for (right = 0; right <= (kind < 4); right++)
            for (extra = 0; extra <= 1; extra++)
            {
                unsigned int nesting = YAZ_PQF_MAX_DEPTH - 1 + extra;
                wrbuf_rewind(query);
                for (i = 0; i < nesting; i++)
                {
                    wrbuf_puts(query, prefix[kind]);
                    if (right)
                        wrbuf_puts(query, "x ");
                }
                wrbuf_puts(query, "x ");
                if (kind < 4 && !right)
                    for (i = 0; i < nesting; i++)
                        wrbuf_puts(query, "x ");
                check_complexity(parser, odr, query, !extra);
            }
    /* A very deep, incomplete remote query must fail at the bound. */
    wrbuf_rewind(query);
    for (i = 0; i < 20000; i++)
        wrbuf_puts(query, "@and ");
    check_complexity(parser, odr, query, 0);

    /* Shallow balanced trees exercise the independent total-work bound. */
    wrbuf_rewind(query);
    balanced_query(query, YAZ_PQF_MAX_NODES - 1);
    check_complexity(parser, odr, query, 1);
    for (extra = 0; extra <= 1; extra++)
    {
        wrbuf_rewind(query);
        for (i = 0; i <= (unsigned int) extra; i++)
            wrbuf_puts(query, "@term general ");
        balanced_query(query, YAZ_PQF_MAX_NODES - 1);
        check_complexity(parser, odr, query, !extra);
    }

    /* Attributes are counted once per term below them: 64 on 1024 terms. */
    for (extra = 0; extra <= 1; extra++)
    {
        wrbuf_rewind(query);
        for (i = 0; i < YAZ_PQF_MAX_APPLIED / 1024; i++)
            wrbuf_printf(query, "@attr %u=1 ", i + 1);
        wrbuf_puts(query, "@or ");
        balanced_query(query, 2 * 1023 - 1);
        wrbuf_puts(query, extra ? "@attr 99=1 x" : "x");
        check_complexity(parser, odr, query, !extra);
    }

    /* So are the octets of a string value, here on 1 and on 1024 terms. */
    for (unsigned int terms = 1; terms <= 1024; terms *= 1024)
        for (extra = 0; extra <= 1; extra++)
        {
            wrbuf_rewind(query);
            wrbuf_puts(query, "@attr 1=");
            for (i = 0; i < YAZ_PQF_MAX_APPLIED_BYTES / terms + extra; i++)
                wrbuf_putc(query, 'a');
            wrbuf_puts(query, " ");
            balanced_query(query, 2 * terms - 1);
            check_complexity(parser, odr, query, !extra);
        }

    /* A string value that is overridden on a term does not count there. */
    for (extra = 0; extra <= 1; extra++)
    {
        wrbuf_rewind(query);
        wrbuf_puts(query, "@attr 1=");
        for (i = 0; i < YAZ_PQF_MAX_APPLIED_BYTES; i++)
            wrbuf_putc(query, 'a');
        wrbuf_puts(query, " @or @or @attr 1=4 a @attr 1=b b ");
        wrbuf_puts(query, extra ? "c" : "@attr 1=5 c");
        check_complexity(parser, odr, query, !extra);
    }
    wrbuf_destroy(query);
    odr_destroy(odr);
    yaz_pqf_destroy(parser);
}

static void tst_scan(void)
{
    YAZ_PQF_Parser parser = yaz_pqf_create();
    ODR odr = odr_createmem(ODR_ENCODE);
    Odr_oid stale[] = { 1, 2, 3, -1 };
    Odr_oid *set = stale;
    Z_AttributesPlusTerm *apt;
    const char *msg;
    size_t offset;

    apt = yaz_pqf_scan(parser, odr, &set, "@attr 1=4 a");
    YAZ_CHECK(apt && apt->attributes && apt->term);
    YAZ_CHECK(set && !oid_oidcmp(set, yaz_oid_attset_bib_1));

    set = stale;
    apt = yaz_pqf_scan(parser, odr, &set, "@attrset gils @attr 1=4 a");
    YAZ_CHECK(apt && apt->attributes && apt->term);
    YAZ_CHECK(set && !oid_oidcmp(set, yaz_oid_attset_gils));

    /* An unknown attribute set fails the parse and must not leave the
       caller's attribute set pointer as it was. */
    set = stale;
    YAZ_CHECK(!yaz_pqf_scan(parser, odr, &set, "@attrset nosuch"));
    YAZ_CHECK_EQ(yaz_pqf_error(parser, &msg, &offset), YAZ_PQF_ERROR_ATTSET);
    YAZ_CHECK(set == 0);

    set = stale;
    YAZ_CHECK(!yaz_pqf_scan(parser, odr, &set, "@attrset nosuch a"));
    YAZ_CHECK_EQ(yaz_pqf_error(parser, &msg, &offset), YAZ_PQF_ERROR_ATTSET);
    YAZ_CHECK(set == 0);

    set = stale;
    YAZ_CHECK(!yaz_pqf_scan_attribute_list(parser, odr, &set,
                                           "@attrset nosuch"));
    YAZ_CHECK_EQ(yaz_pqf_error(parser, &msg, &offset), YAZ_PQF_ERROR_ATTSET);
    YAZ_CHECK(set == 0);

    /* A bad attribute list is an error too, not a term without attributes. */
    set = stale;
    YAZ_CHECK(!yaz_pqf_scan(parser, odr, &set, "@attr p=q a"));
    YAZ_CHECK_EQ(yaz_pqf_error(parser, &msg, &offset),
                 YAZ_PQF_ERROR_BAD_INTEGER);
    YAZ_CHECK(set != stale);

    YAZ_CHECK(!yaz_pqf_scan(parser, odr, &set, "@attr gils 1 =5"));
    YAZ_CHECK_EQ(yaz_pqf_error(parser, &msg, &offset), YAZ_PQF_ERROR_BADATTR);
    YAZ_CHECK(!yaz_pqf_parse_facet_list(odr, "@attr gils 1 =5"));

    odr_destroy(odr);
    yaz_pqf_destroy(parser);
}

/* An operand that PQF cannot express is written as one operand */
static void tst_result_attr(void)
{
    ODR odr = odr_createmem(ODR_ENCODE);
    WRBUF w = wrbuf_alloc();
    Z_RPNQuery *rpn = p_query_rpn(odr, "@and @set 1 \"b c\"");

    YAZ_CHECK(rpn);
    if (rpn)
    {
        Z_Operand *zo = rpn->RPNStructure->u.complex->s1->u.simple;
        Z_ResultSetPlusAttributes *ra = (Z_ResultSetPlusAttributes *)
            odr_malloc(odr, sizeof(*ra));

        ra->resultSet = zo->u.resultSetId;
        ra->attributes = (Z_AttributeList *)
            odr_malloc(odr, sizeof(*ra->attributes));
        ra->attributes->num_attributes = 0;
        ra->attributes->attributes = 0;
        zo->which = Z_Operand_resultAttr;
        zo->u.resultAttr = ra;

        yaz_rpnquery_to_wrbuf(w, rpn);
        YAZ_CHECK(!strcmp(wrbuf_cstr(w), "@attrset Bib-1 @and "
                          "\"(unknown simple structure)\" \"b c\""));
        YAZ_CHECK(p_query_rpn(odr, wrbuf_cstr(w)) != 0);
    }
    wrbuf_destroy(w);
    odr_destroy(odr);
}

/* Writes a facet whose use attribute holds the string s1 (and s2), followed
   by a numeric facet, and reads the text back: there are still two facets,
   the first with the string expect_use. A value of two members is reported
   as an error, since it is not one field name */
static int expect_facet(const char *s1, const char *s2, const char *expect_use)
{
    ODR odr = odr_createmem(ODR_ENCODE);
    WRBUF w = wrbuf_alloc();
    Z_FacetList *fl = yaz_pqf_parse_facet_list(odr, "@attr 1=x, @attr 1=4");
    Z_ComplexAttribute *c =
        fl->elements[0]->attributes->attributes[0]->value.complex;
    Z_StringOrNumeric son[2], *list[2];
    struct yaz_facet_attr av;
    int res = 0;

    list[0] = son;
    list[1] = son + 1;
    son[0].which = son[1].which = Z_StringOrNumeric_string;
    son[0].u.string = odr_strdup(odr, s1);
    son[1].u.string = odr_strdup_null(odr, s2);
    c->list = list;
    c->num_list = s2 ? 2 : 1;

    yaz_facet_attr_init(&av);
    yaz_facet_attr_get_z_attributes(fl->elements[0]->attributes, &av);
    YAZ_CHECK_EQ(av.errcode != 0, s2 != 0);

    yaz_facet_list_to_wrbuf(w, fl);
    fl = yaz_pqf_parse_facet_list(odr, wrbuf_cstr(w));
    if (fl && fl->num == 2)
    {
        yaz_facet_attr_init(&av);
        yaz_facet_attr_get_z_attributes(fl->elements[0]->attributes, &av);
        res = !av.errcode && av.useattr && !strcmp(av.useattr, expect_use)
            && fl->elements[0]->attributes->attributes[0]->which ==
            Z_AttributeValue_complex
            && fl->elements[1]->attributes->attributes[0]->which ==
            Z_AttributeValue_numeric;
    }
    wrbuf_destroy(w);
    odr_destroy(odr);
    return res;
}

static void tst_facet_list(void)
{
    YAZ_CHECK(expect_facet("a", 0, "a"));
    YAZ_CHECK(expect_facet("a b", 0, "a b"));
    YAZ_CHECK(expect_facet("a=1", 0, "a=1"));
    YAZ_CHECK(expect_facet("a,", 0, "a,"));
    YAZ_CHECK(expect_facet("a,@1=b", 0, "a,@1=b"));
    YAZ_CHECK(expect_facet("a\\,@1=b", 0, "a\\,@1=b"));
    YAZ_CHECK(expect_facet("a", "@1=b", "a,@1=b"));
    YAZ_CHECK(expect_facet("a", "@attr 1=b ", "a,@attr 1=b "));
    YAZ_CHECK(expect_facet("", 0, ""));
    YAZ_CHECK(expect_facet("7", 0, "7"));
    YAZ_CHECK(expect_facet("007", 0, "007"));
    YAZ_CHECK(expect_facet("99999999999999999999", 0, "99999999999999999999"));
    YAZ_CHECK(expect_facet("7a", 0, "7a"));
    YAZ_CHECK(expect_facet("0", "7", "0,7"));
}

/* CCL and Z39.58 query text is written in full when it holds a NUL */
static void tst_octet_query(void)
{
    char buf[] = "a\0 or \xc3\xa6";
    Odr_oct oct;
    Z_Query q;
    WRBUF w = wrbuf_alloc();

    oct.buf = buf;
    oct.len = sizeof(buf) - 1;

    q.which = Z_Query_type_2;
    q.u.type_2 = &oct;
    yaz_query_to_wrbuf(w, &q);
    YAZ_CHECK(!strcmp(wrbuf_cstr(w), "CCL a\\x00 or \xc3\xa6"));

    wrbuf_rewind(w);
    q.which = Z_Query_type_100;
    q.u.type_100 = &oct;
    yaz_query_to_wrbuf(w, &q);
    YAZ_CHECK(!strcmp(wrbuf_cstr(w), "Z39.58 a\\x00 or \xc3\xa6"));

    wrbuf_destroy(w);
}

int main (int argc, char **argv)
{
    YAZ_CHECK_INIT(argc, argv);
    tst();
    tst_result_attr();
    tst_octet_query();
    tst_term_create();
    tst_complexity();
    tst_scan();
    tst_term_type();
    tst_facet_list();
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

