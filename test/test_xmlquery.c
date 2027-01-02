/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include <yaz/wrbuf.h>
#include <yaz/querytowrbuf.h>
#include <yaz/xmlquery.h>
#include <yaz/pquery.h>
#include <yaz/test.h>

#if YAZ_HAVE_XML2
#include <libxml/parser.h>
#include <libxml/tree.h>
#endif

enum pqf2xml_status {
    PQF_FAILED,
    QUERY2XML_FAILED,
    XML_NO_MATCH,
    XML_MATCH,
    XML_NO_ERROR
};

enum pqf2xml_status pqf2xml_text(const char *pqf, const char *expect_xml,
                                 const char *expect_pqf)
{
    YAZ_PQF_Parser parser = yaz_pqf_create();
    ODR odr = odr_createmem(ODR_ENCODE);
    enum pqf2xml_status status = XML_NO_ERROR;

    YAZ_CHECK(parser);

    YAZ_CHECK(odr);

    Z_RPNQuery *rpn = yaz_pqf_parse(parser, odr, pqf);

    yaz_pqf_destroy(parser);

    if (!rpn)
        status = PQF_FAILED;
    else
    {
#if YAZ_HAVE_XML2
        xmlDocPtr doc = 0;

        yaz_rpnquery2xml(rpn, &doc);

        if (!doc)
            status = QUERY2XML_FAILED;
        else
        {
            char *buf_out;
            int len_out;

            xmlDocDumpMemory(doc, (xmlChar **) &buf_out, &len_out);

            if (len_out == (int) strlen(expect_xml)
                && memcmp(buf_out, expect_xml, len_out) == 0)
            {
                Z_Query *query2 = 0;
                int error_code = 0;
                const char *addinfo = 0;
                const xmlNode *root_element = xmlDocGetRootElement(doc);
                ODR odr2 = odr_createmem(ODR_ENCODE);

                yaz_xml2query(root_element, &query2, odr2,
                              &error_code, &addinfo);
                if (error_code || !query2)
                    status = XML_NO_MATCH;
                else
                {
                    WRBUF w = wrbuf_alloc();
                    yaz_query_to_wrbuf(w, query2);
                    if (!expect_pqf || strcmp(expect_pqf, wrbuf_cstr(w)) == 0)
                        status = XML_MATCH;
                    else
                    {
                        status = XML_NO_MATCH;
                        printf("Result: %s\n", wrbuf_cstr(w));
                    }
                    wrbuf_destroy(w);
                }
                odr_destroy(odr2);
            }
            else
            {
                printf("%.*s\n", len_out, buf_out);
                status = XML_NO_MATCH;
            }
            xmlFreeDoc(doc);
            xmlFree(buf_out);
        }
#else
        status = QUERY2XML_FAILED;
#endif
    }
    odr_destroy(odr);
    return status;
}

static void tst(void)
{
    YAZ_CHECK_EQ(pqf2xml_text("@attr 1=4 bad query", "", 0), PQF_FAILED);
#if YAZ_HAVE_XML2
    YAZ_CHECK_EQ(pqf2xml_text(
                     "@attr 1=4 computer",
                     "<?xml version=\"1.0\"?>\n"
                     "<query><rpn set=\"Bib-1\">"
                     "<apt><attr type=\"1\" value=\"4\"/>"
                     "<term type=\"general\">computer</term></apt>"
                     "</rpn></query>\n",
                     "RPN @attrset Bib-1 @attr 1=4 computer"
                     ), XML_MATCH);

    YAZ_CHECK_EQ(pqf2xml_text(
                     "@attr 2=1 @attr 1=title computer",
                     "<?xml version=\"1.0\"?>\n"
                     "<query><rpn set=\"Bib-1\">"
                     "<apt><attr type=\"1\" value=\"title\"/>"
                     "<attr type=\"2\" value=\"1\"/>"
                     "<term type=\"general\">computer</term></apt>"
                     "</rpn></query>\n",
                     "RPN @attrset Bib-1 @attr 1=title @attr 2=1 computer"
                     ), XML_MATCH);

    YAZ_CHECK_EQ(pqf2xml_text(
                     "@attr 2=1 @attr exp1 1=1 computer",
                     "<?xml version=\"1.0\"?>\n"
                     "<query><rpn set=\"Bib-1\">"
                     "<apt><attr set=\"Exp-1\" type=\"1\" value=\"1\"/>"
                     "<attr type=\"2\" value=\"1\"/>"
                     "<term type=\"general\">computer</term></apt>"
                     "</rpn></query>\n",
                     "RPN @attrset Bib-1 @attr Exp-1 1=1 @attr 2=1 computer"
                     ), XML_MATCH);

    YAZ_CHECK_EQ(pqf2xml_text(
                     "@and a b",
                     "<?xml version=\"1.0\"?>\n"
                     "<query><rpn set=\"Bib-1\">"
                     "<operator type=\"and\">"
                     "<apt><term type=\"general\">a</term></apt>"
                     "<apt><term type=\"general\">b</term></apt>"
                     "</operator></rpn></query>\n",
                     "RPN @attrset Bib-1 @and a b"
                     ), XML_MATCH);

    YAZ_CHECK_EQ(pqf2xml_text(
                     "@or @and a b c",
                     "<?xml version=\"1.0\"?>\n"
                     "<query><rpn set=\"Bib-1\">"
                     "<operator type=\"or\">"
                     "<operator type=\"and\">"
                     "<apt><term type=\"general\">a</term></apt>"
                     "<apt><term type=\"general\">b</term></apt></operator>"
                     "<apt><term type=\"general\">c</term></apt>"
                     "</operator></rpn></query>\n",
                     "RPN @attrset Bib-1 @or @and a b c"
                     ), XML_MATCH);

    YAZ_CHECK_EQ(pqf2xml_text(
                     "@set abe",
                     "<?xml version=\"1.0\"?>\n"
                     "<query><rpn set=\"Bib-1\">"
                     "<rset>abe</rset></rpn></query>\n",
                     "RPN @attrset Bib-1 @set abe"
                     ), XML_MATCH);

    YAZ_CHECK_EQ(pqf2xml_text(
                     /* exclusion, distance, ordered, relationtype,
                        knownunit, proxunit */
                     "@prox 0 3 1 2 k 2           a b",
                     "<?xml version=\"1.0\"?>\n"
                     "<query><rpn set=\"Bib-1\">"
                     "<operator type=\"prox\" exclusion=\"false\" "
                     "distance=\"3\" "
                     "ordered=\"true\" "
                     "relationType=\"2\" "
                     "knownProximityUnit=\"2\">"
                     "<apt><term type=\"general\">a</term></apt>"
                     "<apt><term type=\"general\">b</term></apt>"
                     "</operator></rpn></query>\n",
                     "RPN @attrset Bib-1 @prox 0 3 1 2 k 2 a b"
                     ), XML_MATCH);

    YAZ_CHECK_EQ(pqf2xml_text(
                     "@term numeric 32",
                     "<?xml version=\"1.0\"?>\n"
                     "<query><rpn set=\"Bib-1\">"
                     "<apt>"
                     "<term type=\"numeric\">32</term></apt>"
                     "</rpn></query>\n",
                     "RPN @attrset Bib-1 @term numeric 32"
                     ), XML_MATCH);

    /* integers are 64-bit and must survive the round trip */
    YAZ_CHECK_EQ(pqf2xml_text(
                     "@attr 4294967297=4294976297 @term numeric 4294967328",
                     "<?xml version=\"1.0\"?>\n"
                     "<query><rpn set=\"Bib-1\">"
                     "<apt><attr type=\"4294967297\" value=\"4294976297\"/>"
                     "<term type=\"numeric\">4294967328</term></apt>"
                     "</rpn></query>\n",
                     "RPN @attrset Bib-1 @attr 4294967297=4294976297 "
                     "@term numeric 4294967328"
                     ), XML_MATCH);

    YAZ_CHECK_EQ(pqf2xml_text(
                     "@term string computer",
                     "<?xml version=\"1.0\"?>\n"
                     "<query><rpn set=\"Bib-1\">"
                     "<apt>"
                     "<term type=\"string\">computer</term></apt>"
                     "</rpn></query>\n",
                     "RPN @attrset Bib-1 @term string computer"
                     ), XML_MATCH);

    YAZ_CHECK_EQ(pqf2xml_text(
                     "@term null void",
                     "<?xml version=\"1.0\"?>\n"
                     "<query><rpn set=\"Bib-1\">"
                     "<apt>"
                     "<term type=\"null\"/></apt>"
                     "</rpn></query>\n",
                     "RPN @attrset Bib-1 @term null x"
                     ), XML_MATCH);

    YAZ_CHECK_EQ(pqf2xml_text(
                     "@attrset gils @attr 4=2 x",
                     "<?xml version=\"1.0\"?>\n"
                     "<query><rpn set=\"GILS\">"
                     "<apt>"
                     "<attr type=\"4\" value=\"2\"/>"
                     "<term type=\"general\">x</term></apt>"
                     "</rpn></query>\n",
                     "RPN @attrset GILS @attr 4=2 x"
                     ), XML_MATCH);

    YAZ_CHECK_EQ(pqf2xml_text(
                     "@attrset Bib-1 @attr 0=1016 \" AILSA\"",
                     "<?xml version=\"1.0\"?>\n"
                     "<query><rpn set=\"Bib-1\">"
                     "<apt><attr type=\"0\" value=\"1016\"/>"
                     "<term type=\"general\"> AILSA</term></apt>"
                     "</rpn></query>\n", 0
                     ), XML_MATCH);

    YAZ_CHECK_EQ(pqf2xml_text(
                     "@set a&b;",
                     "<?xml version=\"1.0\"?>\n"
                     "<query><rpn set=\"Bib-1\">"
                     "<rset>a&amp;b;</rset>"
                     "</rpn></query>\n",
                     "RPN @attrset Bib-1 @set a&b;"
                     ), XML_MATCH);

    /* UTF-8 of 2, 3 and 4 bytes is kept as it is */
    YAZ_CHECK_EQ(pqf2xml_text(
                     "@attr 1=\xc3\xa5r \xe2\x82\xac\xf0\x9f\x93\x96",
                     "<?xml version=\"1.0\"?>\n"
                     "<query><rpn set=\"Bib-1\">"
                     "<apt><attr type=\"1\" value=\"&#xE5;r\"/>"
                     "<term type=\"general\">&#x20AC;&#x1F4D6;</term></apt>"
                     "</rpn></query>\n",
                     "RPN @attrset Bib-1 @attr 1=\xc3\xa5r "
                     "\xe2\x82\xac\xf0\x9f\x93\x96"
                     ), XML_MATCH);

    /* ISO-8859-1, an overlong < and a MARC-8 escape sequence: such
       octets are escaped in the tree and come back when it is read */
    YAZ_CHECK_EQ(pqf2xml_text(
                     "@attr 1=\xe5r \xc0\xbcx\x1b(S",
                     "<?xml version=\"1.0\"?>\n"
                     "<query><rpn set=\"Bib-1\">"
                     "<apt><attr type=\"1\" value=\"&#xFDDE;&#xFDE5;r\"/>"
                     "<term type=\"general\">&#xFDDC;&#xFDE0;&#xFDDB;&#xFDEC;"
                     "x&#xFDD1;&#xFDEB;(S</term></apt>"
                     "</rpn></query>\n",
                     "RPN @attrset Bib-1 @attr 1=\xe5r \xc0\xbcx\x1b(S"
                     ), XML_MATCH);

    /* U+FFFF, which is no XML character, and a literal U+FDDC U+FDE0,
       which must not be read back as the octet C0 */
    YAZ_CHECK_EQ(pqf2xml_text(
                     "@or @term string \xef\xbf\xbf "
                     "@set \xef\xb7\x9c\xef\xb7\xa0",
                     "<?xml version=\"1.0\"?>\n"
                     "<query><rpn set=\"Bib-1\"><operator type=\"or\">"
                     "<apt><term type=\"string\">&#xFDDE;&#xFDEF;"
                     "&#xFDDB;&#xFDEF;&#xFDDB;&#xFDEF;</term></apt>"
                     "<rset>&#xFDDE;&#xFDEF;&#xFDDB;&#xFDE7;&#xFDD9;&#xFDEC;"
                     "&#xFDE0;</rset>"
                     "</operator></rpn></query>\n",
                     "RPN @attrset Bib-1 @or @term string \xef\xbf\xbf "
                     "@set \xef\xb7\x9c\xef\xb7\xa0"
                     ), XML_MATCH);

    /* a result set name is text: a reference in it stays as written */
    YAZ_CHECK_EQ(pqf2xml_text(
                     "@set x&#2;",
                     "<?xml version=\"1.0\"?>\n"
                     "<query><rpn set=\"Bib-1\">"
                     "<rset>x&amp;#2;</rset>"
                     "</rpn></query>\n",
                     "RPN @attrset Bib-1 @set x&#2;"
                     ), XML_MATCH);

#endif
}

#if YAZ_HAVE_XML2
/* returns error code from yaz_xml2query; -1 if XML could not be parsed */
static int xml2query_error(const char *xml)
{
    int error_code = 0;
    const char *addinfo = 0;
    Z_Query *query = 0;
    ODR odr = odr_createmem(ODR_ENCODE);
    xmlDocPtr doc = xmlParseMemory(xml, strlen(xml));

    if (!doc)
        error_code = -1;
    else
    {
        yaz_xml2query(xmlDocGetRootElement(doc), &query, odr,
                      &error_code, &addinfo);
        xmlFreeDoc(doc);
    }
    odr_destroy(odr);
    return error_code;
}
#endif

static void tst_diagnostic(void)
{
#if YAZ_HAVE_XML2
    YAZ_CHECK_EQ(xml2query_error("<query><rpn><rset>a</rset></rpn></query>"),
                 0);
    YAZ_CHECK_EQ(xml2query_error("<diagnostic code=\"114\" addinfo=\"x\"/>"),
                 114);
    YAZ_CHECK_EQ(xml2query_error(
                     "<query><rpn><operator type=\"and\">"
                     "<diagnostic code=\"114\"/><rset>b</rset>"
                     "</operator></rpn></query>"), 114);
    /* diagnostic is always an error, even if code is not a positive number */
    YAZ_CHECK_EQ(xml2query_error("<diagnostic code=\"0\"/>"), 1);
    YAZ_CHECK_EQ(xml2query_error("<diagnostic code=\"x\"/>"), 1);
    YAZ_CHECK_EQ(xml2query_error("<diagnostic code=\"-2\"/>"), 1);
    YAZ_CHECK_EQ(xml2query_error(
                     "<query><rpn><diagnostic code=\"0\"/></rpn></query>"), 1);
    YAZ_CHECK_EQ(xml2query_error(
                     "<query><rpn><operator type=\"and\">"
                     "<diagnostic code=\"0\"/><rset>b</rset>"
                     "</operator></rpn></query>"), 1);
    YAZ_CHECK_EQ(xml2query_error(
                     "<query><rpn><apt><diagnostic code=\"0\"/></apt>"
                     "</rpn></query>"), 1);
    /* must not reset an earlier error */
    YAZ_CHECK_EQ(xml2query_error(
                     "<query><rpn><operator type=\"bad\">"
                     "<rset>a</rset><diagnostic code=\"0\"/>"
                     "</operator></rpn></query>"), 1);
#endif
}

#if YAZ_HAVE_XML2
static int query2xml_ok(const Z_RPNQuery *rpn)
{
    xmlDocPtr doc = 0;

    yaz_rpnquery2xml(rpn, &doc);
    if (!doc)
        return 0;
    xmlFreeDoc(doc);
    return 1;
}
#endif

static void tst_size(void)
{
#if YAZ_HAVE_XML2
    int max_nodes = YAZ_QUERY2XML_MAX_SIZE / YAZ_QUERY2XML_NODE_SIZE;
    ODR odr = odr_createmem(ODR_ENCODE);
    Z_RPNQuery *rpn = p_query_rpn(odr,
                                  "@or @attr 1=x \"\" @attr 1=x \"\"");
    Z_Complex *zc = rpn->RPNStructure->u.complex;
    Z_ComplexAttribute *ca1 = zc->s1->u.simple->u.attributesPlusTerm->
        attributes->attributes[0]->value.complex;
    Z_ComplexAttribute *ca2 = zc->s2->u.simple->u.attributesPlusTerm->
        attributes->attributes[0]->value.complex;
    Z_StringOrNumeric *value = ca1->list[0];

    /* empty values on both terms: the two together make up the size */
    value->u.string = "";
    ca1->list = ca2->list = (Z_StringOrNumeric **)
        odr_malloc(odr, max_nodes * sizeof(*ca1->list));
    for (int i = 0; i < max_nodes; i++)
        ca1->list[i] = value;
    ca1->num_list = max_nodes / 2;
    ca2->num_list = max_nodes / 2 - 3; /* the operator and its operands */
    YAZ_CHECK(query2xml_ok(rpn));
    ca2->num_list++;
    YAZ_CHECK(!query2xml_ok(rpn));

    /* few values, all of them the same 1 MB string */
    value->u.string = (char *) odr_malloc(odr, 1048576 + 1);
    memset(value->u.string, 'x', 1048576);
    value->u.string[1048576] = '\0';
    ca1->num_list = ca2->num_list = 8;
    YAZ_CHECK(query2xml_ok(rpn));
    ca1->num_list = ca2->num_list = 32;
    YAZ_CHECK(!query2xml_ok(rpn));

    /* text of a term, both types, and of a result set name */
    size_t len = YAZ_QUERY2XML_MAX_SIZE - YAZ_QUERY2XML_NODE_SIZE;
    char *text = (char *) odr_malloc(odr, len + 2);
    memset(text, 'x', len + 1);
    text[len + 1] = '\0';
    rpn = p_query_rpn(odr, "a");
    Z_Operand *operand = rpn->RPNStructure->u.simple;
    Z_Term *term = operand->u.attributesPlusTerm->term;
    term->u.general->buf = text;
    term->u.general->len = len;
    YAZ_CHECK(query2xml_ok(rpn));
    term->u.general->len++;
    YAZ_CHECK(!query2xml_ok(rpn));

    term->which = Z_Term_characterString;
    term->u.characterString = text;
    YAZ_CHECK(!query2xml_ok(rpn));
    term->u.characterString++;
    YAZ_CHECK(query2xml_ok(rpn));

    operand->which = Z_Operand_resultSetId;
    operand->u.resultSetId = text;
    YAZ_CHECK(!query2xml_ok(rpn));
    operand->u.resultSetId++;
    YAZ_CHECK(query2xml_ok(rpn));

    odr_destroy(odr);
#endif
}

static void tst_octets1(const char *type, const char *text,
                        const char *expect, int expect_len)
{
#if YAZ_HAVE_XML2
    ODR odr = odr_createmem(ODR_ENCODE);
    WRBUF w = wrbuf_alloc();
    xmlDocPtr doc;
    Z_Query *query = 0;
    int error_code = 0;
    const char *addinfo = 0;

    wrbuf_printf(w, "<query><rpn><apt><term type=\"%s\">%s</term></apt></rpn>"
                 "</query>", type, text);
    doc = xmlParseMemory(wrbuf_buf(w), (int) wrbuf_len(w));
    YAZ_CHECK(doc);
    yaz_xml2query(xmlDocGetRootElement(doc), &query, odr,
                  &error_code, &addinfo);
    YAZ_CHECK_EQ(error_code, 0);
    if (query && error_code == 0)
    {
        Z_Term *term = query->u.type_1->RPNStructure->u.simple
            ->u.attributesPlusTerm->term;
        const char *buf = term->u.characterString;
        int len;

        if (term->which == Z_Term_general)
        {
            buf = (const char *) term->u.general->buf;
            len = term->u.general->len;
        }
        else
            len = (int) strlen(buf);
        YAZ_CHECK_EQ(len, expect_len);
        YAZ_CHECK(len == expect_len && !memcmp(buf, expect, len));
    }
    xmlFreeDoc(doc);
    wrbuf_destroy(w);
    odr_destroy(odr);
#endif
}

static void tst_octets(void)
{
    /* Octets are only made from what yaz_query2xml may give: not "A", which
       is U+FDD4 U+FDE1, as it would be hidden for those that look at the
       XML */
    tst_octets1("general", "&#xFDD4;&#xFDE1;&#xFDDE;&#xFDE9;&#xFDDE;",
                "\xef\xb7\x94\xef\xb7\xa1" "\xe9" "\xef\xb7\x9e", 10);
    /* NUL, but not if it would cut a string */
    tst_octets1("general", "A&#xFDD0;&#xFDE0;B", "A\0B", 3);
    tst_octets1("string", "A&#xFDD0;&#xFDE0;B\xef\xb7\x9e\xef\xb7\xa9",
                "A\xef\xb7\x90\xef\xb7\xa0" "B\xe9", 9);
}

/* A general term may have any octets */
static void tst_all_octets(void)
{
#if YAZ_HAVE_XML2
    ODR odr = odr_createmem(ODR_ENCODE);
    YAZ_PQF_Parser parser = yaz_pqf_create();
    Z_RPNQuery *rpn = yaz_pqf_parse(parser, odr, "x");
    Z_Term *term = rpn->RPNStructure->u.simple->u.attributesPlusTerm->term;
    Z_Query *query = 0;
    xmlDocPtr doc = 0;
    int i, error_code = 0;
    const char *addinfo = 0;
    char buf[258];

    for (i = 0; i < 256; i++)
        buf[i] = i;
    buf[256] = 'A';
    buf[257] = '\0';
    term->u.general = odr_create_Odr_oct2(odr, buf, sizeof(buf));
    yaz_rpnquery2xml(rpn, &doc);
    YAZ_CHECK(doc);
    yaz_xml2query(xmlDocGetRootElement(doc), &query, odr,
                  &error_code, &addinfo);
    YAZ_CHECK_EQ(error_code, 0);
    if (query && error_code == 0)
    {
        term = query->u.type_1->RPNStructure->u.simple
            ->u.attributesPlusTerm->term;
        YAZ_CHECK_EQ(term->u.general->len, (int) sizeof(buf));
        YAZ_CHECK(term->u.general->len == (int) sizeof(buf) &&
                  !memcmp(term->u.general->buf, buf, sizeof(buf)));
    }
    xmlFreeDoc(doc);
    yaz_pqf_destroy(parser);
    odr_destroy(odr);
#endif
}

int main (int argc, char **argv)
{
    YAZ_CHECK_INIT(argc, argv);
    tst();
    tst_diagnostic();
    tst_size();
    tst_octets();
    tst_all_octets();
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

