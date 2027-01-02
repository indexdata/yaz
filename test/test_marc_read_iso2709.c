/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <stdio.h>
#include <string.h>
#include <yaz/test.h>
#include <yaz/marcdisp.h>
#include <yaz/json.h>
#include <yaz/log.h>
#include <yaz/wrbuf.h>
#include <yaz/xmalloc.h>
#if YAZ_HAVE_XML2
#include <libxml/parser.h>
#endif

static void put_number(char *p, int width, int value)
{
    char tmp[16];
    sprintf(tmp, "%0*d", width, value);
    memcpy(p, tmp, width);
}

/* Allocate exactly the advertised size: no NUL or spare trailing bytes. */
static char *record(const char *tag, const char *body, int body_len, int *len)
{
    *len = 38 + body_len;
    char *buf = xmalloc(*len);
    memcpy(buf, "00000nam a2200037   4500", 24);
    put_number(buf, 5, *len);
    memcpy(buf + 24, tag, 3);
    put_number(buf + 27, 4, body_len);
    memcpy(buf + 31, "00000", 5);
    buf[36] = ISO2709_FS;
    memcpy(buf + 37, body, body_len);
    buf[*len - 1] = ISO2709_RS;
    return buf;
}

static void check_record(yaz_marc_t mt, const char *buf, int len, int ok)
{
    const char *result;
    size_t result_len;
    int expected = ok ? len : -1;
    YAZ_CHECK_EQ(yaz_marc_read_iso2709(mt, buf, len), expected);
    YAZ_CHECK_EQ(yaz_marc_decode_buf(mt, buf, len, &result, &result_len),
                 expected);
}

static void tst_bounds(void)
{
    yaz_marc_t mt = yaz_marc_create();
    const char valid[] = "  \037aX\036";
    int len, i, mode;
    yaz_marc_xml(mt, YAZ_MARC_LINE);
    for (i = 0; i < 24; i++)
    {
        char *short_buf = xmalloc(i ? i : 1);
        memset(short_buf, '0', i);
        check_record(mt, short_buf, i, 0);
        xfree(short_buf);
    }
    check_record(mt, 0, 0, 0);
    YAZ_CHECK_EQ(yaz_marc_read_iso2709(mt, 0, -1), -1);
    YAZ_CHECK_EQ(yaz_marc_read_iso2709(mt, "", -2), -1);

    char *buf = record("245", valid, sizeof(valid) - 1, &len);
    check_record(mt, buf, len, 1);
    YAZ_CHECK_EQ(yaz_marc_read_iso2709(mt, buf, -1), len);
    for (i = 24; i < len; i++)
        check_record(mt, buf, i, 0);
    put_number(buf + 27, 4, 9999);
    check_record(mt, buf, len, 0);
    put_number(buf + 27, 4, sizeof(valid) - 1);
    put_number(buf + 31, 5, 99999);
    check_record(mt, buf, len, 0);
    put_number(buf + 31, 5, 0);
    put_number(buf + 12, 5, len);
    check_record(mt, buf, len, 0);
    put_number(buf + 12, 5, 0);
    check_record(mt, buf, len, 0);
    xfree(buf);

    /* Exercise both raw UTF-8 and iconv character-width probing. */
    for (mode = 0; mode < 2; mode++)
    {
        yaz_iconv_t cd = mode ? yaz_iconv_open("UTF-8", "UTF-8") : 0;
        if (mode)
            YAZ_CHECK(cd != 0);
        yaz_marc_iconv(mt, cd);
        buf = record("001", "\036", 1, &len);
        check_record(mt, buf, len, 1); /* short control field, no indicators */
        xfree(buf);
        buf = record("245", "\036", 1, &len);
        check_record(mt, buf, len, 0);
        xfree(buf);
        buf = record("245", "a\036", 2, &len);
        check_record(mt, buf, len, 0);
        xfree(buf);
        buf = record("245", "\303\036", 2, &len);
        check_record(mt, buf, len, 0);
        xfree(buf);
        buf = record("245", "\303\251 \037aX\036", 7, &len);
        check_record(mt, buf, len, 1); /* two indicators, three UTF-8 bytes */
        buf[10] = '9';
        check_record(mt, buf, len, 0);
        xfree(buf);
        buf = record("001", "  \037aX\036", 6, &len);
        check_record(mt, buf, len, 1); /* Danmarc control-tag data field */
        xfree(buf);
        buf = record("001", "X  \037aX\036", 7, &len);
        check_record(mt, buf, len, 1); /* Danmarc extra leading byte */
        xfree(buf);
        yaz_marc_iconv(mt, 0);
        if (cd)
            yaz_iconv_close(cd);
    }
    yaz_marc_destroy(mt);
}

/* Writers must not go beyond the end of a subfield or the indicators. */
static void tst_write_bounds(void)
{
    static const int modes[] = { YAZ_MARC_LINE, YAZ_MARC_MARCXML,
        YAZ_MARC_TURBOMARC, YAZ_MARC_XCHANGE, YAZ_MARC_JSON };
    yaz_marc_t mt = yaz_marc_create();
    yaz_iconv_t cd = yaz_iconv_open("UTF-8", "MARC-8");
    WRBUF wr = wrbuf_alloc();
    const char *result;
    size_t result_len;
    char *buf;
    int len;
    size_t i;

    YAZ_CHECK(cd != 0);
    for (i = 0; i < sizeof(modes) / sizeof(*modes); i++)
    {
        yaz_marc_xml(mt, modes[i]);
        /* Something for a short subfield to run into, if not stopped. */
        buf = record("245", "  \037aXXXXXXXXXXXXXXXXXXXXXXX\036", 28, &len);
        YAZ_CHECK_EQ(yaz_marc_decode_buf(mt, buf, len, &result, &result_len),
                     len);
        YAZ_CHECK(strstr(result, "XXXXXXXX") != 0);
        xfree(buf);
        /* Identifier length 9, but the subfield is one byte. */
        buf = record("245", "  \037a\036", 5, &len);
        buf[11] = '9';
        YAZ_CHECK_EQ(yaz_marc_decode_buf(mt, buf, len, &result, &result_len),
                     len);
        YAZ_CHECK(strchr(result, 'X') == 0);
        if (modes[i] == YAZ_MARC_LINE)
            YAZ_CHECK(!strcmp(result, "00043nam a2900037   4500\n"
                              "245    $a \n\n"));
        xfree(buf);
    }

    /* Seven indicators, then two where the last one is an incomplete MARC-8
       character. The conversion is set after reading, as record_conv does. */
    buf = record("245", "XXXXXXX\037aY\036", 11, &len);
    buf[10] = '7';
    YAZ_CHECK_EQ(yaz_marc_read_iso2709(mt, buf, len), len);
    xfree(buf);
    buf = record("245", "1\342\036", 3, &len);
    YAZ_CHECK_EQ(yaz_marc_read_iso2709(mt, buf, len), len);
    yaz_marc_iconv(mt, cd);
    YAZ_CHECK_EQ(yaz_marc_write_marcxml(mt, wr), 0);
    YAZ_CHECK(strstr(wrbuf_cstr(wr), " ind2=") != 0);
    YAZ_CHECK(strstr(wrbuf_cstr(wr), " ind3=") == 0);
    xfree(buf);

    yaz_marc_iconv(mt, 0);
    yaz_iconv_close(cd);
    wrbuf_destroy(wr);
    yaz_marc_destroy(mt);
}

/* Two identical fields; each directory entry names the field it refers to. */
static char *record_dir(const int *fields, int entries, int *len)
{
    const char body[] = "  \037aX\036";
    int body_len = sizeof(body) - 1;
    int base = 24 + 12 * entries + 1;
    char *buf;
    int i;
    *len = base + 2 * body_len + 1;
    buf = xmalloc(*len);
    memcpy(buf, "00000nam a2200000   4500", 24);
    put_number(buf, 5, *len);
    put_number(buf + 12, 5, base);
    for (i = 0; i < entries; i++)
    {
        char *p = buf + 24 + 12 * i;
        memcpy(p, "245", 3);
        put_number(p + 3, 4, body_len);
        put_number(p + 7, 5, fields[i] * body_len);
    }
    buf[base - 1] = ISO2709_FS;
    memcpy(buf + base, body, body_len);
    memcpy(buf + base + body_len, body, body_len);
    buf[*len - 1] = ISO2709_RS;
    return buf;
}

static void tst_overlap(void)
{
    yaz_marc_t mt = yaz_marc_create();
    int fields[100];
    char *buf;
    int len, i;
    yaz_marc_xml(mt, YAZ_MARC_LINE);

    fields[0] = 0;
    fields[1] = 1;
    buf = record_dir(fields, 2, &len);
    check_record(mt, buf, len, 1);
    xfree(buf);
    fields[0] = 1;
    fields[1] = 0;
    buf = record_dir(fields, 2, &len);
    check_record(mt, buf, len, 1); /* directory order differs from data */
    xfree(buf);
    fields[2] = 0;
    buf = record_dir(fields, 3, &len);
    check_record(mt, buf, len, 0); /* more field data than the record has */
    xfree(buf);
    for (i = 0; i < 100; i++)
        fields[i] = 0;
    buf = record_dir(fields, 100, &len);
    check_record(mt, buf, len, 0);
    xfree(buf);
    yaz_marc_destroy(mt);
}

/* Comments quote record data and must not be able to end the XML comment. */
static void tst_xml_comment(void)
{
    static const int formats[] = {
        YAZ_MARC_MARCXML, YAZ_MARC_TURBOMARC, YAZ_MARC_XCHANGE
    };
    yaz_marc_t mt = yaz_marc_create();
    WRBUF wr = wrbuf_alloc();
    const char valid[] = "  \037aX\036";
    char comment[] = "trailing-";
    char *buf;
    int len, i, libxml2;

    buf = record("245", valid, sizeof(valid) - 1, &len);
    memcpy(buf + 24, "--><x/><!---", 12); /* bad directory entry */
#if YAZ_HAVE_XML2
    for (libxml2 = 0; libxml2 < 2; libxml2++)
#else
    for (libxml2 = 0; libxml2 < 1; libxml2++)
#endif
    {
        yaz_marc_write_using_libxml2(mt, libxml2);
        for (i = 0; i < 3; i++)
        {
            yaz_marc_xml(mt, formats[i]);
            YAZ_CHECK_EQ(yaz_marc_read_iso2709(mt, buf, len), len);
            yaz_marc_add_comment(mt, comment);
            wrbuf_rewind(wr);
            YAZ_CHECK_EQ(yaz_marc_write_mode(mt, wr), 0);
            YAZ_CHECK(strstr(wrbuf_cstr(wr), "(- -><x/><!- - -)"));
            YAZ_CHECK(strstr(wrbuf_cstr(wr), "trailing- "));
            YAZ_CHECK(!strstr(wrbuf_cstr(wr), "--><x/>"));
            YAZ_CHECK(!strstr(wrbuf_cstr(wr), "--->"));
        }
    }
    xfree(buf);
    wrbuf_destroy(wr);
    yaz_marc_destroy(mt);
}

/* The ISO2709 writer writes no field or record terminators but its own. */
static void tst_write_terminators(void)
{
    yaz_marc_t mt = yaz_marc_create();
    yaz_iconv_t cd = yaz_iconv_open("UTF-8", "MARC-8");
    /* MARC-8 0x9D and 0x9E are 0x1D and 0x1E when ASCII is the G1 set */
    const char marc8[] = "  \037ak\033)B\235\236b\235\036";
    const char expect1[] = "00048nam a2200037   4500" "245001000000\036"
        "  \037ak  b \036\035";
    const char *json = "{\"leader\":\"00000nam a2200000 a 4500\",\"fields\":"
        "[{\"2\\u001e\\u001d\":{\"ind1\":\"\\u001d\",\"ind2\":\"0\","
        "\"subfields\":[{\"a\":\"x\\u001dy\"}]}}]}";
    const char expect2[] = "00046nam a2200037 a 4500" "2  000800000\036"
        " 0\037ax y\036\035";
    struct json_node *n = json_parse(json, 0);
    WRBUF w = wrbuf_alloc();
    const char *result;
    size_t result_len;
    char *buf;
    int len;

    yaz_marc_xml(mt, YAZ_MARC_ISO2709);

    YAZ_CHECK(cd != 0);
    yaz_marc_iconv(mt, cd);
    buf = record("245", marc8, sizeof(marc8) - 1, &len);
    YAZ_CHECK_EQ(yaz_marc_decode_buf(mt, buf, len, &result, &result_len), len);
    YAZ_CHECK_EQ(result_len, sizeof(expect1) - 1);
    YAZ_CHECK(result_len == sizeof(expect1) - 1 &&
              !memcmp(result, expect1, result_len));
    xfree(buf);
    yaz_marc_iconv(mt, 0);
    if (cd)
        yaz_iconv_close(cd);

    YAZ_CHECK(n != 0);
    yaz_marc_reset(mt);
    YAZ_CHECK_EQ(yaz_marc_read_json_node(mt, n), 0);
    YAZ_CHECK_EQ(yaz_marc_write_mode(mt, w), 0);
    YAZ_CHECK_EQ(wrbuf_len(w), sizeof(expect2) - 1);
    YAZ_CHECK(wrbuf_len(w) == sizeof(expect2) - 1 &&
              !memcmp(wrbuf_buf(w), expect2, wrbuf_len(w)));
    json_remove_node(n);
    wrbuf_destroy(w);
    yaz_marc_destroy(mt);
}

/* Leader and directory must describe the converted data as written. */
static void tst_write(void)
{
    /* subfield data that the UTF-8 decoder may take for a byte order mark */
    const char body[] = "  \037\357\274\277X\037\357\273\277X\036";
    yaz_marc_t mt = yaz_marc_create();
    yaz_iconv_t cd = yaz_iconv_open("UTF-8", "UTF-8");
    WRBUF wr = wrbuf_alloc();
    int len;
    char *buf = record("245", body, sizeof(body) - 1, &len);

    YAZ_CHECK(cd != 0);
    yaz_marc_iconv(mt, cd);
    YAZ_CHECK_EQ(yaz_marc_read_iso2709(mt, buf, len), len);
    YAZ_CHECK_EQ(yaz_marc_write_iso2709(mt, wr), 0);
    YAZ_CHECK(wrbuf_len(wr) > 24);
    YAZ_CHECK_EQ(atoi_n(wrbuf_buf(wr), 5), (int) wrbuf_len(wr));
    YAZ_CHECK_EQ(yaz_marc_read_iso2709(mt, wrbuf_buf(wr), (int) wrbuf_len(wr)),
                 (int) wrbuf_len(wr));
    xfree(buf);
    wrbuf_destroy(wr);
    yaz_marc_destroy(mt);
    yaz_iconv_close(cd);
}

/* The Libxml2 tree writers store XML characters in UTF-8 and nothing
   else, whatever the record holds. */
static void tst_xml_tree_chars(void)
{
#if YAZ_HAVE_XML2
#define FFFD "\xef\xbf\xbd"
    yaz_marc_t mt = yaz_marc_create();
    WRBUF wr = wrbuf_alloc();
    char comment[] = "\xc0\xad";
    xmlNode *root = 0;
    xmlDocPtr doc;

    yaz_marc_add_leader(mt, "00000nam a22\xc0\xbc" "000   4500", 24);
    yaz_marc_add_controlfield(mt, "00\xe6", "\xc0\xbe", 2);
    yaz_marc_add_datafield(mt, "\xc0\xa2" "1", "\xc0\xa2", 2);
    yaz_marc_add_subfield(mt, "\xf8\xc3\xa6\xe6\xc0\xbc", 6);
    yaz_marc_add_comment(mt, comment);

    YAZ_CHECK_EQ(yaz_marc_write_xml(mt, &root, "ns", 0, 0), 0);
    if (root)
    {
        xmlChar *out = 0;
        int len = 0;

        doc = xmlNewDoc(BAD_CAST "1.0");
        xmlDocSetRootElement(doc, root);
        xmlDocDumpMemoryEnc(doc, &out, &len, "UTF-8");
        YAZ_CHECK(
            out && strstr(
                (const char *) out,
                "<leader>00000nam a22" FFFD FFFD "000   4500</leader>"
                "<controlfield tag=\"00" FFFD "\">" FFFD FFFD "</controlfield>"
                "<datafield tag=\"" FFFD FFFD "1\""
                " ind1=\"" FFFD "\" ind2=\"" FFFD "\">"
                "<subfield code=\"" FFFD "\">\xc3\xa6" FFFD FFFD FFFD
                "</subfield></datafield><!--" FFFD FFFD "-->"));
        xmlFree(out);
        xmlFreeDoc(doc);
    }
    /* TurboMARC from a tree: the result is to be well-formed */
    yaz_marc_write_using_libxml2(mt, 1);
    YAZ_CHECK_EQ(yaz_marc_write_turbomarc(mt, wr), 0);
    doc = xmlParseMemory(wrbuf_buf(wr), (int) wrbuf_len(wr));
    YAZ_CHECK(doc);
    xmlFreeDoc(doc);
    wrbuf_destroy(wr);
    yaz_marc_destroy(mt);
#endif
}

/* With a conversion set, text writers pass on no unconverted record bytes. */
static void tst_write_converted(const char *from, int libxml2)
{
    static const int formats[] = {
        YAZ_MARC_LINE, YAZ_MARC_MARCXML, YAZ_MARC_TURBOMARC,
        YAZ_MARC_XCHANGE, YAZ_MARC_JSON, YAZ_MARC_JSONLINES
    };
    static const struct {
        const char *tag, *body;
    } cases[] = {
        { "\300\276 ", "10\037aX\036" },
        { "900", "\300\274\037aX\036" },
        { "00\300", "X\036" }
    };
    const char empty[] = "00026nam a22\300\274b\300\276   4500\036\035";
    char comment[] = "\300\274";
    yaz_marc_t mt = yaz_marc_create();
    yaz_iconv_t cd = yaz_iconv_open("UTF-8", from);
    WRBUF wr = wrbuf_alloc();
    int dummy;

    YAZ_CHECK(cd != 0);
    yaz_marc_iconv(mt, cd);
    yaz_marc_write_using_libxml2(mt, libxml2);
    for (size_t i = 0; i < sizeof(formats) / sizeof(*formats); i++)
    {
        yaz_marc_xml(mt, formats[i]);
        wrbuf_rewind(wr);
        for (size_t j = 0; j < sizeof(cases) / sizeof(*cases); j++)
        {
            int len;
            char *buf = record(cases[j].tag, cases[j].body,
                               (int) strlen(cases[j].body), &len);

            YAZ_CHECK_EQ(yaz_marc_decode_wrbuf(mt, buf, len, wr), len);
            xfree(buf);
        }
        YAZ_CHECK_EQ(yaz_marc_read_iso2709(mt, empty, 26), 26);
        yaz_marc_add_comment(mt, comment);
        YAZ_CHECK_EQ(yaz_marc_write_mode(mt, wr), 0);
        /* a leader as the JSON and XML readers pass it: any record length */
        yaz_marc_reset(mt);
        yaz_marc_set_leader(mt, "\300\274b\300\276nam a2200025   4500", &dummy,
                            &dummy, &dummy, &dummy, &dummy, &dummy);
        YAZ_CHECK_EQ(yaz_marc_write_mode(mt, wr), 0);
        YAZ_CHECK(yaz_utf8_check(wrbuf_cstr(wr)));
    }
    wrbuf_destroy(wr);
    yaz_marc_destroy(mt);
    yaz_iconv_close(cd);
}

/* A tag and its indicators keep their place after a field that left the
   converter in another state, and when an indicator cannot be converted. */
static void tst_write_tag(int format, const char *to, const char *from,
                          const char *indicator, const char *expect)
{
    yaz_marc_t mt = yaz_marc_create();
    yaz_iconv_t cd = yaz_iconv_open(to, from);
    WRBUF wr = wrbuf_alloc();

    YAZ_CHECK(cd != 0);
    yaz_marc_xml(mt, format);
    yaz_marc_iconv(mt, cd);
    yaz_marc_add_leader(mt, "00000nam a2200000   4500", 24);
    yaz_marc_add_datafield(mt, "100", "  ", 2);
    yaz_marc_add_subfield(mt, "a\033$1", 4); /* MARC-8: switches to EACC */
    yaz_marc_add_datafield(mt, "245", indicator, strlen(indicator));
    yaz_marc_add_subfield(mt, "aX", 2);
    YAZ_CHECK_EQ(yaz_marc_write_mode(mt, wr), 0);
    YAZ_CHECK(strstr(wrbuf_cstr(wr), expect));
    wrbuf_destroy(wr);
    yaz_marc_destroy(mt);
    yaz_iconv_close(cd);
}

static void check_converted(yaz_marc_t mt, const char *tag, const char *body,
                            int mode, const char *expect)
{
    int len;
    char *buf = record(tag, body, (int) strlen(body), &len);
    const char *result;
    size_t result_len;

    yaz_marc_xml(mt, mode);
    YAZ_CHECK_EQ(yaz_marc_decode_buf(mt, buf, len, &result, &result_len), len);
    if (!strstr(result, expect))
        yaz_log(YLOG_WARN, "mode %d: expected %s in %s", mode, expect, result);
    YAZ_CHECK(strstr(result, expect));
    xfree(buf);
}

/* Indicators of several bytes in ISO2709 */
static void tst_read_indicator(const char *body, const char *expect)
{
    yaz_marc_t mt = yaz_marc_create();
    yaz_iconv_t cd = yaz_iconv_open("UTF-8", "danmarc");

    YAZ_CHECK(cd != 0);
    yaz_marc_iconv(mt, cd);
    check_converted(mt, "245", body, YAZ_MARC_LINE, expect);
    yaz_marc_destroy(mt);
    yaz_iconv_close(cd);
}

/* A written record never exceeds 99999 bytes: the last field is left out. */
static void tst_write_limit(const char *leader, int entry_len)
{
    yaz_marc_t mt = yaz_marc_create();
    WRBUF wr = wrbuf_alloc();
    char *data = xmalloc(10000);
    /* leader, 12 directory entries, FS, data of 11 fields, RS */
    int fixed = 24 + 12 * entry_len + 1 + 2 + 10 * 9001 + 1;
    int total;

    memset(data, 'x', 10000);
    for (total = 99990; total <= 100010; total++)
    {
        int i, last = total - fixed; /* last field including its FS */
        int expected = total <= 99999 ? total : total - entry_len - last;

        yaz_marc_reset(mt);
        yaz_marc_add_leader(mt, leader, 24);
        yaz_marc_add_controlfield(mt, "001", data, 1);
        for (i = 0; i < 10; i++)
            yaz_marc_add_controlfield(mt, "002", data, 9000);
        yaz_marc_add_controlfield(mt, "003", data, last - 1);
        wrbuf_rewind(wr);
        YAZ_CHECK_EQ(yaz_marc_write_iso2709(mt, wr), 0);
        YAZ_CHECK_EQ(wrbuf_len(wr), expected);
        YAZ_CHECK_EQ(atoi_n(wrbuf_buf(wr), 5), expected);
        YAZ_CHECK_EQ(atoi_n(wrbuf_buf(wr) + 12, 5),
                     24 + (total <= 99999 ? 12 : 11) * entry_len + 1);
        YAZ_CHECK(wrbuf_buf(wr)[wrbuf_len(wr) - 1] == ISO2709_RS);
    }
    xfree(data);
    wrbuf_destroy(wr);
    yaz_marc_destroy(mt);
}

/* The danmarc encoder holds back the last character, and the combining
   characters that belong to it, until it is flushed. It must be written
   where it belongs and quoted like the other characters. */
static void tst_write_danmarc(void)
{
    const char field[] = "12\037aabc\037bx<\xCC\x81\xCC\x82\xCC\x83\xCC\x84"
        "\037c\"\036";
    const char control[] = "ab&\036";
    yaz_iconv_t cd = yaz_iconv_open("danmarc", "utf-8");
    yaz_marc_t mt;

    YAZ_CHECK(cd);
    if (!cd)
        return;
    mt = yaz_marc_create();
    yaz_marc_iconv(mt, cd);
    check_converted(mt, "245", field, YAZ_MARC_LINE,
                    "245 12 $a abc $b x@0304@0303@0302@0301< $c \"\n");
    check_converted(mt, "245", field, YAZ_MARC_MARCXML,
                    "  <datafield tag=\"245\" ind1=\"1\" ind2=\"2\">\n"
                    "    <subfield code=\"a\">abc</subfield>\n"
                    "    <subfield code=\"b\">x@0304@0303@0302@0301&lt;"
                    "</subfield>\n"
                    "    <subfield code=\"c\">&quot;</subfield>\n"
                    "  </datafield>\n");
    check_converted(mt, "001", control, YAZ_MARC_MARCXML,
                    "  <controlfield tag=\"001\">ab&amp;</controlfield>\n");
    check_converted(mt, "245", field, YAZ_MARC_TURBOMARC,
                    "  <d245 i1=\"1\" i2=\"2\">\n"
                    "    <sa>abc</sa>\n"
                    "    <sb>x@0304@0303@0302@0301&lt;</sb>\n"
                    "    <sc>&quot;</sc>\n"
                    "  </d245>\n");
    check_converted(mt, "001", control, YAZ_MARC_TURBOMARC,
                    "  <c001>ab&amp;</c001>\n");
    check_converted(mt, "245", field, YAZ_MARC_JSONLINES,
                    "{\"245\":{\"subfields\":[{\"a\":\"abc\"},"
                    "{\"b\":\"x@0304@0303@0302@0301<\"},"
                    "{\"c\":\"\\\"\"}],\"ind1\":\"1\",\"ind2\":\"2\"}}");
    check_converted(mt, "001", control, YAZ_MARC_JSONLINES,
                    "{\"001\":\"ab&\"}");
#if YAZ_HAVE_XML2
    yaz_marc_write_using_libxml2(mt, 1);
    check_converted(mt, "245", field, YAZ_MARC_MARCXML,
                    "<subfield code=\"a\">abc</subfield>"
                    "<subfield code=\"b\">x@0304@0303@0302@0301&lt;</subfield>"
                    "<subfield code=\"c\">\"</subfield>");
    check_converted(mt, "245", field, YAZ_MARC_TURBOMARC,
                    "<sa>abc</sa><sb>x@0304@0303@0302@0301&lt;</sb>"
                    "<sc>\"</sc>");
#endif
    yaz_marc_destroy(mt);
    yaz_iconv_close(cd);
}

int main(int argc, char **argv)
{
    YAZ_CHECK_INIT(argc, argv);
    YAZ_CHECK_LOG();
    tst_bounds();
    tst_write_bounds();
    tst_overlap();
    tst_xml_comment();
    tst_write_terminators();
    tst_write_danmarc();
    tst_write();
    tst_xml_tree_chars();
    tst_write_converted("MARC-8", 0);
    tst_write_converted("UTF-8", 0);
#if YAZ_HAVE_XML2
    tst_write_converted("MARC-8", 1);
    tst_write_converted("UTF-8", 1);
#endif
    tst_write_tag(YAZ_MARC_LINE, "UTF-8", "ISO-8859-1", "1\346",
                  "\n245 1\303\246 $a X\n");
    tst_write_tag(YAZ_MARC_LINE, "UTF-8", "UTF-8", "\3001", "\n245  1 $a X\n");
    tst_write_tag(YAZ_MARC_LINE, "MARC-8", "UTF-8", "10", "\n245 10 $a X\n");
    tst_write_tag(YAZ_MARC_JSONLINES, "UTF-8", "MARC-8", "\276\"",
                  "{\"245\":{\"subfields\":[{\"a\":\"X\"}],"
                  "\"ind1\":\" \",\"ind2\":\"\\\"\"}}");
    tst_write_tag(YAZ_MARC_LINE, "UTF-8", "danmarc", "@00E51",
                  "\n245 \303\2451 $a X\n");
    /* combining character is before the letter in danMARC */
    tst_write_tag(YAZ_MARC_LINE, "UTF-8", "danmarc", "1@0301e",
                  "\n245 1e\314\201 $a X\n");
    tst_read_indicator("@00E51\037aX\036", "\n245 \303\2451 $a X\n");
    /* subfield is not part of the character */
    tst_read_indicator("@1\037axyz\036", " $a xyz\n");
    tst_write_limit("00000nam a2200000   4500", 3 + 4 + 5);
    tst_write_limit("00000nam a2200000   9900", 3 + 9 + 9);
    YAZ_CHECK_TERM;
}
