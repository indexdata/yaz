/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <yaz/test.h>
#include <string.h>
#include <yaz/log.h>
#include <yaz/marc_sax.h>

struct user_data
{
    WRBUF wrbuf;
};

static void handler(yaz_marc_t mt, void *cb)
{
    struct user_data *ctx = cb;
    yaz_marc_write_marcxml(mt, ctx->wrbuf);
}


static void tst1(void)
{
#if YAZ_HAVE_XML2
    char *marcxml = "<collection xmlns=\"http://www.loc.gov/MARC21/slim\">\n"
                    "<record>\n"
                    "  <leader>00062cgm a2200037Ia 4500</leader>\n"
                    "  <datafield tag=\"02&amp;\" ind1=\" \" ind2=\"á\">\n"
                    "    <subfield code=\"&#197;\">DVD CHI 791.43</subfield>\n"
                    "    <subfield code=\"&amp;\">Q&amp;A</subfield>\n"
                    "  </datafield>\n"
                    "</record>\n"
                    "</collection>\n";

    struct user_data user_data;
    user_data.wrbuf = wrbuf_alloc();
    yaz_marc_t mt = yaz_marc_create();
    yaz_marc_sax_t yt = yaz_marc_sax_new(mt, handler, &user_data);
    xmlSAXHandlerPtr sax_ptr = yaz_marc_sax_get_handler(yt);
    xmlParserCtxtPtr parser_ctxt =
        xmlCreatePushParserCtxt(sax_ptr, yt, marcxml, (int) strlen(marcxml), 0);

    YAZ_CHECK(parser_ctxt);
    if (parser_ctxt)
    {
        YAZ_CHECK_EQ(xmlParseChunk(parser_ctxt, 0, 0, 1), 0);
        xmlFreeParserCtxt(parser_ctxt);
    }

    const char *expect = "<record xmlns=\"http://www.loc.gov/MARC21/slim\">\n"
                     "  <leader>00062cgm a2200037Ia 4500</leader>\n"
                     "  <datafield tag=\"02&amp;\" ind1=\" \" ind2=\"á\">\n"
                     "    <subfield code=\"Å\">DVD CHI 791.43</subfield>\n"
                     "    <subfield code=\"&amp;\">Q&amp;A</subfield>\n"
                     "  </datafield>\n"
                     "</record>\n";

    YAZ_CHECK(strcmp(wrbuf_cstr(user_data.wrbuf), expect) == 0);
    yaz_marc_sax_destroy(yt);
    yaz_marc_destroy(mt);
    wrbuf_destroy(user_data.wrbuf);
#endif
}


#if YAZ_HAVE_XML2
struct leader_test_data
{
    int records;
    WRBUF output;
};

static void leader_handler(yaz_marc_t mt, void *vp)
{
    struct leader_test_data *data = vp;
    data->records++;
    YAZ_CHECK_EQ(yaz_marc_write_marcxml(mt, data->output), 0);
}

static void check_leaders(const char *xml, int records, const char *expected)
{
    struct leader_test_data data;
    yaz_marc_t mt = yaz_marc_create();
    size_t i;
    data.records = 0;
    data.output = wrbuf_alloc();
    yaz_marc_sax_t sax = yaz_marc_sax_new(mt, leader_handler, &data);
    xmlParserCtxtPtr parser =
        xmlCreatePushParserCtxt(yaz_marc_sax_get_handler(sax), sax, 0, 0, 0);
    YAZ_CHECK(parser != 0);
    if (parser)
    {
        /* Character callbacks may split the leader at any byte boundary. */
        for (i = 0; xml[i]; i++)
            YAZ_CHECK_EQ(xmlParseChunk(parser, xml + i, 1, 0), 0);
        YAZ_CHECK_EQ(xmlParseChunk(parser, 0, 0, 1), 0);
        YAZ_CHECK_EQ(data.records, records);
        if (!records)
            YAZ_CHECK_EQ(wrbuf_len(data.output), 0);
        if (expected)
            YAZ_CHECK(strstr(wrbuf_cstr(data.output), expected) != 0);
        xmlFreeParserCtxt(parser);
    }
    yaz_marc_sax_destroy(sax);
    yaz_marc_destroy(mt);
    wrbuf_destroy(data.output);
}

static void tst_leader_lengths(void)
{
    const char *leader = "00062cgm a2200037Ia 4500X";
    const char *fields = "<datafield tag=\"245\" ind1=\"1\" ind2=\"2\">"
        "<subfield code=\"a\">title</subfield></datafield>";
    WRBUF xml = wrbuf_alloc();
    for (int len = 0; len <= 25; len++)
    {
        wrbuf_rewind(xml);
        wrbuf_puts(xml, "<record><leader>");
        wrbuf_write(xml, leader, len);
        wrbuf_printf(xml, "</leader>%s</record>", fields);
        check_leaders(wrbuf_cstr(xml), len == 24 ? 1 : 0,
                      len == 24 ? "ind1=\"1\" ind2=\"2\"" : 0);
    }
    check_leaders("<record><leader/></record>", 0, 0);
    check_leaders("<record/>", 0, 0);
    wrbuf_rewind(xml);
    wrbuf_printf(xml, "<record>%s<leader>%.24s</leader></record>", fields, leader);
    check_leaders(wrbuf_cstr(xml), 0, 0);
    wrbuf_rewind(xml);
    wrbuf_printf(xml, "<record><leader>x</leader><leader>%.24s</leader>"
                 "%s</record>", leader, fields);
    check_leaders(wrbuf_cstr(xml), 0, 0);

    /* Reusing the character buffer must not leak a previous record's
     * content or indicator count into a short/missing leader. */
    wrbuf_rewind(xml);
    wrbuf_printf(xml, "<collection>"
                 "<record><leader>00062cgm a9200037Ia 4500</leader>%s</record>"
                 "<record><leader>x</leader>%s</record>"
                 "<record>%s</record>"
                 "<record><leader>%.24s</leader>%s</record>"
                 "</collection>", fields, fields, fields, leader, fields);
    check_leaders(wrbuf_cstr(xml), 2,
                  "<datafield tag=\"245\" ind1=\"1\" ind2=\"2\">");
    wrbuf_destroy(xml);
}

static void tst_nested_controlfield(void)
{
    /* The tag of a controlfield is used for that element only. Enclosing
     * controlfield elements must not add further copies of it. */
    const char *xml = "<record><leader>00062cgm a2200037Ia 4500</leader>"
        "<controlfield tag=\"001\"><controlfield><controlfield tag=\"003\">"
        "x</controlfield></controlfield></controlfield>"
        "<controlfield tag=\"005\">y</controlfield></record>";
    const char *tag = "<controlfield tag=\"003\">";
    const char *cp;
    struct leader_test_data data;
    yaz_marc_t mt = yaz_marc_create();
    yaz_marc_sax_t sax;
    xmlParserCtxtPtr parser;
    data.records = 0;
    data.output = wrbuf_alloc();
    sax = yaz_marc_sax_new(mt, leader_handler, &data);
    parser = xmlCreatePushParserCtxt(yaz_marc_sax_get_handler(sax), sax,
                                     xml, (int) strlen(xml), 0);
    YAZ_CHECK(parser != 0);
    if (parser)
    {
        YAZ_CHECK_EQ(xmlParseChunk(parser, 0, 0, 1), 0);
        xmlFreeParserCtxt(parser);
    }
    YAZ_CHECK_EQ(data.records, 1);
    cp = strstr(wrbuf_cstr(data.output), tag);
    YAZ_CHECK(cp != 0);
    if (cp)
    {
        YAZ_CHECK(strncmp(cp + strlen(tag), "x</controlfield>", 16) == 0);
        YAZ_CHECK(strstr(cp + 1, tag) == 0);
    }
    YAZ_CHECK(strstr(wrbuf_cstr(data.output),
                     "<controlfield tag=\"005\">y</controlfield>") != 0);
    yaz_marc_sax_destroy(sax);
    yaz_marc_destroy(mt);
    wrbuf_destroy(data.output);
}

static void tst_nested_records(void)
{
    const char *leader = "00062cgm a2200037Ia 4500";
    const char *fields = "<datafield tag=\"245\" ind1=\"1\" ind2=\"2\">"
        "<subfield code=\"a\">title</subfield></datafield>";
    const char *expected = "<datafield tag=\"245\" ind1=\"1\" ind2=\"2\">";
    WRBUF xml = wrbuf_alloc();

    /* A record is delivered by its own end tag only, not once more for
     * every enclosing record element. */
    wrbuf_printf(xml, "<record><record><record><leader>%s</leader>%s"
                 "</record></record></record>", leader, fields);
    check_leaders(wrbuf_cstr(xml), 1, expected);

    /* What follows a delivered record inside an enclosing record does not
     * deliver the fields of the inner record again. */
    wrbuf_rewind(xml);
    wrbuf_printf(xml, "<record><record><record><leader>%s</leader>%s</record>"
                 "<leader>%s</leader></record>"
                 "<leader>%s</leader>%s</record>",
                 leader, fields, leader, leader, fields);
    check_leaders(wrbuf_cstr(xml), 1, expected);

    /* Records wrapped in another element named record, as in SRU. */
    wrbuf_rewind(xml);
    wrbuf_printf(xml, "<records>"
                 "<record><recordData><record><leader>%s</leader>%s</record>"
                 "</recordData></record>"
                 "<record><recordData><record><leader>%s</leader>%s</record>"
                 "</recordData></record>"
                 "</records>", leader, fields, leader, fields);
    check_leaders(wrbuf_cstr(xml), 2, expected);
    wrbuf_destroy(xml);
}

static void tst_default_attributes(void)
{
    const char *head = "<!DOCTYPE record ["
        "<!ATTLIST controlfield tag CDATA \"009\">"
        "<!ATTLIST datafield tag CDATA \"999\" ind1 CDATA \"8\""
        " ind2 CDATA #FIXED \"9\">"
        "<!ATTLIST subfield code CDATA \"z\">"
        "]><record><leader>00062cgm a2200037Ia 4500</leader>";
    WRBUF xml = wrbuf_alloc();

    /* A value that comes from the DTD alone counts as not given. */
    wrbuf_printf(xml, "%s<controlfield>x</controlfield></record>", head);
    check_leaders(wrbuf_cstr(xml), 1, "<controlfield tag=\"\">x<");

    wrbuf_rewind(xml);
    wrbuf_printf(xml, "%s<datafield/></record>", head);
    check_leaders(wrbuf_cstr(xml), 1,
                  "<datafield tag=\"\" ind1=\" \" ind2=\" \">");

    wrbuf_rewind(xml);
    wrbuf_printf(xml, "%s<datafield><subfield>ab</subfield></datafield>"
                 "</record>", head);
    check_leaders(wrbuf_cstr(xml), 1, "<subfield code=\"a\">b<");

    /* What the element itself carries is kept, next to a dropped default. */
    wrbuf_rewind(xml);
    wrbuf_printf(xml, "%s<datafield tag=\"245\" ind2=\"2\"/></record>", head);
    check_leaders(wrbuf_cstr(xml), 1,
                  "<datafield tag=\"245\" ind1=\" \" ind2=\"2\">");
    wrbuf_destroy(xml);
}

static int read_cstr(void *vp, char *buf, int len)
{
    const char **cp = vp;
    int i;
    for (i = 0; i < len && (*cp)[i]; i++)
        buf[i] = (*cp)[i];
    *cp += i;
    return i;
}

static void parse_cstr(yaz_marc_sax_t sax, const char *xml, int push)
{
    xmlSAXHandlerPtr h = yaz_marc_sax_get_handler(sax);
    xmlParserCtxtPtr parser = push ?
        xmlCreatePushParserCtxt(h, sax, xml, (int) strlen(xml), 0) :
        xmlCreateIOParserCtxt(h, sax, read_cstr, 0, &xml,
                              XML_CHAR_ENCODING_NONE);
    YAZ_CHECK(parser != 0);
    if (parser)
    {
        if (push)
            xmlParseChunk(parser, 0, 0, 1);
        else
            xmlParseDocument(parser);
        xmlFreeParserCtxt(parser);
    }
}

static void tst_outside_record(int push)
{
    const char *truncated = "<record><leader>00062cgm a2200037Ia 4500</leader>";
    const char *outside = "<x><leader>00062cgm a2200037Ia 4500</leader>"
        "<controlfield tag=\"001\">id</controlfield>"
        "<datafield tag=\"245\" ind1=\"1\" ind2=\"2\">"
        "<subfield code=\"a\">title</subfield></datafield></x>";
    struct leader_test_data data;
    data.records = 0;
    data.output = wrbuf_alloc();
    yaz_marc_t mt = yaz_marc_create();
    NMEM nmem = yaz_marc_get_nmem(mt);
    yaz_marc_sax_t sax = yaz_marc_sax_new(mt, leader_handler, &data);

    /* A leader and fields with no record around them leave the handle
     * as it was. */
    size_t total = nmem_total(nmem);
    parse_cstr(sax, outside, push);
    YAZ_CHECK(nmem_total(nmem) == total);

    /* A record cut off by the end of its document takes nothing from
     * the document that follows. */
    parse_cstr(sax, truncated, push);
    total = nmem_total(nmem);
    parse_cstr(sax, outside, push);
    YAZ_CHECK(nmem_total(nmem) == total);

    /* The same holds when Libxml2 gives up on the following document in
     * its XML declaration: a record end must not deliver the old record. */
    parse_cstr(sax, truncated, push);
    parse_cstr(sax, "<?xml encoding=\"UTF-8\"?><x>text</x>", push);
    yaz_marc_sax_get_handler(sax)->endElementNs(sax, BAD_CAST "record", 0, 0);
    YAZ_CHECK_EQ(data.records, 0);

    parse_cstr(sax, "<record><leader>00062cgm a2200037Ia 4500</leader>"
               "</record>", push);
    YAZ_CHECK_EQ(data.records, 1);
    yaz_marc_sax_destroy(sax);
    yaz_marc_destroy(mt);
    wrbuf_destroy(data.output);
}
#endif


int main(int argc, char **argv)
{
    YAZ_CHECK_INIT(argc, argv);
    tst1();
#if YAZ_HAVE_XML2
    tst_leader_lengths();
    tst_nested_controlfield();
    tst_nested_records();
    tst_default_attributes();
    tst_outside_record(1);
    tst_outside_record(0);
#endif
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
