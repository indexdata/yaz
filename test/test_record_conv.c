/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <yaz/record_conv.h>
#include <yaz/test.h>
#include <yaz/wrbuf.h>
#include <stdlib.h>
#include <string.h>
#include <yaz/log.h>
#include <yaz/proto.h>
#include <yaz/prt-ext.h>
#include <yaz/oid_db.h>
#if YAZ_HAVE_XML2

#include <libxml/parser.h>
#include <libxml/tree.h>

#if YAZ_HAVE_XSLT
#include <libxslt/xslt.h>
#endif

#include <yaz/xml_util.h>

yaz_record_conv_t conv_configure(const char *xmlstring, WRBUF w)
{
    xmlDocPtr doc = yaz_xml_parse_memory(xmlstring, strlen(xmlstring));
    if (!doc)
    {
        wrbuf_printf(w, "xmlParseMemory");
        return 0;
    }
    else
    {
        xmlNodePtr ptr = xmlDocGetRootElement(doc);
        yaz_record_conv_t p = yaz_record_conv_create();

        if (p)
        {
            const char *srcdir = getenv("srcdir");
            if (srcdir)
                yaz_record_conv_set_path(p, srcdir);
        }
        if (!ptr)
        {
            wrbuf_printf(w, "xmlDocGetRootElement");
            yaz_record_conv_destroy(p);
            p = 0;
        }
        else if (!p)
        {
            wrbuf_printf(w, "yaz_record_conv_create");
        }
        else
        {


            int r = yaz_record_conv_configure(p, ptr);

            if (r)
            {
                wrbuf_puts(w, yaz_record_conv_get_error(p));
                yaz_record_conv_destroy(p);
                p = 0;
            }
        }
        xmlFreeDoc(doc);
        return p;
    }
}

int conv_configure_test(const char *xmlstring, const char *expect_error,
                        yaz_record_conv_t *pt)
{
    WRBUF w = wrbuf_alloc();
    int ret;

    yaz_record_conv_t p = conv_configure(xmlstring, w);

    if (!p)
    {
        if (expect_error && !strcmp(wrbuf_cstr(w), expect_error))
            ret = 1;
        else
        {
            ret = 0;
            printf("%s\n", wrbuf_cstr(w));
        }
    }
    else
    {
        if (expect_error)
            ret = 0;
        else
            ret = 1;
    }

    if (pt)
        *pt = p;
    else
        if (p)
            yaz_record_conv_destroy(p);

    wrbuf_destroy(w);
    return ret;
}

static void tst_configure(void)
{



    YAZ_CHECK(conv_configure_test("<bad", "xmlParseMemory", 0));


    YAZ_CHECK(conv_configure_test("<backend syntax='usmarc' name='F'>"
                                  "<bad/></backend>",
                                  "Element <backend>: "
                                  "unsupported element <bad>", 0));

#if YAZ_HAVE_XSLT
    YAZ_CHECK(conv_configure_test("<backend syntax='usmarc' name='F'>"
                                  "<xslt stylesheet=\"test_record_conv.xsl\"/>"
                                  "<marc"
                                  " inputcharset=\"marc-8\""
                                  " outputcharset=\"marc-8\""
                                  "/>"
                                  "</backend>",
                                  "Element <marc>: attribute 'inputformat' "
                                  "required", 0));
    YAZ_CHECK(conv_configure_test("<backend syntax='usmarc' name='F'>"
                                  "<xslt/>"
                                  "</backend>",
                                  "Element <xslt>: attribute 'stylesheet' "
                                  "expected", 0));
#endif
#if YAZ_HAVE_XSLT
    const char *xslt_error = 0;
#else
    const char *xslt_error = "Element <backend>: unsupported element <xslt>";
#endif
    YAZ_CHECK(conv_configure_test("<backend syntax='usmarc' name='F'>"
                                  "<marc"
                                  " inputcharset=\"utf-8\""
                                  " outputcharset=\"marc-8\""
                                  " inputformat=\"xml\""
                                  " outputformat=\"marc\""
                                  "/>"
                                  "<xslt stylesheet=\"test_record_conv.xsl\"/>"
                                  "</backend>",
                                  xslt_error, 0));
}

static int conv_convert_test(yaz_record_conv_t p,
                             const char *input_record,
                             const char *output_expect_record)
{
    int ret = 0;
    if (!p)
    {
        YAZ_CHECK(ret);
    }
    else
    {
        WRBUF output_record = wrbuf_alloc();
        int r = yaz_record_conv_record(p, input_record, strlen(input_record),
                                       output_record);
        if (r)
        {
            if (output_expect_record)
            {
                printf("yaz_record_conv error=%s\n",
                       yaz_record_conv_get_error(p));
                ret = 0;
            }
            else
                ret = 1;
        }
        else
        {
            if (!output_expect_record)
            {
                ret = 0;
            }
            else if (strcmp(output_expect_record, wrbuf_cstr(output_record)))
            {
                ret = 0;
                printf("got-output_record len=%ld: %s\n",
                       (long) wrbuf_len(output_record),
                       wrbuf_cstr(output_record));
                printf("output_expect_record len=%ld %s\n",
                       (long) strlen(output_expect_record),
                       output_expect_record);
            }
            else
            {
                ret = 1;
            }
        }
        wrbuf_destroy(output_record);
    }
    return ret;
}

static int conv_convert_test_iter(yaz_record_conv_t p,
                                  const char *input_record,
                                  const char *output_expect_record,
                                  int num_iter)
{
    int ret;
    for (int i = 0; i < num_iter; i++)
    {
        ret = conv_convert_test(p, input_record, output_expect_record);
        if (!ret)
            break;
    }
    return ret;
}

static void tst_convert1(void)
{
    yaz_record_conv_t p = 0;
    const char *marcxml_rec =
        "<record xmlns=\"http://www.loc.gov/MARC21/slim\">\n"
        "  <leader>00080nam a22000498a 4500</leader>\n"
        "  <controlfield tag=\"001\">   11224466 </controlfield>\n"
        "  <datafield tag=\"010\" ind1=\" \" ind2=\" \">\n"
        "    <subfield code=\"a\">   11224466 </subfield>\n"
        "  </datafield>\n"
        "</record>\n";
    const char *tmarcxml_rec =
        "<r xmlns=\"http://www.indexdata.com/MARC21/turboxml\">\n"
        "  <l>00080nam a22000498a 4500</l>\n"
        "  <c001>   11224466 </c001>\n"
        "  <d010 i1=\" \" i2=\" \">\n"
        "    <sa>   11224466 </sa>\n"
        "  </d010>\n"
        "</r>\n";
    const char *iso2709_rec =
        "\x30\x30\x30\x38\x30\x6E\x61\x6D\x20\x61\x32\x32\x30\x30\x30\x34"
        "\x39\x38\x61\x20\x34\x35\x30\x30\x30\x30\x31\x30\x30\x31\x33\x30"
        "\x30\x30\x30\x30\x30\x31\x30\x30\x30\x31\x37\x30\x30\x30\x31\x33"
        "\x1E\x20\x20\x20\x31\x31\x32\x32\x34\x34\x36\x36\x20\x1E\x20\x20"
        "\x1F\x61\x20\x20\x20\x31\x31\x32\x32\x34\x34\x36\x36\x20\x1E\x1D";

    const char *solrmarc_rec =
        "\x30\x30\x30\x38\x30\x6E\x61\x6D\x20\x61\x32\x32\x30\x30\x30\x34"
        "\x39\x38\x61\x20\x34\x35\x30\x30\x30\x30\x31\x30\x30\x31\x33\x30"
        "\x30\x30\x30\x30\x30\x31\x30\x30\x30\x31\x37\x30\x30\x30\x31\x33"
        "#30;\x20\x20\x20\x31\x31\x32\x32\x34\x34\x36\x36\x20#30;\x20\x20"
        "#31;\x61\x20\x20\x20\x31\x31\x32\x32\x34\x34\x36\x36\x20#30;#29;";
    const char *raw_rec = /* raw is xml-string of marcxml_rec */
        "<raw>&lt;record xmlns=\"http://www.loc.gov/MARC21/slim\">\n"
        "  &lt;leader>00080nam a22000498a 4500&lt;/leader>\n"
        "  &lt;controlfield tag=\"001\">   11224466 &lt;/controlfield>\n"
        "  &lt;datafield tag=\"010\" ind1=\" \" ind2=\" \">\n"
        "    &lt;subfield code=\"a\">   11224466 &lt;/subfield>\n"
        "  &lt;/datafield>\n"
        "&lt;/record>\n</raw>\n";

    YAZ_CHECK(conv_configure_test("<backend>"
                                  "<marc"
                                  " inputcharset=\"utf-8\""
                                  " outputcharset=\"marc-8\""
                                  " inputformat=\"xml\""
                                  " outputformat=\"marc\""
                                  "/>"
                                  "</backend>",
                                  0, &p));
    YAZ_CHECK(conv_convert_test(p, marcxml_rec, iso2709_rec));
    YAZ_CHECK(conv_convert_test(p, tmarcxml_rec, iso2709_rec));
    yaz_record_conv_destroy(p);

    YAZ_CHECK(conv_configure_test("<backend>"
                                  "<marc"
                                  " outputcharset=\"utf-8\""
                                  " inputcharset=\"marc-8\""
                                  " outputformat=\"marcxml\""
                                  " inputformat=\"marc\""
                                  "/>"
                                  "</backend>",
                                  0, &p));
    YAZ_CHECK(conv_convert_test(p, iso2709_rec, marcxml_rec));
    yaz_record_conv_destroy(p);

    YAZ_CHECK(conv_configure_test("<backend>"
                                  "<solrmarc/>"
                                  "<marc"
                                  " outputcharset=\"utf-8\""
                                  " inputcharset=\"marc-8\""
                                  " outputformat=\"marcxml\""
                                  " inputformat=\"marc\""
                                  "/>"
                                  "</backend>",
                                  0, &p));
    YAZ_CHECK(conv_convert_test(p, solrmarc_rec, marcxml_rec));
    yaz_record_conv_destroy(p);

    /* a short record ending in '#' is copied as is, whatever lies after it */
    YAZ_CHECK(conv_configure_test("<backend><solrmarc/></backend>", 0, &p));
    if (p)
    {
        WRBUF w = wrbuf_alloc();

        wrbuf_puts(w, "#65;");
        wrbuf_rewind(w);
        YAZ_CHECK_EQ(yaz_record_conv_record(p, "#", 1, w), 0);
        YAZ_CHECK(!strcmp(wrbuf_cstr(w), "#"));

        wrbuf_rewind(w);
        wrbuf_puts(w, "x#65;");
        wrbuf_rewind(w);
        YAZ_CHECK_EQ(yaz_record_conv_record(p, "x#", 2, w), 0);
        YAZ_CHECK(!strcmp(wrbuf_cstr(w), "x#"));
        wrbuf_destroy(w);

        YAZ_CHECK(conv_convert_test(p, "#65;", "A"));
        yaz_record_conv_destroy(p);
    }

    YAZ_CHECK(conv_configure_test("<backend>"
                                  "<xslt stylesheet=\"test_record_conv.xsl\"/>"
                                  "<xslt stylesheet=\"test_record_conv.xsl\"/>"
                                  "<marc"
                                  " inputcharset=\"utf-8\""
                                  " outputcharset=\"marc-8\""
                                  " inputformat=\"xml\""
                                  " outputformat=\"marc\""
                                  "/>"
                                  "<marc"
                                  " outputcharset=\"utf-8\""
                                  " inputcharset=\"marc-8\""
                                  " outputformat=\"marcxml\""
                                  " inputformat=\"marc\""
                                  "/>"
                                  "</backend>",
                                  0, &p));
    YAZ_CHECK(conv_convert_test(p, marcxml_rec, marcxml_rec));
    yaz_record_conv_destroy(p);


    YAZ_CHECK(conv_configure_test("<backend>"
                                  "<xslt stylesheet=\"test_record_conv.xsl\"/>"
                                  "<xslt stylesheet=\"test_record_conv.xsl\"/>"
                                  "<marc"
                                  " outputcharset=\"marc-8\""
                                  " inputformat=\"xml\""
                                  " outputformat=\"marc\""
                                  "/>"
                                  "<marc"
                                  " inputcharset=\"marc-8\""
                                  " outputformat=\"marcxml\""
                                  " inputformat=\"marc\""
                                  "/>"
                                  "</backend>",
                                  0, &p));
    YAZ_CHECK(conv_convert_test(p, marcxml_rec, marcxml_rec));
    yaz_record_conv_destroy(p);

    YAZ_CHECK(conv_configure_test("<backend>"
                                  "<select path=\"/raw\"/>"
                                  "</backend>",
                                  0, &p));
    YAZ_CHECK(conv_convert_test(p, raw_rec, marcxml_rec));
    YAZ_CHECK(conv_convert_test(p, "<raw>a<b/>c<b>x</b>d</raw>", "acd"));
    yaz_record_conv_destroy(p);

    /* each selected text node once; not with its following siblings */
    YAZ_CHECK(conv_configure_test("<backend>"
                                  "<select path=\"/raw/text()\"/>"
                                  "</backend>",
                                  0, &p));
    YAZ_CHECK(conv_convert_test(p, raw_rec, marcxml_rec));
    YAZ_CHECK(conv_convert_test(p, "<raw>a<b/>c<b>x</b>d</raw>", "acd"));
    yaz_record_conv_destroy(p);
}

static void tst_convert_mods(void)
{
    yaz_record_conv_t p = 0;
    const char *marcxml_rec =
        "<record xmlns=\"http://www.loc.gov/MARC21/slim\">"
        "<controlfield tag=\"001\">id1</controlfield>"
        "<controlfield tag=\"001\">id2</controlfield>"
        "<controlfield tag=\"003\">source</controlfield>"
        "<datafield tag=\"050\" ind1=\"0\" ind2=\"0\">"
        "<subfield code=\"a\">class</subfield>"
        "<subfield code=\"b\">item1</subfield>"
        "<subfield code=\"b\">item2</subfield>"
        "<subfield code=\"a\">alt</subfield>"
        "</datafield>"
        "<datafield tag=\"240\" ind1=\"0\" ind2=\"0\">"
        "<subfield code=\"a\">a</subfield>"
        "<subfield code=\"n\">n1</subfield>"
        "<subfield code=\"f\">f</subfield>"
        "<subfield code=\"n\">n2</subfield>"
        "<subfield code=\"k\">k</subfield>"
        "</datafield>"
        "<datafield tag=\"245\" ind1=\"0\" ind2=\"0\">"
        "<subfield code=\"a\">a. title.:,;/ ./</subfield>"
        "</datafield>"
        "<datafield tag=\"711\" ind1=\"0\" ind2=\"0\">"
        "<subfield code=\"n\">n3</subfield>"
        "<subfield code=\"g\">g1</subfield>"
        "<subfield code=\"t\">t</subfield>"
        "<subfield code=\"g\">g2</subfield>"
        "<subfield code=\"n\">n4</subfield>"
        "</datafield>"
        "</record>";
    WRBUF w = wrbuf_alloc();

    YAZ_CHECK(conv_configure_test("<backend>"
                                  "<xslt stylesheet="
                                  "\"../etc/MARC21slim2MODS.xsl\"/>"
                                  "</backend>",
                                  0, &p));
    if (p)
    {
        YAZ_CHECK(!yaz_record_conv_record(p, marcxml_rec,
                                          strlen(marcxml_rec), w));
        /* a second 050 $b or 001 does not copy 050 $a or 003 again */
        YAZ_CHECK(strstr(wrbuf_cstr(w), ">class item1<"));
        YAZ_CHECK(!strstr(wrbuf_cstr(w), ">class item2<"));
        YAZ_CHECK(strstr(wrbuf_cstr(w), ">alt<"));
        YAZ_CHECK(strstr(wrbuf_cstr(w), "\"source\">id1<"));
        YAZ_CHECK(!strstr(wrbuf_cstr(w), "\"source\">id2<"));
        /* subfields picked by where they stand relative to $n and $t */
        YAZ_CHECK(strstr(wrbuf_cstr(w), "<title>a f</title>"));
        YAZ_CHECK(strstr(wrbuf_cstr(w), "<partNumber>n1 f n2 k<"));
        YAZ_CHECK(strstr(wrbuf_cstr(w), "<title>t g2</title>"));
        YAZ_CHECK(strstr(wrbuf_cstr(w), "<namePart>n3 g1</namePart>"));
        YAZ_CHECK(!strstr(wrbuf_cstr(w), "<partNumber>n3<"));
        YAZ_CHECK(strstr(wrbuf_cstr(w), "<partNumber>n4<"));
        /* only the punctuation at the end is removed */
        YAZ_CHECK(strstr(wrbuf_cstr(w), "<title>a. title</title>"));
        yaz_record_conv_destroy(p);
    }
    wrbuf_destroy(w);
}

static void tst_convert2(void)
{
    yaz_record_conv_t p = 0;
    const char *marcxml_rec =
        "<record xmlns=\"http://www.loc.gov/MARC21/slim\">\n"
        "  <leader>00080nam a22000498a 4500</leader>\n"
        "  <controlfield tag=\"001\">   11224466 </controlfield>\n"
        "  <datafield tag=\"010\" ind1=\" \" ind2=\" \">\n"
        "    <subfield code=\"a\">k&#xf8;benhavn</subfield>\n"
        "  </datafield>\n"
        "</record>\n";
    const char *iso2709_rec =
        "\x30\x30\x30\x37\x37\x6E\x61\x6D\x20\x61\x32\x32\x30\x30\x30\x34"
        "\x39\x38\x61\x20\x34\x35\x30\x30\x30\x30\x31\x30\x30\x31\x33\x30"
        "\x30\x30\x30\x30\x30\x31\x30\x30\x30\x31\x34\x30\x30\x30\x31\x33"
        "\x1E\x20\x20\x20\x31\x31\x32\x32\x34\x34\x36\x36\x20\x1E\x20\x20"
        "\x1F\x61\x6b\xb2\x62\x65\x6e\x68\x61\x76\x6e\x1E\x1D";

    YAZ_CHECK(conv_configure_test("<backend>"
                                  "<marc"
                                  " inputcharset=\"utf-8\""
                                  " outputcharset=\"marc-8\""
                                  " inputformat=\"xml\""
                                  " outputformat=\"marc\""
                                  "/>"
                                  "</backend>",
                                  0, &p));
    YAZ_CHECK(conv_convert_test_iter(p, marcxml_rec, iso2709_rec, 100));
    yaz_record_conv_destroy(p);
}

static void tst_convert3(void)
{
    NMEM nmem = nmem_create();
    int ret;
    yaz_record_conv_t p = 0;

    const char *iso2709_rec =
        "\x30\x30\x30\x37\x37\x6E\x61\x6D\x20\x20\x32\x32\x30\x30\x30\x34"
        "\x39\x38\x61\x20\x34\x35\x30\x30\x30\x30\x31\x30\x30\x31\x33\x30"
        "\x30\x30\x30\x30\x30\x31\x30\x30\x30\x31\x34\x30\x30\x30\x31\x33"
        "\x1E\x20\x20\x20\x31\x31\x32\x32\x34\x34\x36\x36\x20\x1E\x20\x20"
        "\x1F\x61\x6b\xb2\x62\x65\x6e\x68\x61\x76\x6e\x1E\x1D";

    const char *opacxml_rec =
        "<opacRecord>\n"
        "  <bibliographicRecord>\n"
        "<record xmlns=\"http://www.loc.gov/MARC21/slim\">\n"
        "  <leader>00077nam a22000498a 4500</leader>\n"
        "  <controlfield tag=\"001\">   11224466 </controlfield>\n"
        "  <datafield tag=\"010\" ind1=\" \" ind2=\" \">\n"
        "    <subfield code=\"a\">k" "\xc3" "\xb8" /* oslash in UTF_8 */
        "benhavn</subfield>\n"
        "  </datafield>\n"
        "</record>\n"
        "  </bibliographicRecord>\n"
        "<holdings>\n"
        " <holding>\n"
        "  <typeOfRecord>u</typeOfRecord>\n"
        "  <encodingLevel>U</encodingLevel>\n"
        "  <receiptAcqStatus>0</receiptAcqStatus>\n"
        "  <dateOfReport>000000</dateOfReport>\n"
        "  <nucCode>s-FM/GC</nucCode>\n"
        "  <localLocation>Main or Science/Business Reading Rms - STORED OFFSITE</localLocation>\n"
        "  <callNumber>MLCM 89/00602 (N)</callNumber>\n"
        "  <shelvingData>FT MEADE</shelvingData>\n"
        "  <copyNumber>Copy 1</copyNumber>\n"
        "  <volumes>\n"
        "   <volume>\n"
        "    <enumeration>1</enumeration>\n"
        "    <chronology>2</chronology>\n"
        "    <enumAndChron>3</enumAndChron>\n"
        "   </volume>\n"
        "   <volume>\n"
        "    <enumeration>1</enumeration>\n"
        "    <chronology>2</chronology>\n"
        "    <enumAndChron>3</enumAndChron>\n"
        "   </volume>\n"
        "  </volumes>\n"
        "  <circulations>\n"
        "   <circulation>\n"
        "    <availableNow value=\"1\"/>\n"
        "    <availabilityDate>20130129</availabilityDate>\n"
        "    <itemId>1226176</itemId>\n"
        "    <renewable value=\"0\"/>\n"
        "    <onHold value=\"0\"/>\n"
        "   </circulation>\n"
        "  </circulations>\n"
        " </holding>\n"
        "</holdings>\n"
        "</opacRecord>\n";

    Z_OPACRecord *z_opac = nmem_malloc(nmem, sizeof(*z_opac));
    Z_HoldingsAndCircData *h;

    z_opac->bibliographicRecord =
        z_ext_record_oid_nmem(nmem, yaz_oid_recsyn_usmarc,
                              iso2709_rec, (int) strlen(iso2709_rec));
    z_opac->num_holdingsData = 1;
    z_opac->holdingsData = (Z_HoldingsRecord **)
        nmem_malloc(nmem, sizeof(Z_HoldingsRecord *) * 1);
    z_opac->holdingsData[0] = (Z_HoldingsRecord *)
        nmem_malloc(nmem, sizeof(Z_HoldingsRecord));
    z_opac->holdingsData[0]->which = Z_HoldingsRecord_holdingsAndCirc;
    h = z_opac->holdingsData[0]->u.holdingsAndCirc = (Z_HoldingsAndCircData *)
         nmem_malloc(nmem, sizeof(*h));
    h->typeOfRecord = nmem_strdup(nmem, "u");
    h->encodingLevel = nmem_strdup(nmem, "U");
    h->format = 0;
    h->receiptAcqStatus = nmem_strdup(nmem, "0");
    h->generalRetention = 0;
    h->completeness = 0;
    h->dateOfReport = nmem_strdup(nmem, "000000");
    h->nucCode = nmem_strdup(nmem, "s-FM/GC");
    h->localLocation = nmem_strdup(nmem,
                                   "Main or Science/Business Reading "
                                   "Rms - STORED OFFSITE");
    h->shelvingLocation = 0;
    h->callNumber = nmem_strdup(nmem, "MLCM 89/00602 (N)");
    h->shelvingData = nmem_strdup(nmem, "FT MEADE");
    h->copyNumber = nmem_strdup(nmem, "Copy 1");
    h->publicNote = 0;
    h->reproductionNote = 0;
    h->termsUseRepro = 0;
    h->enumAndChron = 0;
    h->num_volumes = 2;
    h->volumes = 0;

    h->volumes = (Z_Volume **)
        nmem_malloc(nmem, 2 * sizeof(Z_Volume *));

    h->volumes[0] = (Z_Volume *)
        nmem_malloc(nmem, sizeof(Z_Volume));
    h->volumes[1] = h->volumes[0];

    h->volumes[0]->enumeration = nmem_strdup(nmem, "1");
    h->volumes[0]->chronology = nmem_strdup(nmem, "2");
    h->volumes[0]->enumAndChron = nmem_strdup(nmem, "3");

    h->num_circulationData = 1;
    h->circulationData = (Z_CircRecord **)
        nmem_malloc(nmem, 1 * sizeof(Z_CircRecord *));
    Z_CircRecord *circ = h->circulationData[0] =
        (Z_CircRecord *) nmem_malloc(nmem, sizeof(Z_CircRecord));
    circ->availableNow = nmem_booldup(nmem, 1);
    circ->availablityDate = nmem_strdup(nmem, "20130129");
    circ->availableThru = 0;
    circ->restrictions = 0;
    circ->itemId = nmem_strdup(nmem, "1226176");
    circ->renewable = nmem_booldup(nmem, 0);
    circ->onHold = nmem_booldup(nmem, 0);
    circ->enumAndChron = 0;
    circ->midspine = 0;
    circ->temporaryLocation = 0;

    YAZ_CHECK(conv_configure_test("<backend>"
                                  "<marc"
                                  " inputcharset=\"marc-8\""
                                  " outputcharset=\"utf-8\""
                                  " inputformat=\"marc\""
                                  " outputformat=\"marcxml\""
                                  "/>"
                                  "</backend>",
                                  0, &p));

    if (p)
    {
        WRBUF output_record = wrbuf_alloc();
        ret = yaz_record_conv_opac_record(p, z_opac, output_record);
        YAZ_CHECK(ret == 0);
        if (ret == 0)
        {
            ret = strcmp(wrbuf_cstr(output_record), opacxml_rec);
            YAZ_CHECK(ret == 0);
            if (ret)
            {
                printf("got-output_record len=%ld: %s\n",
                       (long) wrbuf_len(output_record),
                       wrbuf_cstr(output_record));
                printf("output_expect_record len=%ld %s\n",
                       (long) strlen(opacxml_rec),
                       opacxml_rec);
            }
        }
        yaz_record_conv_destroy(p);
        wrbuf_destroy(output_record);
    }
    {
        Z_OPACRecord *opac = 0;
        yaz_marc_t mt =  yaz_marc_create();
        ret = yaz_xml_to_opac(mt, opacxml_rec, strlen(opacxml_rec),
                              &opac, 0 /* iconv */, nmem, 0);
        YAZ_CHECK(ret);
        YAZ_CHECK(opac);

        if (opac)
        {
            WRBUF output_record = wrbuf_alloc();

            yaz_marc_xml(mt, YAZ_MARC_MARCXML);
            yaz_opac_decode_wrbuf(mt, opac, output_record);

            /* change MARC size to 00077 from 00078, due to
               encoding of the aring (two bytes in UTF-8) */
            char *p = strstr(wrbuf_buf(output_record), "00078");
            YAZ_CHECK(p);
            if (p)
                p[4] = '7';

            ret = strcmp(wrbuf_cstr(output_record), opacxml_rec);
            YAZ_CHECK(ret == 0);
            if (ret)
            {
                printf("got-output_record len=%ld: %s\n",
                       (long) wrbuf_len(output_record),
                       wrbuf_cstr(output_record));
                printf("output_expect_record len=%ld %s\n",
                       (long) strlen(opacxml_rec),
                       opacxml_rec);
            }
            wrbuf_destroy(output_record);
        }
        yaz_marc_destroy(mt);
    }
    nmem_destroy(nmem);
}

static void tst_convert4(void)
{
    NMEM nmem = nmem_create();

    const char *opacxml_rec =
        "<opacRecord>\n"
        "  <bibliographicRecord>\n"
        "<record xmlns=\"http://www.loc.gov/MARC21/slim\">\n"
        "  <leader>00077nam a22000498a 4500</leader>\n"
        "  <controlfield tag=\"001\">   11224466 </controlfield>\n"
        "  <datafield tag=\"010\" ind1=\" \" ind2=\" \">\n"
        "    <subfield code=\"a\">k" "\xc3" "\xb8" /* oslash in UTF_8 */
        "benhavn</subfield>\n"
        "  </datafield>\n"
        "</record>\n"
        "  </bibliographicRecord>\n"
        "  <holdings>\n"
        "   <holding>\n"
        "    <shelvingLocation>Sprague Library hidden basement</shelvingLocation>\n"
        "    <callNumber>E98.L7L44 1976 </callNumber>\n"
        "    <volumes/>\n"
        "   </holding>\n"
        "  </holdings>\n"
        " </opacRecord>\n"
        ;

    Z_OPACRecord *opac = 0;
    yaz_marc_t mt =  yaz_marc_create();
    int ret = yaz_xml_to_opac(mt, opacxml_rec, strlen(opacxml_rec), &opac,
                              0 /* iconv */, nmem, 0);
    YAZ_CHECK(ret);
    YAZ_CHECK(opac);
    {
        /* iconv handle of mt must be left as it was, so that cd can be
           closed after the call */
        yaz_iconv_t mt_cd = yaz_iconv_open("ISO-8859-1", "UTF-8");
        yaz_iconv_t cd = yaz_iconv_open("ISO-8859-1", "UTF-8");

        yaz_marc_iconv(mt, mt_cd);
        opac = 0;
        ret = yaz_xml_to_opac(mt, opacxml_rec, strlen(opacxml_rec),
                              &opac, cd, nmem, 0);
        YAZ_CHECK(ret);
        YAZ_CHECK(opac);
        YAZ_CHECK(yaz_marc_get_iconv(mt) == mt_cd);

        /* not an OPAC record */
        ret = yaz_xml_to_opac(mt, "<record/>", 9, &opac, cd, nmem, 0);
        YAZ_CHECK(ret == 0);
        YAZ_CHECK(yaz_marc_get_iconv(mt) == mt_cd);
        yaz_iconv_close(cd);
        yaz_iconv_close(mt_cd);
    }
    yaz_marc_destroy(mt);
    nmem_destroy(nmem);
}

/* the re-entrant functions return the error in the WRBUF given and leave
   the handle alone */
static void tst_convert_r(void)
{
    yaz_record_conv_t p = 0;

    YAZ_CHECK(conv_configure_test("<backend>"
                                  "<marc"
                                  " inputformat=\"xml\""
                                  " outputformat=\"marcxchange\""
                                  " outputcharset=\"utf-8\""
                                  "/>"
                                  "</backend>",
                                  0, &p));
    if (p)
    {
        const char *bad_rec = "<record><leader>";
        WRBUF output_record = wrbuf_alloc();
        WRBUF wr_error = wrbuf_alloc();
        int ret = yaz_record_conv_record_r(p, bad_rec, strlen(bad_rec),
                                           output_record, wr_error);
        YAZ_CHECK(ret == -1);
        YAZ_CHECK(!strcmp(wrbuf_cstr(wr_error), "xmlParseMemory failed"));
        YAZ_CHECK(!strcmp(yaz_record_conv_get_error(p), ""));

        wrbuf_rewind(output_record);
        ret = yaz_record_conv_record(p, bad_rec, strlen(bad_rec),
                                     output_record);
        YAZ_CHECK(ret == -1);
        YAZ_CHECK(!strcmp(yaz_record_conv_get_error(p),
                          "xmlParseMemory failed"));
        wrbuf_destroy(wr_error);
        wrbuf_destroy(output_record);
        yaz_record_conv_destroy(p);
    }

    YAZ_CHECK(conv_configure_test("<backend><solrmarc/></backend>", 0, &p));
    if (p)
    {
        Z_OPACRecord z_opac;
        WRBUF output_record = wrbuf_alloc();
        WRBUF wr_error = wrbuf_alloc();
        int ret;

        memset(&z_opac, 0, sizeof(z_opac));
        ret = yaz_record_conv_opac_record_r(p, &z_opac, output_record,
                                            wr_error);
        YAZ_CHECK(ret == -1);
        YAZ_CHECK(!strcmp(wrbuf_cstr(wr_error),
                          "Expecting MARC rule as first rule for OPAC"));
        YAZ_CHECK(!strcmp(yaz_record_conv_get_error(p), ""));

        /* error string is for last error only */
        ret = yaz_record_conv_opac_record(p, &z_opac, output_record);
        YAZ_CHECK(ret == -1);
        ret = yaz_record_conv_opac_record(p, &z_opac, output_record);
        YAZ_CHECK(ret == -1);
        YAZ_CHECK(!strcmp(yaz_record_conv_get_error(p),
                          "Expecting MARC rule as first rule for OPAC"));
        wrbuf_destroy(wr_error);
        wrbuf_destroy(output_record);
        yaz_record_conv_destroy(p);
    }
}

/* MARC part of OPAC record that is not XML must be XML quoted */
static void tst_convert5(void)
{
    NMEM nmem = nmem_create();
    int ret;

    const char *opacxml_rec =
        "<opacRecord>\n"
        "  <bibliographicRecord>\n"
        "<record xmlns=\"http://www.loc.gov/MARC21/slim\">\n"
        "  <leader>00077nam a22000498a 4500</leader>\n"
        "  <datafield tag=\"245\" ind1=\" \" ind2=\" \">\n"
        "    <subfield code=\"a\">a &amp; b&lt;/bibliographicRecord&gt;"
        "</subfield>\n"
        "  </datafield>\n"
        "</record>\n"
        "  </bibliographicRecord>\n"
        "  <holdings>\n"
        "   <holding>\n"
        "    <callNumber>E98.L7L44 1976 </callNumber>\n"
        "   </holding>\n"
        "  </holdings>\n"
        " </opacRecord>\n"
        ;
    const char *quoted = "a &amp; b&lt;/bibliographicRecord&gt;";
    int modes[] = { YAZ_MARC_LINE, YAZ_MARC_JSON, YAZ_MARC_MARCXML,
                    YAZ_MARC_TURBOMARC, YAZ_MARC_XCHANGE };
    size_t i;
    Z_OPACRecord *opac = 0;
    yaz_marc_t mt =  yaz_marc_create();
    ret = yaz_xml_to_opac(mt, opacxml_rec, strlen(opacxml_rec),
                          &opac, 0 /* iconv */, nmem, 0);
    YAZ_CHECK(ret);
    YAZ_CHECK(opac);
    YAZ_CHECK(opac && opac->num_holdingsData == 1);
    if (opac && opac->num_holdingsData == 1)
    {
        WRBUF w = wrbuf_alloc();

        /* same MARC record as holdings record */
        opac->holdingsData[0]->which = Z_HoldingsRecord_marcHoldingsRecord;
        opac->holdingsData[0]->u.marcHoldingsRecord =
            opac->bibliographicRecord;
        for (i = 0; i < sizeof(modes)/sizeof(*modes); i++)
        {
            const char *cp;
            xmlDocPtr doc;

            yaz_marc_xml(mt, modes[i]);
            YAZ_CHECK_EQ(yaz_marc_get_xml(mt), modes[i]);
            wrbuf_rewind(w);
            yaz_opac_decode_wrbuf(mt, opac, w);

            /* the end tag written by us and no other */
            cp = strstr(wrbuf_cstr(w), "</bibliographicRecord>");
            YAZ_CHECK(cp && !strstr(cp + 1, "</bibliographicRecord>"));
            /* quoted in bibliographicRecord and marcHoldingsRecord */
            cp = strstr(wrbuf_cstr(w), quoted);
            YAZ_CHECK(cp && cp < strstr(wrbuf_cstr(w), "<holdings>"));
            YAZ_CHECK(cp && strstr(cp + 1, quoted));

            doc = yaz_xml_parse_memory(wrbuf_buf(w), wrbuf_len(w));
            YAZ_CHECK(doc);
            if (doc)
                xmlFreeDoc(doc);
        }
        /* the danmarc encoder holds back the last character of a string */
        {
            yaz_iconv_t cd = yaz_iconv_open("danmarc", "utf-8");
            static char name[] = "AT&T<";

            YAZ_CHECK(cd);
            if (cd)
            {
                opac->holdingsData[0]->which =
                    Z_HoldingsRecord_holdingsAndCirc;
                opac->holdingsData[0]->u.holdingsAndCirc =
                    (Z_HoldingsAndCircData *) nmem_malloc(
                        nmem, sizeof(Z_HoldingsAndCircData));
                memset(opac->holdingsData[0]->u.holdingsAndCirc, 0,
                       sizeof(Z_HoldingsAndCircData));
                opac->holdingsData[0]->u.holdingsAndCirc->nucCode = name;
                opac->holdingsData[0]->u.holdingsAndCirc->localLocation = name;
                yaz_marc_xml(mt, YAZ_MARC_MARCXML);
                yaz_marc_iconv(mt, cd);
                wrbuf_rewind(w);
                yaz_opac_decode_wrbuf(mt, opac, w);
                YAZ_CHECK(strstr(wrbuf_cstr(w),
                                 "<nucCode>AT&amp;T&lt;</nucCode>"));
                YAZ_CHECK(strstr(wrbuf_cstr(w), "<localLocation>AT&amp;T&lt;"
                                 "</localLocation>"));
                yaz_marc_iconv(mt, 0);
                yaz_iconv_close(cd);
            }
        }
        /* ISO2709 is binary and not quoted */
        yaz_marc_xml(mt, YAZ_MARC_ISO2709);
        wrbuf_rewind(w);
        yaz_opac_decode_wrbuf(mt, opac, w);
        YAZ_CHECK(strstr(wrbuf_cstr(w),
                         "\037aa & b</bibliographicRecord>\036"));
        wrbuf_destroy(w);
    }
    yaz_marc_destroy(mt);
    nmem_destroy(nmem);
}

static WRBUF log_text;

static void log_handler(int level, const char *msg, void *info)
{
    wrbuf_puts(log_text, msg);
    wrbuf_puts(log_text, "|");
}

/* An error message may quote the document. It must stay on one line. */
static void tst_error_log(void)
{
    const char *xml = "<a xmlns:x=\"%&#10;FORGED&#13;LINE\"/>";
    xmlDocPtr doc;

    log_text = wrbuf_alloc();
    yaz_log_xml_errors(0, YLOG_WARN);
    yaz_log_set_handler(log_handler, 0);
    doc = yaz_xml_parse_memory(xml, strlen(xml));
    yaz_log_set_handler(0, 0);
    yaz_log_xml_errors(0, 0 /* disable log */);
    xmlFreeDoc(doc);

    YAZ_CHECK(strstr(wrbuf_cstr(log_text), "FORGED"));
    YAZ_CHECK(!strpbrk(wrbuf_cstr(log_text), "\r\n"));
    wrbuf_destroy(log_text);
}

static void write_xsl(const char *filename, const char *body)
{
    FILE *f = fopen(filename, "w");
    YAZ_CHECK(f != 0);
    if (!f)
        return;
    fprintf(f, "<xsl:stylesheet version=\"1.0\""
            " xmlns:xsl=\"http://www.w3.org/1999/XSL/Transform\">"
            "%s</xsl:stylesheet>", body);
    fclose(f);
}

/* each record compiles the stylesheet anew, so an import can go missing
   once configure has succeeded. Run with valgrind or ASan to see leaks */
static void tst_xslt_import(void)
{
    const char *conf =
        "<backend><xslt stylesheet=\"test_record_conv1.tmp\"/></backend>";
    xmlDocPtr doc = yaz_xml_parse_memory(conf, strlen(conf));
    yaz_record_conv_t p = yaz_record_conv_create();

    write_xsl("test_record_conv1.tmp",
              "<xsl:import href=\"test_record_conv2.tmp\"/>");
    write_xsl("test_record_conv2.tmp",
              "<xsl:output method=\"text\"/>"
              "<xsl:template match=\"/\">b</xsl:template>");

    YAZ_CHECK_EQ(yaz_record_conv_configure(p, xmlDocGetRootElement(doc)), 0);
    YAZ_CHECK(conv_convert_test(p, "<a/>", "b"));

    YAZ_CHECK_EQ(remove("test_record_conv2.tmp"), 0);
    YAZ_CHECK(conv_convert_test(p, "<a/>", 0));
    YAZ_CHECK_EQ(yaz_record_conv_configure(p, xmlDocGetRootElement(doc)), -1);

    YAZ_CHECK_EQ(remove("test_record_conv1.tmp"), 0);
    yaz_record_conv_destroy(p);
    xmlFreeDoc(doc);
}

/* an encoding that can hold the document gives what Libxml2 itself gives */
static void tst_dump_memory(void)
{
    const char *encodings[] = { "ISO-8859-1", "UTF-8", "UTF-16", "US-ASCII" };
    WRBUF w = wrbuf_alloc();
    xmlDocPtr doc;
    size_t i;

    /* a long document where characters of 1, 2, 3 and 4 bytes fall on
       every offset */
    wrbuf_puts(w, "<?xml version='1.0' standalone='yes'?><a><b c='");
    for (i = 0; i < 2000; i++)
        wrbuf_puts(w, "xy\xc3\xa5\xd0\x96\xe2\x82\xac\xf0\x90\x80\x80");
    wrbuf_puts(w, "'/><!--c--><b>\xc3\xa5&amp;\xe2\x82\xac</b></a>");
    doc = yaz_xml_parse_memory(wrbuf_buf(w), wrbuf_len(w));
    YAZ_CHECK(doc);
    for (i = 0; doc && i < sizeof(encodings)/sizeof(*encodings); i++)
    {
        xmlChar *mem, *expect_mem;
        int size, expect_size;

        xmlDocDumpFormatMemoryEnc(doc, &expect_mem, &expect_size,
                                  encodings[i], 1);
        yaz_xml_dump_memory(doc, &mem, &size, encodings[i], 1);
        YAZ_CHECK(mem && expect_mem && size == expect_size &&
                  !memcmp(mem, expect_mem, size));
        xmlFree(expect_mem);
        xmlFree(mem);
    }
    xmlFreeDoc(doc);
    wrbuf_destroy(w);
}

/* frees mem. Returns 1 if it is a document with the text given */
static int dump_has_text(xmlChar *mem, int size, const char *text)
{
    xmlDocPtr doc = mem ? yaz_xml_parse_memory((const char *) mem, size) : 0;
    xmlChar *t = doc ? xmlNodeGetContent(xmlDocGetRootElement(doc)) : 0;
    int ok = xmlStrEqual(t, BAD_CAST text);

    xmlFree(t);
    xmlFreeDoc(doc);
    xmlFree(mem);
    return ok;
}

/* the result has the same text, also for encodings that are not a superset
   of ASCII, have shift states, drop characters without an error or keep a
   character until the next one is known */
static void tst_dump_memory_text(const char *text)
{
    const char *encodings[] = { "LATIN-GREEK", "UTF-7", "ISO-2022-JP",
                                "SHIFT_JIS", "ISO-8859-15", "US-ASCII",
                                "EUC-JISX0213", "BIG5-HKSCS" };
    WRBUF w = wrbuf_alloc();
    xmlDocPtr doc;
    size_t i;

    wrbuf_printf(w, "<?xml version=\"1.0\" encoding=\"UTF-8\"?><a>%s</a>",
                 text);
    doc = yaz_xml_parse_memory(wrbuf_buf(w), wrbuf_len(w));
    YAZ_CHECK(doc);
    for (i = 0; doc && i < sizeof(encodings)/sizeof(*encodings); i++)
    {
        xmlChar *mem;
        int size;

        yaz_xml_dump_memory(doc, &mem, &size, encodings[i], 0);
        YAZ_CHECK(xmlStrEqual(doc->encoding, BAD_CAST "UTF-8"));
        if (mem) /* otherwise encoding is unknown on the platform */
        {
            int ok = dump_has_text(mem, size, text);

            /* In the last two, iconv of FreeBSD and macOS replaces some
               characters. Then Libxml2 itself does not keep the text */
            if (!ok && i >= 6)
            {
                xmlDocDumpFormatMemoryEnc(doc, &mem, &size, encodings[i], 0);
                ok = !dump_has_text(mem, size, text);
            }
            YAZ_CHECK(ok);
        }
    }
    xmlFreeDoc(doc);
    wrbuf_destroy(w);
}

static void tst_rdf_lookup_encoding(void)
{
    /* encodings without ASCII letters, and encodings in which the
       declaration can not be recognized. A name unknown on the platform
       is passed over */
    const char *encodings[] = { "LATIN-GREEK", "KOI-7", "UTF-7",
                                "ISO-2022-KR", "ibm-5348_P100-1997" };
    yaz_record_conv_t p = 0;
    WRBUF rec = wrbuf_alloc();
    WRBUF out = wrbuf_alloc();

    YAZ_CHECK(conv_configure_test("<backend><rdf-lookup>"
                                  "<lookup xpath='/none'><key field='b'/>"
                                  "</lookup></rdf-lookup></backend>",
                                  0, &p));
    YAZ_CHECK(conv_convert_test(
                  p,
                  "<?xml version=\"1.0\" encoding=\"ISO-8859-1\"?>"
                  "<a b=\"&#8364;\"><!--\xe5-->\xe5</a>",
                  "<?xml version=\"1.0\" encoding=\"ISO-8859-1\"?>\n"
                  "<a b=\"&#8364;\"><!--\xe5-->\xe5</a>\n"));
    YAZ_CHECK(conv_convert_test(
                  p, "<a>\xc3\xa5</a>",
                  "<?xml version=\"1.0\"?>\n<a>&#xE5;</a>\n"));
    for (size_t i = 0; p && i < sizeof(encodings)/sizeof(*encodings); i++)
    {
        wrbuf_rewind(rec);
        wrbuf_printf(rec, "<?xml version=\"1.0\" encoding=\"%s\"?>"
                     "<X>1>&#1046;</X>", encodings[i]);
        wrbuf_rewind(out);
        if (!yaz_record_conv_record(p, wrbuf_buf(rec), wrbuf_len(rec), out))
        {
            xmlDocPtr doc = yaz_xml_parse_memory(wrbuf_buf(out),
                                                 wrbuf_len(out));
            xmlChar *text = xmlNodeGetContent(xmlDocGetRootElement(doc));

            YAZ_CHECK(xmlStrEqual(text, BAD_CAST "1>\xd0\x96"));
            xmlFree(text);
            xmlFreeDoc(doc);
        }
    }
    wrbuf_destroy(out);
    wrbuf_destroy(rec);
    yaz_record_conv_destroy(p);
}

static int chop_test(yaz_record_conv_t p, const char *lead,
                     const char *tail, int no_tails, const char *expect)
{
    WRBUF rec = wrbuf_alloc();
    WRBUF out = wrbuf_alloc();
    int i, ret;

    wrbuf_puts(rec, "<record xmlns=\"http://www.loc.gov/MARC21/slim\">"
               "<datafield tag=\"260\" ind1=\" \" ind2=\" \">"
               "<subfield code=\"a\">");
    wrbuf_puts(rec, lead);
    for (i = 0; i < no_tails; i++)
        wrbuf_puts(rec, tail);
    wrbuf_puts(rec, "</subfield></datafield></record>");

    ret = yaz_record_conv_record(p, wrbuf_buf(rec), wrbuf_len(rec), out) == 0
        && strstr(wrbuf_cstr(out), expect);
    wrbuf_destroy(out);
    wrbuf_destroy(rec);
    return ret;
}

/* trailing punctuation removed by chopPunctuation (MARC21slimUtils.xsl) */
static void tst_convert6(void)
{
    yaz_record_conv_t p = 0;

    YAZ_CHECK(conv_configure_test("<backend>"
                                  "<xslt stylesheet="
                                  "\"../etc/MARC21slim2MODS.xsl\"/>"
                                  "</backend>",
                                  0, &p));
    if (!p)
        return;
    YAZ_CHECK(chop_test(p, "a", "", 0, "<place>a</place>"));
    YAZ_CHECK(chop_test(p, "a, b", " :", 1, "<place>a, b</place>"));
    YAZ_CHECK(chop_test(p, ". a", ".", 2, "<place>. a</place>"));
    YAZ_CHECK(chop_test(p, "\xc3\xa6\xe2\x82\xac. &lt;", "; ", 3,
                        ". &lt;</place>"));
    YAZ_CHECK(chop_test(p, "", "", 0, "<place/>"));
    YAZ_CHECK(chop_test(p, "", "/", 1, "<place/>"));
    /* a tail too long to be removed with one template call per character */
    YAZ_CHECK(chop_test(p, "a. b", ".:,;/ ", 1000, "<place>a. b</place>"));
    YAZ_CHECK(chop_test(p, "", ".:,;/ ", 1000, "<place/>"));
    yaz_record_conv_destroy(p);
}

#endif

#if YAZ_HAVE_XML2
static int dtd_errors;

static void count_dtd_errors(void *data, const xmlError *error)
{
    if (error->line >= 3)
        dtd_errors++;
}

/* A document type declaration is refused, and its contents (from line 3)
   are not parsed, also if there is an error before it. */
static void tst_refuse_dtd(void)
{
    static const char *prolog[] = {
        "",
        "<?xml version=\"1.0\"?>",
        "<?xml ?>",
        "<?xml version='9'?>",
        "<?xml version='1.0' standalone='x'?>",
        "<!-- -- -->",
        "<!-- \xff -->",
        "<?xml version='1.0'?><?xml x?>",
        0
    };
    static const char *doctype[] = {
        "<!DOCTYPE r [",
        "<!DOCTYPE [",
        "<!DOCTYPE r SYSTEM [",
        "<!DOCTYPE r SYSTEM 'r.dtd' [",
        0
    };
    int i, j;
    WRBUF w = wrbuf_alloc();

    xmlSetStructuredErrorFunc(0, (xmlStructuredErrorFunc) count_dtd_errors);
    for (i = 0; prolog[i]; i++)
        for (j = 0; doctype[j]; j++)
        {
            wrbuf_rewind(w);
            wrbuf_printf(w, "%s\n%s\n<!BAD>]>\n<r/>", prolog[i], doctype[j]);
            dtd_errors = 0;
            YAZ_CHECK(!yaz_xml_parse_memory(wrbuf_buf(w), wrbuf_len(w)));
            YAZ_CHECK_EQ(dtd_errors, 0);
        }
    xmlSetStructuredErrorFunc(0, 0);

    /* no recovery of a document that is not well-formed */
    YAZ_CHECK(!yaz_xml_parse_memory("<r><a></r>", 10));
    YAZ_CHECK(!yaz_xml_parse_memory("<r>&e;</r>", 10));
    YAZ_CHECK(!yaz_xml_parse_memory("<r/><r/>", 8));
    YAZ_CHECK(!yaz_xml_parse_memory("", 0));
    xmlDocPtr doc = yaz_xml_parse_memory("<r>&lt;&#65;</r>", 16);
    YAZ_CHECK(doc);
    xmlFreeDoc(doc);
    wrbuf_destroy(w);
}

/* Some versions of libxml2 stop at a limit for the total length of names. If
   that is before the root element, the document is reported as well-formed,
   but has no root. Others parse all of it. */
static void tst_no_root(void)
{
    const int name_len = 45000, no = 400;
    WRBUF w = wrbuf_alloc();

    for (int i = 0; i < no; i++)
    {
        wrbuf_printf(w, "<?p%d", i);
        for (int j = 0; j < name_len; j++)
            wrbuf_putc(w, 'x');
        wrbuf_puts(w, "?>");
    }
    wrbuf_puts(w, "<r/>");

    xmlDocPtr doc = yaz_xml_parse_memory(wrbuf_buf(w), wrbuf_len(w));
    YAZ_CHECK(!doc || xmlDocGetRootElement(doc));
    xmlFreeDoc(doc);
    wrbuf_destroy(w);
}

/* XSLT and XPath do not get a record with entities */
static void tst_conv_dtd(void)
{
    const char *conf = "<backend><select path=\"/r\"/></backend>";
    const char *rec = "<!DOCTYPE r [<!ENTITY e \"x\">]><r>&e;</r>";
    WRBUF out = wrbuf_alloc();
    yaz_record_conv_t p = yaz_record_conv_create();
    xmlDocPtr doc = yaz_xml_parse_memory(conf, strlen(conf));

    YAZ_CHECK_EQ(yaz_record_conv_configure(p, xmlDocGetRootElement(doc)), 0);
    YAZ_CHECK_EQ(yaz_record_conv_record(p, "<r>x</r>", 8, out), 0);
    YAZ_CHECK(!strcmp(wrbuf_cstr(out), "x"));
    wrbuf_rewind(out); /* the record is appended to it */
    YAZ_CHECK(yaz_record_conv_record(p, rec, strlen(rec), out) != 0);
    YAZ_CHECK(!strcmp(yaz_record_conv_get_error(p), "xmlParseMemory failed"));
    xmlFreeDoc(doc);
    yaz_record_conv_destroy(p);
    wrbuf_destroy(out);
}
#endif

int main(int argc, char **argv)
{
    YAZ_CHECK_INIT(argc, argv);
    yaz_log_xml_errors(0, 0 /* disable log */);
#if YAZ_HAVE_XML2
    tst_error_log();
    tst_configure();
    tst_convert_r();
    tst_dump_memory();
    tst_dump_memory_text("a+b #$@ \xc3\xa5\xe6\x97\xa5 1\xf3\xa0\x81\x81.");
    /* characters that may combine: both, first only and last in text */
    tst_dump_memory_text("\xe3\x81\x8b\xe3\x82\x9a");
    tst_dump_memory_text("\xe3\x81\x8bx\xe6\x97\xa5");
    tst_dump_memory_text("\xe3\x81\x8b");
    tst_dump_memory_text("\xc3\x8a\xcc\x84");
    tst_refuse_dtd();
    tst_no_root();
    tst_conv_dtd();
#endif
#if YAZ_HAVE_XSLT
    tst_convert1();
    tst_convert_mods();
    tst_convert2();
    tst_convert3();
    tst_convert4();
    tst_convert5();
    tst_convert6();
    tst_rdf_lookup_encoding();
    tst_xslt_import();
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

