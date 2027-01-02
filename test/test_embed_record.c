/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <yaz/record_conv.h>

#include <limits.h>

#include <yaz/test.h>
#include <yaz/wrbuf.h>
#include <string.h>
#include <yaz/log.h>
#include <yaz/record_render.h>

#include <yaz/base64.h>
#include <yaz/marcdisp.h>
#include <yaz/oid_db.h>
#include <yaz/proto.h>
#include <yaz/prt-ext.h>

#if YAZ_HAVE_XML2

#include <libxml/parser.h>
#include <libxml/tree.h>
#endif

void test1(void)
{
    for (int buflen = 0; buflen < 256; buflen++)
    {
        char buf[256];
        char buf_a[1024];
        char buf_b[1024];
        int i;
        for (i = 0; i < buflen; i++)
            buf[i] = 1 + i;
        buf[i] = 0;

        yaz_base64encode(buf, buf_a);

        YAZ_CHECK(yaz_base64decode(buf_a, buf_b) == 0);

        YAZ_CHECK(strcmp(buf, buf_b) == 0);
    }
}

static void test_bad_base64(void)
{
    const char *bad[] = {"!UJD", "Q!JD", "QU!D", "QUJ!", "QUJDQUJD!!!!", 0};
    const char *expect[] = {"", "", "A", "AB", "ABCABC", 0};
    int i;
    for (i = 0; bad[i]; i++)
    {
        char out[32];

        /* out must be a string also when decoding fails */
        memset(out, 'x', sizeof(out) - 1);
        out[sizeof(out) - 1] = '\0';
        YAZ_CHECK(yaz_base64decode(bad[i], out) == -1);
        YAZ_CHECK(strcmp(out, expect[i]) == 0);
    }
}

void test2(void)
{
  char base_enc[] =
    "MDA3NjZuYW0gIDIyMDAyNjU4YSA0NTAwMDAxMDAxMjAwMDAwMDAzMDAwNjAwMDEyMDA1MDAx"
    "NzAwMDE4MDA4MDA0MTAwMDM1MDEwMDAxNzAwMDc2MDIwMDAxNTAwMDkzMDM1MDAxODAwMTA4"
    "MDQwMDAxODAwMTI2MDQ5MDAwOTAwMTQ0MDUwMDAyNjAwMTUzMDgyMDAxNzAwMTc5MTAwMDAx"
    "ODAwMTk2MjQ1MDA2NzAwMjE0MjYwMDA1MjAwMjgxMjYzMDAwOTAwMzMzMzAwMDAyNzAwMzQy"
    "NTAwMDAyNzAwMzY5NTA0MDA1MTAwMzk2NjUwMDA0NDAwNDQ3OTk5MDAwOTAwNDkxHm9jbTI4"
    "MzM5ODYzHk9Db0xDHjE5OTQwMTA1MDc0NTIyLjAeOTMwNjA5czE5OTQgICAgY291ICAgICAg"
    "YiAgICAwMDEgMCBlbmcgIB4gIB9hICAgOTMwMDkwNDcgHiAgH2EwMTMwMzA1NTI5HiAgH2Eo"
    "b2NtKTI4MzM5ODYzHiAgH2FETEMfY0RMQx9kS0tVHiAgH2FLS1VKHjAwH2FRQTc2LjczLkMy"
    "OB9iRzczIDE5OTQeMDAfYTAwNS4xMy8zHzIyMB4xIB9hR3JhaGFtLCBQYXVsLh4xMB9hT24g"
    "TGlzcCA6H2JhZHZhbmNlZCB0ZWNobmlxdWVzIGZvciBjb21tb24gTGlzcCAvH2NQYXVsIEdy"
    "YWhhbS4eICAfYUVuZ2xld29vZCBDbGlmZnMsIE4uSi4gOh9iUHJlbnRpY2UgSGFsbCwfYzE5"
    "OTQuHiAgH2E5NDEwHiAgH2F4aWlpLCA0MTMgcC4gOx9jMjMgY20uHiAgH2EiQW4gQWxhbiBS"
    "LiBBcHQgYm9vay4iHiAgH2FJbmNsdWRlcyBiaWJsaW9ncmFwaGljYWwgcmVmZXJlbmNlcyBh"
    "bmQgaW5kZXguHiAwH2FDT01NT04gTElTUCAoQ29tcHV0ZXIgcHJvZ3JhbSBsYW5ndWFnZSke"
    "H2xVQUhJTEweHQ==";

    char bin_marc[] =
      "00766nam  22002658a 4500001001200000003000600012005001700018008004100035010001700076020001500093035001800108040001800126049000900144050002600153082001700179100001800196245006700214260005200281263000900333300002700342500002700369504005100396650004400447999000900491\036ocm28339863\036OCoLC\03619940105074522.0\036930609s1994    cou      b    001 0 eng  \036  \037a   93009047 \036  \037a0130305529\036  \037a(ocm)28339863\036  \037aDLC\037cDLC\037dKKU\036  \037aKKUJ\03600\037aQA76.73.C28\037bG73 1994\03600\037a005.13/3\037220\0361 \037aGraham, Paul.\03610\037aOn Lisp :\037badvanced techniques for common Lisp /\037cPaul Graham.\036  \037aEnglewood Cliffs, N.J. :\037bPrentice Hall,\037c1994.\036  \037a9410\036  \037axiii, 413 p. ;\037c23 cm.\036  \037a\"An Alan R. Apt book.\"\036  \037aIncludes bibliographical references and index.\036 0\037aCOMMON LISP (Computer program language)\036\037lUAHILL\036\035";

    int marc_size = (int) strlen(bin_marc); /* < 100K */
    char out_rec[1000];
    yaz_marc_t marc = yaz_marc_create();
    WRBUF buf = wrbuf_alloc();

    yaz_base64decode(base_enc, out_rec);
    YAZ_CHECK(strcmp(out_rec, bin_marc) == 0);

    yaz_marc_read_iso2709(marc, out_rec, marc_size);

    yaz_marc_write_marcxml(marc, buf);

    yaz_marc_destroy(marc);
    wrbuf_destroy(buf);

}

static int test_render(const char *type_spec, int is_marc, const char *input,
                       const char *expected_output)
{
    ODR odr = odr_createmem(ODR_ENCODE);
    int actual_len;
    int res = 0;
    WRBUF wrbuf = wrbuf_alloc();

    Z_NamePlusRecord *npr = odr_malloc(odr, sizeof(*npr));
    npr->which = Z_NamePlusRecord_databaseRecord;
    if (is_marc)
        npr->u.databaseRecord = z_ext_record_usmarc(odr, input, (int) strlen(input));
    else
        npr->u.databaseRecord = z_ext_record_xml(odr, input, (int) strlen(input));

    const char *actual_output =
        yaz_record_render(npr, 0, wrbuf, type_spec, &actual_len);

    if (actual_output && expected_output)
    {
        if (strlen(expected_output) == actual_len &&
            !memcmp(expected_output, actual_output, actual_len))
            res = 1;
        else
        {
            yaz_log(YLOG_LOG, "Got result");
            yaz_log(YLOG_LOG, "%.*s", actual_len, actual_output);
            yaz_log(YLOG_LOG, "Expected result");
            yaz_log(YLOG_LOG, "%s", expected_output);
        }
    }
    else if (!actual_output && !expected_output)
        res = actual_len == 0;
    else if (!actual_output && expected_output)
    {
        yaz_log(YLOG_LOG, "Got null result, but expected");
        yaz_log(YLOG_LOG, "%s", expected_output);
    }
    else
    {
        yaz_log(YLOG_LOG, "Got result, but expected no result");
        yaz_log(YLOG_LOG, "%.*s", actual_len, actual_output);
    }
    wrbuf_destroy(wrbuf);
    odr_destroy(odr);
    return res;
}

/* expected is 0 if it is supposed to fail */
static int test_raw(const char *type_spec, const Odr_oid *oid,
                    const char *input, int input_len, const char *expected)
{
    ODR odr = odr_createmem(ODR_ENCODE);
    WRBUF wrbuf = wrbuf_alloc();
    Z_NamePlusRecord *npr = odr_malloc(odr, sizeof(*npr));
    const char *actual;
    int len, res;

    npr->which = Z_NamePlusRecord_databaseRecord;
    npr->u.databaseRecord = z_ext_record_oid(odr, oid, input, input_len);

    actual = yaz_record_render(npr, 0, wrbuf, type_spec, &len);
    if (actual && expected)
        res = len == (int) strlen(expected) && !memcmp(actual, expected, len);
    else
        res = !actual && !expected && len == 0;
    wrbuf_destroy(wrbuf);
    odr_destroy(odr);
    return res;
}

/* raw for ISO2709 that can be read or written in MARC-8 only */
static void test_raw_iso2709(const Odr_oid *oid)
{
    /* has a field of length 0, so it can not be read */
    const char *bad = "00044nam  2200037   4500" "245000000000\036"
        "00\037a\033)B\236\235\036\035";
    int bad_len = (int) strlen(bad);
    WRBUF w = wrbuf_alloc();
    int i;

    YAZ_CHECK(test_raw("raw", oid, bad, bad_len, bad));
    YAZ_CHECK(test_raw("raw; charset=marc8,utf8", oid, bad, bad_len, 0));
    /* the only terminator comes from the conversion */
    YAZ_CHECK(test_raw("raw; charset=marc8,utf8", oid, bad, bad_len - 1, 0));

    /* field of 5005 bytes is 10005 bytes in UTF-8, which is too long */
    wrbuf_puts(w, "05043nam  2200037   4500" "245500500000\036" "00\037a");
    for (i = 0; i < 5000; i++)
        wrbuf_putc(w, '\242');
    wrbuf_puts(w, "\036\035");
    YAZ_CHECK(test_raw("raw", oid, wrbuf_buf(w), (int) wrbuf_len(w),
                       wrbuf_cstr(w)));
    YAZ_CHECK(test_raw("raw; charset=marc8,utf8", oid,
                       wrbuf_buf(w), (int) wrbuf_len(w), 0));
    wrbuf_destroy(w);

    /* no terminator, and a conversion that stops before it */
    YAZ_CHECK(test_raw("raw; charset=iso-8859-1", oid, bad, bad_len - 1, 0));
    YAZ_CHECK(test_raw("raw; charset=utf-8,iso-8859-1", oid, bad, bad_len, 0));
    /* not even a leader */
    YAZ_CHECK(test_raw("raw; charset=utf-8,iso-8859-1", oid,
                       "00010\377\036\035", 8, 0));

    /* good record, and text */
    YAZ_CHECK(test_raw("raw; charset=iso-8859-1", oid,
                       "00040nam  2200037   4500" "001000200000\036"
                       "\346\036\035", 40,
                       "00041nam  2200037   4500" "001000300000\036"
                       "\303\246\036\035"));
    YAZ_CHECK(test_raw("raw; charset=iso-8859-1", oid,
                       "245 00 $a \346\n", 12, "245 00 $a \303\246\n"));
    YAZ_CHECK(test_raw("raw; charset=iso-8859-1", oid,
                       "12345 \346 is text, not a leader", 30,
                       "12345 \303\246 is text, not a leader"));
}

static int test_render_grs1(const char *type_spec, int data_len)
{
    ODR odr = odr_createmem(ODR_ENCODE);
    const char *actual_output;
    int actual_len;
    int res = 0;
    WRBUF wrbuf = wrbuf_alloc();
    WRBUF expected = wrbuf_alloc();
    Z_NamePlusRecord *npr = odr_malloc(odr, sizeof(*npr));
    Z_GenericRecord *r = odr_malloc(odr, sizeof(*r));
    Z_TaggedElement *t = odr_malloc(odr, sizeof(*t));
    char *data = odr_malloc(odr, data_len + 1);

    memset(data, 'A', data_len);
    data[data_len] = '\0';

    r->num_elements = 1;
    r->elements = odr_malloc(odr, sizeof(*r->elements));
    r->elements[0] = t;
    t->tagType = odr_intdup(odr, 2);
    t->tagValue = odr_malloc(odr, sizeof(*t->tagValue));
    t->tagValue->which = Z_StringOrNumeric_numeric;
    t->tagValue->u.numeric = odr_intdup(odr, 1);
    t->tagOccurrence = 0;
    t->content = odr_malloc(odr, sizeof(*t->content));
    t->content->which = Z_ElementData_string;
    t->content->u.string = data;
    t->metaData = 0;
    t->appliedVariant = 0;

    npr->which = Z_NamePlusRecord_databaseRecord;
    npr->u.databaseRecord = z_ext_record_oid(odr, yaz_oid_recsyn_grs_1,
                                             (const char *) r, -1);

    wrbuf_printf(expected, "(2,1) %s\n", data);

    actual_output = yaz_record_render(npr, 0, wrbuf, type_spec, &actual_len);
    if (actual_output && wrbuf_len(expected) == actual_len &&
        !memcmp(wrbuf_buf(expected), actual_output, actual_len))
        res = 1;
    else if (!actual_output)
        yaz_log(YLOG_LOG, "Got null result for GRS-1 %s", type_spec);
    else
        yaz_log(YLOG_LOG, "Got GRS-1 result of length %d, expected %d",
                actual_len, (int) wrbuf_len(expected));
    wrbuf_destroy(expected);
    wrbuf_destroy(wrbuf);
    odr_destroy(odr);
    return res;
}

int main(int argc, char **argv)
{
    YAZ_CHECK_INIT(argc, argv);
    YAZ_CHECK_LOG();
    test1();
    test2();
    test_bad_base64();
    YAZ_CHECK(test_render("unknownType", 0, "<my/>", 0));

    YAZ_CHECK(test_render_grs1("render", 10));
    YAZ_CHECK(test_render_grs1("render", 2000));
    YAZ_CHECK(test_render_grs1("render; charset=utf-8", 10));
    /* rendered text is converted while the result WRBUF grows */
    YAZ_CHECK(test_render_grs1("render; charset=utf-8", 2000));
    YAZ_CHECK(test_render_grs1("xml; charset=iso-8859-1,utf-8", 2000));

    test_raw_iso2709(yaz_oid_recsyn_usmarc);
    test_raw_iso2709(yaz_oid_recsyn_marc21_fin);

#if YAZ_HAVE_XML2
    YAZ_CHECK(test_render("xml", 0, "<my/>", "<my/>"));

    YAZ_CHECK(test_render(
                  "xml", 1,
                  "\x30\x30\x31\x33\x38\x6E\x61\x6D\x20\x20\x32\x32\x30\x30\x30\x37"
                  "\x33\x38\x61\x20\x34\x35\x30\x30\x30\x30\x31\x30\x30\x31\x33\x30"
                  "\x30\x30\x30\x30\x30\x30\x33\x30\x30\x30\x34\x30\x30\x30\x31\x33"
                  "\x31\x30\x30\x30\x30\x31\x37\x30\x30\x30\x31\x37\x32\x34\x35\x30"
                  "\x30\x33\x30\x30\x30\x30\x33\x34\x1E\x20\x20\x20\x31\x31\x32\x32"
                  "\x34\x34\x36\x36\x20\x1E\x44\x4C\x43\x1E\x31\x30\x1F\x61\x4A\x61"
                  "\x63\x6B\x20\x43\x6F\x6C\x6C\x69\x6E\x73\x1E\x31\x30\x1F\x61\x48"
                  "\x6F\x77\x20\x74\x6F\x20\x70\x72\x6F\x67\x72\x61\x6D\x20\x61\x20"
                  "\x63\x6F\x6D\x70\x75\x74\x65\x72\x1E\x1D",
                  "<record xmlns=\"http://www.loc.gov/MARC21/slim\">\n"
                  "  <leader>00138nam a22000738a 4500</leader>\n"
                  "  <controlfield tag=\"001\">   11224466 </controlfield>\n"
                  "  <controlfield tag=\"003\">DLC</controlfield>\n"
                  "  <datafield tag=\"100\" ind1=\"1\" ind2=\"0\">\n"
                  "    <subfield code=\"a\">Jack Collins</subfield>\n"
                  "  </datafield>\n"
                  "  <datafield tag=\"245\" ind1=\"1\" ind2=\"0\">\n"
                  "    <subfield code=\"a\">How to program a computer</subfield>\n"
                  "  </datafield>\n"
                  "</record>\n"));

    YAZ_CHECK(test_render("xml", 0, "<my/>", "<my/>"));

    YAZ_CHECK(test_render(
                  "xml; base64=/my/text()", 0,
                  "<my>"
                  "MDAxMzhuYW0gIDIyMDAwNzM4YSA0NTAwMDAxMDAxMzAwMDAwMDAzMDAwNDAwMDEzMTAwMDAxNzAw"
                  "MDE3MjQ1MDAzMDAwMDM0HiAgIDExMjI0NDY2IB5ETEMeMTAfYUphY2sgQ29sbGlucx4xMB9hSG93"
                  "IHRvIHByb2dyYW0gYSBjb21wdXRlch4d"
                  "</my>",
                  "<?xml version=\"1.0\"?>\n"
                  "<my><record xmlns=\"http://www.loc.gov/MARC21/slim\">\n"
                  "  <leader>00138nam a22000738a 4500</leader>\n"
                  "  <controlfield tag=\"001\">   11224466 </controlfield>\n"
                  "  <controlfield tag=\"003\">DLC</controlfield>\n"
                  "  <datafield tag=\"100\" ind1=\"1\" ind2=\"0\">\n"
                  "    <subfield code=\"a\">Jack Collins</subfield>\n"
                  "  </datafield>\n"
                  "  <datafield tag=\"245\" ind1=\"1\" ind2=\"0\">\n"
                  "    <subfield code=\"a\">How to program a computer</subfield>\n"
                  "  </datafield>\n"
                  "</record></my>\n"));

    YAZ_CHECK(test_render(
                  "xml; charset=utf-8; base64=/my/text()", 0,
                  "<my>"
                  "MDAxMzhuYW0gIDIyMDAwNzM4YSA0NTAwMDAxMDAxMzAwMDAwMDAzMDAwNDAwMDEzMTAwMDAxNzAw"
                  "MDE3MjQ1MDAzMDAwMDM0HiAgIDExMjI0NDY2IB5ETEMeMTAfYUphY2sgQ29sbGlucx4xMB9hSG93"
                  "IHRvIHByb2dyYW0gYSBjb21wdXRlch4d"
                  "</my>",
                  "<?xml version=\"1.0\"?>\n"
                  "<my><record xmlns=\"http://www.loc.gov/MARC21/slim\">\n"
                  "  <leader>00138nam a22000738a 4500</leader>\n"
                  "  <controlfield tag=\"001\">   11224466 </controlfield>\n"
                  "  <controlfield tag=\"003\">DLC</controlfield>\n"
                  "  <datafield tag=\"100\" ind1=\"1\" ind2=\"0\">\n"
                  "    <subfield code=\"a\">Jack Collins</subfield>\n"
                  "  </datafield>\n"
                  "  <datafield tag=\"245\" ind1=\"1\" ind2=\"0\">\n"
                  "    <subfield code=\"a\">How to program a computer</subfield>\n"
                  "  </datafield>\n"
                  "</record></my>\n"));

    YAZ_CHECK(test_render(
                  "xml; base64=/my/text();charset=utf-8", 0,
                  "<my>"
                  "MDAxMzhuYW0gIDIyMDAwNzM4YSA0NTAwMDAxMDAxMzAwMDAwMDAzMDAwNDAwMDEzMTAwMDAxNzAw"
                  "MDE3MjQ1MDAzMDAwMDM0HiAgIDExMjI0NDY2IB5ETEMeMTAfYUphY2sgQ29sbGlucx4xMB9hSG93"
                  "IHRvIHByb2dyYW0gYSBjb21wdXRlch4d"
                  "</my>",
                  "<?xml version=\"1.0\"?>\n"
                  "<my><record xmlns=\"http://www.loc.gov/MARC21/slim\">\n"
                  "  <leader>00138nam a22000738a 4500</leader>\n"
                  "  <controlfield tag=\"001\">   11224466 </controlfield>\n"
                  "  <controlfield tag=\"003\">DLC</controlfield>\n"
                  "  <datafield tag=\"100\" ind1=\"1\" ind2=\"0\">\n"
                  "    <subfield code=\"a\">Jack Collins</subfield>\n"
                  "  </datafield>\n"
                  "  <datafield tag=\"245\" ind1=\"1\" ind2=\"0\">\n"
                  "    <subfield code=\"a\">How to program a computer</subfield>\n"
                  "  </datafield>\n"
                  "</record></my>\n"));

    YAZ_CHECK(test_render(
                  "txml;base64=/my/text();charset=utf-8", 0,
                  "<my>"
                  "MDAxMzhuYW0gIDIyMDAwNzM4YSA0NTAwMDAxMDAxMzAwMDAwMDAzMDAwNDAwMDEzMTAwMDAxNzAw"
                  "MDE3MjQ1MDAzMDAwMDM0HiAgIDExMjI0NDY2IB5ETEMeMTAfYUphY2sgQ29sbGlucx4xMB9hSG93"
                  "IHRvIHByb2dyYW0gYSBjb21wdXRlch4d"
                  "</my>",
                  "<?xml version=\"1.0\"?>\n"
                  "<my><r xmlns=\"http://www.indexdata.com/turbomarc\">\n"
                  "  <l>00138nam a22000738a 4500</l>\n"
                  "  <c001>   11224466 </c001>\n"
                  "  <c003>DLC</c003>\n"
                  "  <d100 i1=\"1\" i2=\"0\">\n"
                  "    <sa>Jack Collins</sa>\n"
                  "  </d100>\n"
                  "  <d245 i1=\"1\" i2=\"0\">\n"
                  "    <sa>How to program a computer</sa>\n"
                  "  </d245>\n"
                  "</r></my>\n"));

    YAZ_CHECK(test_render(
                  "xml; charset=utf-8; base64=/my/text()", 0,
                  "<my>"
"MDA0OTJuYW0gYTIyMDAxNDU1YSA0NTAwMDAxMDAxMDAwMDAwMDA1MDAxNzAwMDEwMDA4MDA0MTAw"
"MDI3MTAwMDA1MjAwMDY4MjQ1MDEwNDAwMTIwMjUwMDAxNDAwMjI0MjYwMDAyMzAwMjM4MzAwMDAx"
"NjAwMjYxNjUwMDA1MTAwMjc3NjUwMDAxODAwMzI4HjAwMDI3NzQ4NR4yMDA1MTAyNjExMTQzNi4w"
"HjA1MDQxM3MxODk0ICAgIGdyICAgICAgICAgICAgMDAwIDAgZ3JlIGQeMSAfYc6czrHPgc6/z43O"
"tM63z4IsIM6az4nOvc+Dz4TOsc69z4TOr869zr/PgiDOmc+JHjEwH2HOlc67zrvOt869zrnOus+M"
"zr0gzrrPgc+Fz4DPhM6/zrPPgc6xz4bOuc66z4zOvSDOu861zr7Ouc66z4zOvSAvH2POms+Jzr3P"
"g8+ELiDOmS4gzpzOsc+Bzr/Pjc60zrfPgi4eICAyzrcgzrXOus60Lh4gIB9hzpHOuM6uzr3OsSwf"
"YzE4OTQuHiAgH2EyNDggz4POtc67Lh4gMB9hR3JlZWsgbGFuZ3VhZ2UsIE1vZGVybh94RGlhbGVj"
"dHMfdkRpY3Rpb25hcmllcx4gMB9hQ3J5cHRvZ3JhcGh5Lh4d"
                  "</my>",
"<?xml version=\"1.0\"?>\n"
"<my><record xmlns=\"http://www.loc.gov/MARC21/slim\">\n"
"  <leader>00492nam a22001455a 4500</leader>\n"
"  <controlfield tag=\"001\">000277485</controlfield>\n"
"  <controlfield tag=\"005\">20051026111436.0</controlfield>\n"
"  <controlfield tag=\"008\">050413s1894    gr            000 0 gre d</controlfield>\n"
"  <datafield tag=\"100\" ind1=\"1\" ind2=\" \">\n"
"    <subfield code=\"a\">&#x39C;&#x3B1;&#x3C1;&#x3BF;&#x3CD;&#x3B4;&#x3B7;&#x3C2;, &#x39A;&#x3C9;&#x3BD;&#x3C3;&#x3C4;&#x3B1;&#x3BD;&#x3C4;&#x3AF;&#x3BD;&#x3BF;&#x3C2; &#x399;&#x3C9;</subfield>\n"
"  </datafield>\n"
"  <datafield tag=\"245\" ind1=\"1\" ind2=\"0\">\n"
"    <subfield code=\"a\">&#x395;&#x3BB;&#x3BB;&#x3B7;&#x3BD;&#x3B9;&#x3BA;&#x3CC;&#x3BD; &#x3BA;&#x3C1;&#x3C5;&#x3C0;&#x3C4;&#x3BF;&#x3B3;&#x3C1;&#x3B1;&#x3C6;&#x3B9;&#x3BA;&#x3CC;&#x3BD; &#x3BB;&#x3B5;&#x3BE;&#x3B9;&#x3BA;&#x3CC;&#x3BD; /</subfield>\n"
"    <subfield code=\"c\">&#x39A;&#x3C9;&#x3BD;&#x3C3;&#x3C4;. &#x399;. &#x39C;&#x3B1;&#x3C1;&#x3BF;&#x3CD;&#x3B4;&#x3B7;&#x3C2;.</subfield>\n"
"  </datafield>\n"
"  <datafield tag=\"250\" ind1=\" \" ind2=\" \">\n"
"    <subfield code=\"&#x3B7;\"> &#x3B5;&#x3BA;&#x3B4;.</subfield>\n"
"  </datafield>\n"
"  <datafield tag=\"260\" ind1=\" \" ind2=\" \">\n"
"    <subfield code=\"a\">&#x391;&#x3B8;&#x3AE;&#x3BD;&#x3B1;,</subfield>\n"
"    <subfield code=\"c\">1894.</subfield>\n"
"  </datafield>\n"
"  <datafield tag=\"300\" ind1=\" \" ind2=\" \">\n"
"    <subfield code=\"a\">248 &#x3C3;&#x3B5;&#x3BB;.</subfield>\n"
"  </datafield>\n"
"  <datafield tag=\"650\" ind1=\" \" ind2=\"0\">\n"
"    <subfield code=\"a\">Greek language, Modern</subfield>\n"
"    <subfield code=\"x\">Dialects</subfield>\n"
"    <subfield code=\"v\">Dictionaries</subfield>\n"
"  </datafield>\n"
"  <datafield tag=\"650\" ind1=\" \" ind2=\"0\">\n"
"    <subfield code=\"a\">Cryptography.</subfield>\n"
"  </datafield>\n"
"</record></my>\n"));

    /* Each selected text node is decoded on its own, not together with
       the text nodes that follow it. */
    YAZ_CHECK(test_render(
                  "xml; base64=/my/text()", 0,
                  "<my>QUFB<b/>QkJC<b/>Q0ND</my>",
                  "<?xml version=\"1.0\"?>\n"
                  "<my>AAA<b/>BBB<b/>CCC</my>\n"));

    /* Text that is not base64 does not affect the text before it. */
    YAZ_CHECK(test_render(
                  "xml; base64=/my/text()", 0,
                  "<my>QUFB<b/>!!!!</my>",
                  "<?xml version=\"1.0\"?>\n"
                  "<my>AAA<b/>!!!!</my>\n"));

    /* embedded XML record with a reference to an entity of its DTD */
    YAZ_CHECK(test_render(
                  "xml; base64=/my/text()", 0,
                  "<my>PCFET0NUWVBFIHIgU1lTVEVNICJyLmR0ZCI+PHI+aCAmYW55Ozwvcj4="
                  "</my>",
                  "<?xml version=\"1.0\"?>\n"
                  "<my>&lt;!DOCTYPE r SYSTEM \"r.dtd\"&gt;&lt;r&gt;h &amp;any;"
                  "&lt;/r&gt;</my>\n"));

    /* embedded XML record with names in namespaces, in an outer record
       that has an xml:lang of its own */
    YAZ_CHECK(test_render(
                  "xml; base64=/my/text()", 0,
                  "<my xml:lang=\"da\">PHIgeG1sbnM6YT0idXJuOmEiIHhtbDpsYW5nPSJl"
                  "biI+PGUgYTp4PSIxIiB4bWw6aWQ9ImkiLz48L3I+</my>",
                  "<?xml version=\"1.0\"?>\n<my xml:lang=\"da\">"
                  "<r xmlns:a=\"urn:a\" xml:lang=\"en\">"
                  "<e a:x=\"1\" xml:id=\"i\"/></r></my>\n"));

    /* A namespace that cannot be serialized safely stays text. */
    YAZ_CHECK(test_render(
        "xml; base64=/my/text()", 0,
        "<my>PHIgeG1sbnM9Imh0dHA6Ly9oLyZsdDsiLz4=</my>",
        "<?xml version=\"1.0\"?>\n<my>&lt;r xmlns=\"http://h/&amp;lt;\"/&gt;</my>\n"));

    /* a, an overlong < and b */
    YAZ_CHECK(test_render(
        "xml; base64=/my/text()", 0,
        "<?xml version=\"1.0\" encoding=\"ISO-8859-1\"?><my>YcC8Yg==</my>",
        "<?xml version=\"1.0\" encoding=\"ISO-8859-1\"?>\n"
        "<my>a&#65533;&#65533;b</my>\n"));
    /* charset is for the embedded record: text in the XML is not changed,
       so that danMARC @003C does not become markup. 245 $a is a@00E5 */
    YAZ_CHECK(test_render(
        "xml; charset=danmarc; base64=/b/m/text()", 0,
        "<b><r>\xc3\xa6@003C/r@003E@003Cm@003EPHgvPg==@003C/m@003E</r>"
        "<m>MDAwNDhuYW0gIDIyMDAwMzcgICA0NTAwMjQ1MDAxMDAwMDAwHjAwH2FAMDBFNR4d"
        "</m></b>",
        "<?xml version=\"1.0\"?>\n"
        "<b><r>&#xE6;@003C/r@003E@003Cm@003EPHgvPg==@003C/m@003E</r>"
        "<m><record xmlns=\"http://www.loc.gov/MARC21/slim\">\n"
        "  <leader>00048nam a2200037   4500</leader>\n"
        "  <datafield tag=\"245\" ind1=\"0\" ind2=\"0\">\n"
        "    <subfield code=\"a\">&#xE5;</subfield>\n"
        "  </datafield>\n"
        "</record></m></b>\n"));
    /* XML that is only valid after conversion is still converted */
    YAZ_CHECK(test_render(
        "xml; charset=iso-8859-1; base64=/b/m/text()", 0,
        "<b><r>\xe6</r><m>PHgvPg==</m></b>",
        "<?xml version=\"1.0\"?>\n<b><r>&#xE6;</r><m><x/></m></b>\n"));

    /* The declared encoding does not change text that charset converted. */
    YAZ_CHECK(test_render(
        "xml; charset=iso-8859-1,utf-8; format=1", 0,
        "<?xml version=\"1.0\" encoding=\"ISO-8859-1\"?><my>\xe5&#8364;</my>",
        "<?xml version=\"1.0\" encoding=\"ISO-8859-1\"?>\n"
        "<my>\xc3\xa5&#8364;</my>\n"));

    /* An element name outside the declared encoding has no escaped form. */
    YAZ_CHECK(test_render(
        "xml; base64=/my/text()", 0,
        "<?xml version=\"1.0\" encoding=\"ISO-8859-1\"?>"
        "<my a=\"\xe5\">PNCWLz4=</my>",
        "<?xml version=\"1.0\"?>\n<my a=\"&#xE5;\"><\xd0\x96/></my>\n"));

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

