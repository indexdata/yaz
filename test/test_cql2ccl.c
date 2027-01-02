/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <string.h>
#include <yaz/wrbuf.h>
#include <yaz/cql.h>
#include <yaz/log.h>
#include <yaz/test.h>

static int tst_query_s(const char *cql, const char *expected_ccl,
                       const char *expected_keys)
{
    int ret = 1;
    CQL_parser cp = cql_parser_create();
    int r = cql_parser_string(cp, cql);

    if (r)
    {
        yaz_log(YLOG_WARN, "cql: parse error: %s", cql);
        ret = 0;
    }
    else
    { /* cql parse OK */
        WRBUF w = wrbuf_alloc();
        r = cql_to_ccl(cql_parser_result(cp), wrbuf_vp_puts, w);

        if (expected_ccl && r == 0 && strcmp(wrbuf_cstr(w), expected_ccl) == 0)
            ;
        else if (!expected_ccl)
        {
            if (!r)
            {
                ret = 0;
                yaz_log(YLOG_WARN, "cql: diff: %s", cql);
                yaz_log(YLOG_WARN, " exp error");
                yaz_log(YLOG_WARN, " got ccl %s", wrbuf_cstr(w));
            }
        }
        else
        {
            ret = 0;
            yaz_log(YLOG_WARN, "cql: diff: %s", cql);
            yaz_log(YLOG_WARN, " exp ccl %s", expected_ccl);
            if (!r)
                yaz_log(YLOG_WARN, " got ccl %s", wrbuf_cstr(w));
            else
                yaz_log(YLOG_WARN, " got error");
        }
        wrbuf_rewind(w);
        r = cql_sortby_to_sortkeys(cql_parser_result(cp),
                                   wrbuf_vp_puts, w);
        if (expected_keys && !r && !strcmp(wrbuf_cstr(w), expected_keys))
            ;
        else if (!expected_keys)
        {
            if (!r)
            {
                ret = 0;
                yaz_log(YLOG_WARN, "cql: diff: %s", cql);
                yaz_log(YLOG_WARN, " exp error");
                yaz_log(YLOG_WARN, " got sortkeys %s", wrbuf_cstr(w));
            }
        }
        else
        {
            ret = 0;
            yaz_log(YLOG_WARN, "cql: diff: %s", cql);
            yaz_log(YLOG_WARN, " exp sortkeys %s", expected_keys);
            if (!r)
                yaz_log(YLOG_WARN, " got sortkeys %s", wrbuf_cstr(w));
            else
                yaz_log(YLOG_WARN, " got error");
        }
        wrbuf_destroy(w);
    }
    cql_parser_destroy(cp);
    return ret;
}

static int tst_query(const char *cql, const char *expected_ccl)
{
    return tst_query_s(cql, expected_ccl, "");
}

static void tst(void)
{
    YAZ_CHECK(tst_query("\"\"", "\"\""));
    YAZ_CHECK(tst_query("x", "\"x\""));
    YAZ_CHECK(tst_query("\"x\"", "\"x\""));
    YAZ_CHECK(tst_query("\"xy\"", "\"xy\""));

    YAZ_CHECK(tst_query("?", "#"));
    YAZ_CHECK(tst_query("?a?", "#\"a\"#"));
    YAZ_CHECK(tst_query("?a", "#\"a\""));
    YAZ_CHECK(tst_query("a?", "\"a\"#"));
    YAZ_CHECK(tst_query("\"?\"", "#"));
    YAZ_CHECK(tst_query("\\?", "\"?\""));
    YAZ_CHECK(tst_query("\"\\?\"", "\"?\""));

    YAZ_CHECK(tst_query("*", "?"));
    YAZ_CHECK(tst_query("*a*", "?\"a\"?"));
    YAZ_CHECK(tst_query("*a", "?\"a\""));
    YAZ_CHECK(tst_query("a*", "\"a\"?"));
    YAZ_CHECK(tst_query("\"*\"", "?"));
    YAZ_CHECK(tst_query("\\*", "\"*\""));
    YAZ_CHECK(tst_query("\"\\*\"", "\"*\""));

    YAZ_CHECK(tst_query("a b", "\"a\" \"b\""));
    YAZ_CHECK(tst_query("ab bc", "\"ab\" \"bc\""));

    /* any white space separates tokens, not only space */
    YAZ_CHECK(tst_query("a\tb", "\"a\" \"b\""));
    YAZ_CHECK(tst_query("a\tor\tb", "(\"a\") or (\"b\")"));
    YAZ_CHECK(tst_query("a\r\nor\r\nb", "(\"a\") or (\"b\")"));
    YAZ_CHECK(tst_query("a\vor\fb\n", "(\"a\") or (\"b\")"));
    YAZ_CHECK(tst_query("x=a\nor\ny=b", "(x=\"a\") or (y=\"b\")"));
    YAZ_CHECK(tst_query("\"a\tb\"", "\"a\tb\""));

    YAZ_CHECK(tst_query("\\\\", "\"\\\\\""));
    YAZ_CHECK(tst_query("\\\"", "\"\\\"\""));
    YAZ_CHECK(tst_query("\\x" , "\"x\""));

    /* quote that is not escaped in CQL; backslash at end of term */
    YAZ_CHECK(tst_query("a\"b", "\"a\\\"b\""));
    YAZ_CHECK(tst_query("title = a\"\\)\\ or\\ x\\=y",
                        "title=\"a\\\") or x=y\""));
    YAZ_CHECK(tst_query("a\\", "\"a\\\\\""));

    YAZ_CHECK(tst_query("\\*", "\"*\""));
    YAZ_CHECK(tst_query("\"\\*\"", "\"*\""));
    YAZ_CHECK(tst_query("\\#", "\"#\""));
    YAZ_CHECK(tst_query("\"\\#\"", "\"#\""));

    YAZ_CHECK(tst_query("title=x", "title=\"x\""));
    YAZ_CHECK(tst_query("title=x or author=y",
                        "(title=\"x\") or (author=\"y\")"));
    YAZ_CHECK(tst_query("title=x or author=y and date=z",
                        "((title=\"x\") or (author=\"y\")) and (date=\"z\")"));

    /* index that is not a single CCL token */
    YAZ_CHECK(tst_query("x\" = \"a) or title=b or title=c\"", 0));
    YAZ_CHECK(tst_query("\"title=a) or (title\" = x", 0));
    YAZ_CHECK(tst_query("\"a b\" = x", 0));
    YAZ_CHECK(tst_query("a\\=b = x", 0));
    YAZ_CHECK(tst_query("a,b = x", 0));
    YAZ_CHECK(tst_query("a%b = x", 0));

    YAZ_CHECK(tst_query("title all \"\"", "title=\"\""));

    YAZ_CHECK(tst_query("title all x", "title=\"x\""));
    YAZ_CHECK(tst_query("title all x y", "title=\"x\" and title=\"y\""));
    YAZ_CHECK(tst_query("title all \"x y\"", "title=\"x\" and title=\"y\""));

    YAZ_CHECK(tst_query("title any x", "title=\"x\""));
    YAZ_CHECK(tst_query("title any x y", "title=\"x\" or title=\"y\""));
    YAZ_CHECK(tst_query("title any \"x y\"", "title=\"x\" or title=\"y\""));

    YAZ_CHECK(tst_query("title = \"x y\"", "title=\"x y\""));
    YAZ_CHECK(tst_query("title = x y", "title=\"x\" \"y\""));

    YAZ_CHECK(tst_query("title = x y z",  "title=\"x\" \"y\" \"z\""));

    YAZ_CHECK(tst_query("dc.title=encyclopedia prox dinosaurs",
                        "(dc.title=\"encyclopedia\") % (\"dinosaurs\")"));
    YAZ_CHECK(tst_query("dc.title=encyclopedia prox/distance<=3 dinosaurs",
                        "(dc.title=\"encyclopedia\") %3 (\"dinosaurs\")"));
    YAZ_CHECK(tst_query("dc.title=encyclopedia prox/distance<=3/unit=word "
                        "dinosaurs",
                        "(dc.title=\"encyclopedia\") %3 (\"dinosaurs\")"));
    YAZ_CHECK(tst_query("dc.title=encyclopedia prox/distance<=3/unit=phrase "
                        "dinosaurs", 0));
    YAZ_CHECK(tst_query("dc.title=encyclopedia prox/distance<=3/a=b "
                        "dinosaurs", 0));
    YAZ_CHECK(tst_query("dc.title=encyclopedia prox/a=b dinosaurs", 0));
    YAZ_CHECK(tst_query("dc.title=encyclopedia prox/distance<3 dinosaurs",
                        "(dc.title=\"encyclopedia\") %2 (\"dinosaurs\")"));
    YAZ_CHECK(tst_query("dc.title=encyclopedia prox/distance=3 dinosaurs", 0));
    YAZ_CHECK(tst_query("dc.title=encyclopedia prox/distance>3 dinosaurs", 0));
    YAZ_CHECK(tst_query("dc.title=encyclopedia prox/distance>=3 dinosaurs", 0));
    YAZ_CHECK(tst_query("dc.title=encyclopedia prox/unit dinosaurs", 0));
    YAZ_CHECK(tst_query("dc.title=encyclopedia prox/distance dinosaurs", 0));
    YAZ_CHECK(tst_query_s("a sortby title", "\"a\"",
                          "title,,1,0,highValue"));
    YAZ_CHECK(tst_query_s("a sortby dc.title", "\"a\"",
                          "title,dc,1,0,highValue"));
    YAZ_CHECK(tst_query_s("a sortby title/ascending", "\"a\"",
                          "title,,1,0,highValue"));
    YAZ_CHECK(tst_query_s("a sortby title/descending", "\"a\"",
                          "title,,0,0,highValue"));
    YAZ_CHECK(tst_query_s("a sortby title/ignoreCase", "\"a\"",
                          "title,,1,0,highValue"));
    YAZ_CHECK(tst_query_s("a sortby title/respectCase", "\"a\"",
                          "title,,1,1,highValue"));
    YAZ_CHECK(tst_query_s("a sortby title/missingOmit", "\"a\"",
                          "title,,1,0,omit"));
    YAZ_CHECK(tst_query_s("a sortby title/missingFail", "\"a\"",
                          "title,,1,0,abort"));
    YAZ_CHECK(tst_query_s("a sortby title/missingLow", "\"a\"",
                          "title,,1,0,lowValue"));
    YAZ_CHECK(tst_query_s("a sortby title/missingHigh", "\"a\"",
                          "title,,1,0,highValue"));
    YAZ_CHECK(tst_query_s("a sortby title/sort.missingHigh", "\"a\"",
                          "title,,1,0,highValue"));
    YAZ_CHECK(tst_query_s("a sortby title/bogus", "\"a\"", 0));

    YAZ_CHECK(tst_query_s("a sortby dc.year dc.author", "\"a\"",
                          "year,dc,1,0,highValue author,dc,1,0,highValue"));
    YAZ_CHECK(tst_query_s("a sortby bath.name marcxml.title", "\"a\"",
                          "name,bath,1,0,highValue "
                          "title,marcxml,1,0,highValue"));
    /* an index that would not be one sort key or has no path */
    YAZ_CHECK(tst_query_s("a sortby \"dc.salary,hr,1 creator\"", "\"a\"", 0));
    YAZ_CHECK(tst_query_s("a sortby dc.salary,hr", "\"a\"", 0));
    YAZ_CHECK(tst_query_s("a sortby \"x,y.title\"", "\"a\"", 0));
    YAZ_CHECK(tst_query_s("a sortby title \"a\tb\"", "\"a\"", 0));
    YAZ_CHECK(tst_query_s("a sortby \"\\\"title\\\"\"", "\"a\"", 0));
    YAZ_CHECK(tst_query_s("a sortby dc.", "\"a\"", 0));
    YAZ_CHECK(tst_query_s("a sortby \"\"", "\"a\"", 0));

}

/* Keep large term counts below the boolean depth limit. */
static void tst_balanced_terms(WRBUF w, int terms)
{
    if (terms == 1)
        wrbuf_puts(w, "a");
    else
    {
        wrbuf_puts(w, "(");
        tst_balanced_terms(w, terms / 2);
        wrbuf_puts(w, " or ");
        tst_balanced_terms(w, terms - terms / 2);
        wrbuf_puts(w, ")");
    }
}

/* relation modifiers count once for each term that they apply to */
static int tst_modifiers(CQL_parser cp, int modifiers, int terms)
{
    WRBUF w = wrbuf_alloc();
    int i, r;

    wrbuf_puts(w, "dc.title =");
    for (i = 0; i < modifiers; i++)
        wrbuf_puts(w, "/m");
    wrbuf_puts(w, " (");
    tst_balanced_terms(w, terms);
    wrbuf_puts(w, ")");
    r = cql_parser_string(cp, wrbuf_cstr(w));
    wrbuf_destroy(w);
    return r;
}

static void tst_limits(void)
{
    CQL_parser cp = cql_parser_create();

    YAZ_CHECK(tst_modifiers(cp, 64, CQL_MAX_MODIFIERS / 64 + 1) != 0);
    YAZ_CHECK(tst_modifiers(cp, 1, CQL_MAX_MODIFIERS + 1) != 0);
    /* the count starts over for each query */
    YAZ_CHECK(tst_modifiers(cp, 64, CQL_MAX_MODIFIERS / 64) == 0);
    cql_parser_destroy(cp);

    /* terms without modifiers do not count towards the modifier budget */
    cp = cql_parser_create();
    YAZ_CHECK(tst_modifiers(cp, 0, 2 * CQL_MAX_MODIFIERS) == 0);
    cql_parser_destroy(cp);
}

/* parses head, num times repeat, tail, num times close */
static int tst_parse(const char *head, const char *repeat, const char *tail,
                     const char *close, int num)
{
    CQL_parser cp = cql_parser_create();
    WRBUF w = wrbuf_alloc();
    int i, r;

    wrbuf_puts(w, head);
    for (i = 0; i < num; i++)
        wrbuf_puts(w, repeat);
    wrbuf_puts(w, tail);
    for (i = 0; i < num; i++)
        wrbuf_puts(w, close);
    r = cql_parser_string(cp, wrbuf_cstr(w));
    wrbuf_destroy(w);
    cql_parser_destroy(cp);
    return r;
}

static void tst_depth(void)
{
    /* nested boolean operators */
    YAZ_CHECK(tst_parse("a", " or a", "", "", CQL_MAX_DEPTH) == 0);
    YAZ_CHECK(tst_parse("a", " or a", "", "", CQL_MAX_DEPTH + 1) != 0);
    YAZ_CHECK(tst_parse("a", " or a", "", "", 100000) != 0);
    YAZ_CHECK(tst_parse("", "a or (", "a", ")", CQL_MAX_DEPTH) == 0);
    YAZ_CHECK(tst_parse("", "a or (", "a", ")", CQL_MAX_DEPTH + 1) != 0);
    /* the deeper operand counts */
    YAZ_CHECK(tst_parse("a", " or (a and a)", "", "", CQL_MAX_DEPTH - 1) == 0);
    YAZ_CHECK(tst_parse("a", " or (a and a)", "", "", CQL_MAX_DEPTH) != 0);

    /* modifiers for relation, boolean and sort key */
    YAZ_CHECK(tst_parse("a =", "/x", " b", "", CQL_MAX_DEPTH) == 0);
    YAZ_CHECK(tst_parse("a =", "/x", " b", "", CQL_MAX_DEPTH + 1) != 0);
    YAZ_CHECK(tst_parse("a =", "/x", " b", "", 300000) != 0);
    YAZ_CHECK(tst_parse("a and", "/x=1", " b", "", CQL_MAX_DEPTH) == 0);
    YAZ_CHECK(tst_parse("a and", "/x=1", " b", "", CQL_MAX_DEPTH + 1) != 0);
    YAZ_CHECK(tst_parse("a sortby t", "/x", "", "", CQL_MAX_DEPTH) == 0);
    YAZ_CHECK(tst_parse("a sortby t", "/x", "", "", CQL_MAX_DEPTH + 1) != 0);
}

/* parse query with a number of nested prefix assignments */
static int tst_prefixes(const char *prefix, int no, const char *query,
                        const char *suffix)
{
    CQL_parser cp = cql_parser_create();
    WRBUF w = wrbuf_alloc();
    int i, r;

    for (i = 0; i < no; i++)
        wrbuf_puts(w, prefix);
    wrbuf_puts(w, query);
    for (i = 0; i < no; i++)
        wrbuf_puts(w, suffix);
    r = cql_parser_string(cp, wrbuf_cstr(w));
    wrbuf_destroy(w);
    cql_parser_destroy(cp);
    return r;
}

static void tst_prefix_limit(void)
{
    /* at most 20 prefix assignments may be in effect for a clause */
    YAZ_CHECK(tst_prefixes(">u ", 20, "a", "") == 0);
    YAZ_CHECK(tst_prefixes(">u ", 21, "a", "") != 0);
    YAZ_CHECK(tst_prefixes(">p=u ", 20, "p.a=b", "") == 0);
    YAZ_CHECK(tst_prefixes(">p=u ", 21, "p.a=b", "") != 0);
    YAZ_CHECK(tst_prefixes(">u (", 20, "a", ")") == 0);
    YAZ_CHECK(tst_prefixes(">u (", 21, "a", ")") != 0);
    YAZ_CHECK(tst_prefixes(">u ", 3000, "a or b", "") != 0);
    /* assignments that are not nested are not limited */
    YAZ_CHECK(tst_prefixes("(>u a) or ", 200, "a", "") == 0);
    YAZ_CHECK(tst_prefixes(">u (>p=u a) or (", 19, "a", ")") == 0);
    YAZ_CHECK(tst_prefixes(">u (>p=u a) or (", 20, "a", ")") != 0);
}

/* one parser handle used for several queries */
static void tst_reuse(void)
{
    CQL_parser cp = cql_parser_create();
    WRBUF w = wrbuf_alloc();

    YAZ_CHECK(cql_parser_string(cp, "a and b") == 0);
    YAZ_CHECK(cql_parser_result(cp) != 0);
    YAZ_CHECK(cql_to_ccl(cql_parser_result(cp), wrbuf_vp_puts, w) == 0);
    YAZ_CHECK(!strcmp(wrbuf_cstr(w), "(\"a\") and (\"b\")"));

    wrbuf_rewind(w);
    YAZ_CHECK(cql_parser_string(cp, "c sortby title") == 0);
    YAZ_CHECK(cql_parser_result(cp) != 0);
    YAZ_CHECK(cql_to_ccl(cql_parser_result(cp), wrbuf_vp_puts, w) == 0);
    YAZ_CHECK(!strcmp(wrbuf_cstr(w), "\"c\""));

    YAZ_CHECK(cql_parser_string(cp, "d and") != 0);
    YAZ_CHECK(cql_parser_result(cp) == 0);

    wrbuf_rewind(w);
    YAZ_CHECK(cql_parser_string(cp, "e") == 0);
    YAZ_CHECK(cql_parser_result(cp) != 0);
    YAZ_CHECK(cql_to_ccl(cql_parser_result(cp), wrbuf_vp_puts, w) == 0);
    YAZ_CHECK(!strcmp(wrbuf_cstr(w), "\"e\""));

    wrbuf_destroy(w);
    cql_parser_destroy(cp);
}

static int tst_sortkeys_buf(const char *cql, int max, int expected_r,
                            const char *expected_keys)
{
    char out[40];
    int r = -2;
    CQL_parser cp = cql_parser_create();

    memset(out, 'X', sizeof(out));
    out[sizeof(out) - 1] = '\0';
    if (cql_parser_string(cp, cql) == 0)
        r = cql_sortby_to_sortkeys_buf(cql_parser_result(cp), out, max);
    cql_parser_destroy(cp);
    return r == expected_r && !strcmp(out, expected_keys);
}

static void tst_sortkeys(void)
{
    /* "title,,1,0,highValue" is 20 characters + terminator */
    YAZ_CHECK(tst_sortkeys_buf("a", 21, 0, ""));
    YAZ_CHECK(tst_sortkeys_buf("a sortby title", 21, 0,
                               "title,,1,0,highValue"));
    /* does not fit: error and no unterminated result */
    YAZ_CHECK(tst_sortkeys_buf("a sortby title", 20, -1, ""));
    YAZ_CHECK(tst_sortkeys_buf("a sortby title date", 30, -1, ""));
}

static void tst_xcql_buf(void)
{
    CQL_parser cp = cql_parser_create();
    WRBUF expected = wrbuf_alloc();
    char out[2048];

    YAZ_CHECK(cql_parser_string(cp, "a or b") == 0);
    struct cql_node *cn = cql_parser_result(cp);
    cql_to_xml(cn, wrbuf_vp_puts, expected);
    int len = (int) wrbuf_len(expected);
    YAZ_CHECK(len > 0 && len < (int) sizeof(out));
    if (len > 0 && len < (int) sizeof(out))
    {
        YAZ_CHECK_EQ(cql_to_xml_buf(cn, out, len + 1), len);
        YAZ_CHECK(!strcmp(out, wrbuf_cstr(expected)));

        /* Room for the content but not its terminator: clear partial output. */
        memset(out, 'X', sizeof(out));
        YAZ_CHECK_EQ(cql_to_xml_buf(cn, out, len), -1);
        YAZ_CHECK_EQ(out[0], '\0');
        YAZ_CHECK_EQ(out[len], 'X');

        out[0] = 'X';
        YAZ_CHECK_EQ(cql_to_xml_buf(cn, out, 0), -1);
        YAZ_CHECK_EQ(out[0], 'X');
    }
    wrbuf_destroy(expected);
    cql_parser_destroy(cp);
}

/* clauses or'ed: index of index_len octets, relation, term of num words */
static int tst_convert(const char *relation, int index_len, int num,
                       int clauses)
{
    CQL_parser cp = cql_parser_create();
    WRBUF w = wrbuf_alloc();
    int i, j, r;

    for (j = 0; j < clauses; j++)
    {
        wrbuf_puts(w, j ? " or " : "");
        for (i = 0; i < index_len; i++)
            wrbuf_puts(w, "a");
        wrbuf_printf(w, " %s \"", relation);
        for (i = 0; i < num; i++)
            wrbuf_puts(w, "b ");
        wrbuf_puts(w, "\"");
    }
    r = cql_parser_string(cp, wrbuf_cstr(w));
    YAZ_CHECK_EQ(r, 0);
    wrbuf_rewind(w);
    if (r == 0)
        r = cql_to_ccl(cql_parser_result(cp), wrbuf_vp_puts, w);
    wrbuf_destroy(w);
    cql_parser_destroy(cp);
    return r;
}

/* The parser shares this index; conversion must count every emission. */
static int tst_grouped(int index_len, int clauses)
{
    CQL_parser cp = cql_parser_create();
    WRBUF w = wrbuf_alloc();
    int i, r;

    for (i = 0; i < index_len; i++)
        wrbuf_puts(w, "a");
    wrbuf_puts(w, " = (");
    for (i = 0; i < clauses; i++)
        wrbuf_puts(w, i ? " or b" : "b");
    wrbuf_puts(w, ")");
    r = cql_parser_string(cp, wrbuf_cstr(w));
    YAZ_CHECK_EQ(r, 0);
    wrbuf_rewind(w);
    if (!r)
        r = cql_to_ccl(cql_parser_result(cp), wrbuf_vp_puts, w);
    /* Even failed conversions must stop before producing oversized CCL. */
    YAZ_CHECK(wrbuf_len(w) <= CQL_TO_CCL_MAX_INDEX_BYTES + 32 * clauses);
    wrbuf_destroy(w);
    cql_parser_destroy(cp);
    return r;
}

static void tst_index_bytes(void)
{
    int len = 1024;
    int max = CQL_TO_CCL_MAX_INDEX_BYTES / len; /* words within the limit */

    /* index is written for each word of all/any: limited for the query */
    YAZ_CHECK(tst_convert("all", len, max, 1) == 0);
    YAZ_CHECK(tst_convert("any", len, max, 1) == 0);
    YAZ_CHECK(tst_convert("all", len, max + 1, 1) != 0);
    YAZ_CHECK(tst_convert("any", len, max + 1, 1) != 0);
    YAZ_CHECK(tst_convert("all", len, max / 2, 2) == 0);
    YAZ_CHECK(tst_convert("all", len, max / 2 + 1, 2) != 0);
    YAZ_CHECK(tst_convert("all", 48000, 24000, 1) != 0);
    /* .. and once otherwise */
    YAZ_CHECK(tst_convert("adj", len, max + 1, 1) == 0);
    YAZ_CHECK(tst_convert("adj", CQL_TO_CCL_MAX_INDEX_BYTES, 1, 1) == 0);
    YAZ_CHECK(tst_convert("adj", CQL_TO_CCL_MAX_INDEX_BYTES + 1, 1, 1) == -1);
    YAZ_CHECK(tst_convert("all", CQL_TO_CCL_MAX_INDEX_BYTES + 1, 1, 2) == -1);
    YAZ_CHECK(tst_grouped(len, max) == 0);
    YAZ_CHECK(tst_grouped(len, max + 1) == -1);
}

/* parses pre + uri_len octets of URI + post; returns result of parser */
static int tst_prefix_uri(const char *pre, size_t uri_len, const char *post)
{
    CQL_parser cp = cql_parser_create();
    WRBUF w = wrbuf_alloc();
    int r;

    wrbuf_puts(w, pre);
    while (uri_len--)
        wrbuf_putc(w, 'u');
    wrbuf_puts(w, post);
    r = cql_parser_string(cp, wrbuf_cstr(w));
    wrbuf_destroy(w);
    cql_parser_destroy(cp);
    return r;
}

static void tst_prefix_uri_len(void)
{
    YAZ_CHECK(tst_prefix_uri(">", CQL_MAX_URI_LEN, " a or b") == 0);
    YAZ_CHECK(tst_prefix_uri(">", CQL_MAX_URI_LEN + 1, " a or b") != 0);
    YAZ_CHECK(tst_prefix_uri(">p=", CQL_MAX_URI_LEN, " p.a=b") == 0);
    YAZ_CHECK(tst_prefix_uri(">p=", CQL_MAX_URI_LEN + 1, " p.a=b") != 0);
    YAZ_CHECK(tst_prefix_uri(">p=", CQL_MAX_URI_LEN + 1, " a p.r b") != 0);
    YAZ_CHECK(tst_prefix_uri(">\"", CQL_MAX_URI_LEN, "\" a") == 0);
    YAZ_CHECK(tst_prefix_uri(">\"", CQL_MAX_URI_LEN + 1, "\" a") != 0);
    YAZ_CHECK(tst_prefix_uri("a or (>", CQL_MAX_URI_LEN + 1, " b)") != 0);
    /* no limit for search terms */
    YAZ_CHECK(tst_prefix_uri("", CQL_MAX_URI_LEN + 1, "") == 0);
}

/* Names that a prefix resolves are not copied for each clause. */
static void tst_prefix_name_len(void)
{
    CQL_parser cp = cql_parser_create();
    WRBUF w = wrbuf_alloc();
    WRBUF name = wrbuf_alloc();
    NMEM nmem = nmem_create();
    int i;

    for (i = 0; i < 1000; i++)
        wrbuf_putc(name, 'd');
    /* index, relation and relation modifier */
    wrbuf_puts(w, "p.");
    wrbuf_puts(w, wrbuf_cstr(name));
    wrbuf_puts(w, " p.");
    wrbuf_puts(w, wrbuf_cstr(name));
    wrbuf_puts(w, "/p.");
    wrbuf_puts(w, wrbuf_cstr(name));
    wrbuf_puts(w, " ");
    tst_balanced_terms(w, 200);
    YAZ_CHECK_EQ(cql_parser_string(cp, wrbuf_cstr(w)), 0);

    struct cql_node *cn = cql_parser_result(cp);
    YAZ_CHECK(cn);
    if (cn)
    {
        cql_apply_prefix(nmem, cn, "p", "u");
        YAZ_CHECK(nmem_total(nmem) < 10000);
        while (cn->which == CQL_NODE_BOOL)
            cn = cn->u.boolean.right;
        YAZ_CHECK(!strcmp(cn->u.st.index, wrbuf_cstr(name)));
        YAZ_CHECK(!strcmp(cn->u.st.index_uri, "u"));
        YAZ_CHECK(!strcmp(cn->u.st.relation, wrbuf_cstr(name)));
        YAZ_CHECK(!strcmp(cn->u.st.relation_uri, "u"));
        YAZ_CHECK(cn->u.st.modifiers &&
                  !strcmp(cn->u.st.modifiers->u.st.index, wrbuf_cstr(name)));
    }
    nmem_destroy(nmem);
    wrbuf_destroy(name);
    wrbuf_destroy(w);
    cql_parser_destroy(cp);
}

/* parses pre + len octets + post + balanced terms; returns parser result */
static int tst_shared(CQL_parser cp, const char *pre, size_t len,
                      const char *post, int terms)
{
    WRBUF w = wrbuf_alloc();
    int r;

    wrbuf_puts(w, pre);
    while (len--)
        wrbuf_putc(w, 'x');
    wrbuf_puts(w, post);
    tst_balanced_terms(w, terms);
    r = cql_parser_string(cp, wrbuf_cstr(w));
    wrbuf_destroy(w);
    return r;
}

static void tst_shared_bytes(void)
{
    CQL_parser cp = cql_parser_create();
    int max = CQL_MAX_SHARED_BYTES / 1024; /* terms that fit the limit */

    /* each term shares 1024 octets; a refused query must not affect the
       next one on the same parser */
    YAZ_CHECK(tst_shared(cp, "", 1023, " = ", max + 1) != 0);
    YAZ_CHECK(tst_shared(cp, "", 1023, " = ", max) == 0);
    YAZ_CHECK(tst_shared(cp, "t a.", 1021, " ", max + 1) != 0);
    YAZ_CHECK(tst_shared(cp, "t a.", 1021, " ", max) == 0);
    YAZ_CHECK(tst_shared(cp, ">", 1022, " t = ", max + 1) != 0);
    YAZ_CHECK(tst_shared(cp, ">", 1022, " t = ", max) == 0);
    YAZ_CHECK(tst_shared(cp, ">p=", 1020, " p.t = ", max + 1) != 0);
    YAZ_CHECK(tst_shared(cp, ">p=", 1020, " p.t = ", max) == 0);
    /* 2048 octets and half the terms, so CQL_MAX_MODIFIERS is not hit */
    YAZ_CHECK(tst_shared(cp, "t =/", 2046, " ", max / 2 + 1) != 0);
    YAZ_CHECK(tst_shared(cp, "t =/", 2046, " ", max / 2) == 0);
    YAZ_CHECK(tst_shared(cp, "t =/m=", 2045, " ", max / 2 + 1) != 0);
    YAZ_CHECK(tst_shared(cp, "t =/m=", 2045, " ", max / 2) == 0);
    /* a URI or an index does not count for terms after its scope */
    YAZ_CHECK(tst_shared(cp, "(>", 1022, " a) or t = ", max + 1) == 0);
    YAZ_CHECK(tst_shared(cp, "", 1023, " = a or t = ", max + 1) == 0);
    /* search terms are not limited; neither is a prefix name, which is
       not kept in the tree */
    YAZ_CHECK(tst_shared(cp, "", CQL_MAX_SHARED_BYTES + 1, " or ", 1) == 0);
    YAZ_CHECK(tst_shared(cp, ">", CQL_MAX_SHARED_BYTES + 1, "=u p.t = ",
                         max + 1) == 0);
    cql_parser_destroy(cp);
}

int main(int argc, char **argv)
{
    YAZ_CHECK_INIT(argc, argv);
    YAZ_CHECK_LOG();
    tst();
    tst_limits();
    tst_depth();
    tst_prefix_limit();
    tst_reuse();
    tst_sortkeys();
    tst_xcql_buf();
    tst_index_bytes();
    tst_prefix_uri_len();
    tst_prefix_name_len();
    tst_shared_bytes();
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

