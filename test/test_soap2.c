/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <stdlib.h>
#include <string.h>
#include <yaz/test.h>
#include <yaz/srw.h>
#include <yaz/soap.h>
#include <yaz/matchstr.h>
#include <yaz/wrbuf.h>

#if YAZ_HAVE_XML2
#include <libxml/parser.h>

static void check_soap_namespace(const char *xml, const char *error)
{
    ODR o = odr_createmem(ODR_DECODE);
    Z_SOAP_Handler handlers[] = {
        { YAZ_XMLNS_SRU_v1_1, 0, (Z_SOAP_fun) yaz_srw_codec },
        { 0, 0, 0 }
    };
    Z_SOAP *soap = 0;
    char *buf = (char *) xml;
    int len = strlen(xml);
    Z_SRW_PDU *sr = 0;
    char *charset = 0;

    YAZ_CHECK_EQ(z_soap_codec(o, &soap, &buf, &len, handlers), error ? -1 : 0);
    YAZ_CHECK(soap != 0);
    if (soap)
    {
        YAZ_CHECK_EQ(soap->which, error ? Z_SOAP_error : Z_SOAP_generic);
        if (error && soap->which == Z_SOAP_error)
        {
            YAZ_CHECK(!strcmp(soap->u.soap_error->fault_code, "SOAP-ENV:Client"));
            YAZ_CHECK(!strcmp(soap->u.soap_error->fault_string, error));
        }
    }
    odr_reset(o);
    soap = 0;
    Z_HTTP_Request *request = z_get_HTTP_Request(o)->u.HTTP_Request;
    request->method = "POST";
    request->content_buf = (char *) xml;
    request->content_len = strlen(xml);
    z_HTTP_header_add(o, &request->headers, "Content-Type", "text/xml");
    YAZ_CHECK_EQ(yaz_srw_decode(request, &sr, &soap, o, &charset), error ? 1 : 0);
    YAZ_CHECK(error ? sr == 0 : sr != 0);
    YAZ_CHECK(soap && soap->which == (error ? Z_SOAP_error : Z_SOAP_generic));
    odr_destroy(o);
}

static void tst_soap_namespaces(void)
{
    const char *ns[] = {
        "http://schemas.xmlsoap.org/soap/envelope/",
        "http://www.w3.org/2001/06/soap-envelope"
    };
    const char *payload = "<searchRetrieveRequest xmlns=\""
        YAZ_XMLNS_SRU_v1_1 "\"><version>1.1</version>"
        "<query>test</query></searchRetrieveRequest>";
    const struct {
        const char *header;
        const char *body;
        const char *error;
    } cases[] = {
        { "<Header/>", "s:Body", "SOAP Body element not found" },
        { "", "Body", "SOAP bad NS for Body element" },
        { "<s:Header/>", "Body", "SOAP bad NS for Body element" },
        { "<x:Header xmlns:x=\"urn:wrong\"/>", "s:Body",
          "SOAP Body element not found" },
        { "", "x:Body", "SOAP bad NS for Body element" },
        { "", "s:Body", 0 },
        { "<s:Header/>", "s:Body", 0 }
    };
    size_t i, j;
    WRBUF xml = wrbuf_alloc();
    for (i = 0; i < sizeof(ns) / sizeof(*ns); i++)
    {
        for (j = 0; j < sizeof(cases) / sizeof(*cases); j++)
        {
            wrbuf_rewind(xml);
            wrbuf_printf(xml, "<s:Envelope xmlns:s=\"%s\" xmlns:x=\"urn:wrong\">"
                         "%s<%s>%s</%s></s:Envelope>", ns[i], cases[j].header,
                         cases[j].body, payload, cases[j].body);
            check_soap_namespace(wrbuf_cstr(xml), cases[j].error);
        }
        /* Default namespaces qualify elements; xmlns="" removes them. */
        wrbuf_rewind(xml);
        wrbuf_printf(xml, "<Envelope xmlns=\"%s\"><Header/><Body>%s</Body>"
                     "</Envelope>", ns[i], payload);
        check_soap_namespace(wrbuf_cstr(xml), 0);
        wrbuf_rewind(xml);
        wrbuf_printf(xml, "<Envelope xmlns=\"%s\"><Header xmlns=\"\"/>"
                     "<Body>%s</Body></Envelope>", ns[i], payload);
        check_soap_namespace(wrbuf_cstr(xml), "SOAP Body element not found");
        wrbuf_rewind(xml);
        wrbuf_printf(xml, "<Envelope xmlns=\"%s\"><Header/>"
                     "<Body xmlns=\"\">%s</Body></Envelope>", ns[i], payload);
        check_soap_namespace(wrbuf_cstr(xml), "SOAP bad NS for Body element");
        /* SOAP has no document type declaration: refused, not parsed */
        wrbuf_rewind(xml);
        wrbuf_printf(xml, "<!DOCTYPE Envelope>"
                     "<Envelope xmlns=\"%s\"><Body>%s</Body></Envelope>",
                     ns[i], payload);
        check_soap_namespace(wrbuf_cstr(xml), "Bad XML Document");
        wrbuf_rewind(xml);
        wrbuf_printf(xml, "<!DOCTYPE Envelope [\n"
                     "<!ENTITY %% a \"<?x y?>\">\n"
                     "<!ENTITY %% b \"<?y?>\">\n"
                     "%%a;%%b;%%a;%%b;\n]>"
                     "<Envelope xmlns=\"%s\"><Body>%s</Body></Envelope>",
                     ns[i], payload);
        check_soap_namespace(wrbuf_cstr(xml), "Bad XML Document");
    }
    wrbuf_destroy(xml);
}

static void tst_scan_response_terms(void)
{
    /* only term elements count; other nodes must not advance the index */
    const char *xml = "<scanResponse xmlns=\"" YAZ_XMLNS_SRU_v1_1 "\">\n"
        "<version>1.1</version>\n"
        "<terms>\n"
        " <!-- first -->\n"
        " <term><value>a</value><numberOfRecords>1</numberOfRecords></term>\n"
        " <other/>\n"
        " <term><value>b</value><displayTerm>B</displayTerm></term>\n"
        " <term><value>c</value></term>\n"
        "</terms>\n"
        "</scanResponse>";
    ODR o = odr_createmem(ODR_DECODE);
    Z_SOAP_Handler handlers[] = {
        { YAZ_XMLNS_SRU_v1_1, 0, (Z_SOAP_fun) yaz_srw_codec },
        { 0, 0, 0 }
    };
    Z_SOAP *soap = 0;
    char *buf = (char *) xml;
    int len = strlen(xml);

    YAZ_CHECK_EQ(z_soap_codec(o, &soap, &buf, &len, handlers), 0);
    YAZ_CHECK(soap && soap->which == Z_SOAP_generic);
    if (soap && soap->which == Z_SOAP_generic)
    {
        Z_SRW_PDU *sr = (Z_SRW_PDU *) soap->u.generic->p;

        YAZ_CHECK(sr && sr->which == Z_SRW_scan_response);
        if (sr && sr->which == Z_SRW_scan_response)
        {
            Z_SRW_scanResponse *res = sr->u.scan_response;

            YAZ_CHECK_EQ(res->num_terms, 3);
            if (res->num_terms == 3)
            {
                Z_SRW_scanTerm *t = res->terms;

                YAZ_CHECK(t[0].value && !strcmp(t[0].value, "a"));
                YAZ_CHECK(t[0].numberOfRecords &&
                          *t[0].numberOfRecords == 1);
                YAZ_CHECK(t[0].displayTerm == 0);
                YAZ_CHECK(t[1].value && !strcmp(t[1].value, "b"));
                YAZ_CHECK(t[1].numberOfRecords == 0);
                YAZ_CHECK(t[1].displayTerm && !strcmp(t[1].displayTerm, "B"));
                YAZ_CHECK(t[2].value && !strcmp(t[2].value, "c"));
                YAZ_CHECK(t[2].whereInList == 0);
            }
        }
    }
    odr_destroy(o);
}

static void tst_ucp_methods(void)
{
    const struct {
        const char *method;
        int which;
    } cases[] = {
        { "updateRequest", Z_SRW_update_request },
        { "updateResponse", Z_SRW_update_response },
        /* no PDU type for these: must be rejected */
        { "explainUpdateRequest", 0 },
        { "explainUpdateResponse", 0 }
    };
    size_t i;
    WRBUF xml = wrbuf_alloc();
    for (i = 0; i < sizeof(cases) / sizeof(*cases); i++)
    {
        ODR o = odr_createmem(ODR_DECODE);
        Z_SOAP *soap = 0;
        Z_SRW_PDU *sr = 0;
        char *charset = 0;
        Z_HTTP_Request *request = z_get_HTTP_Request(o)->u.HTTP_Request;

        wrbuf_rewind(xml);
        wrbuf_printf(xml, "<u:%s xmlns:u=\"" YAZ_XMLNS_UPDATE_v0_9 "\"/>",
                     cases[i].method);
        request->method = "POST";
        request->content_buf = (char *) wrbuf_cstr(xml);
        request->content_len = wrbuf_len(xml);
        z_HTTP_header_add(o, &request->headers, "Content-Type", "text/xml");
        YAZ_CHECK_EQ(yaz_srw_decode(request, &sr, &soap, o, &charset),
                     cases[i].which ? 0 : 1);
        YAZ_CHECK(soap && soap->which ==
                  (cases[i].which ? Z_SOAP_generic : Z_SOAP_error));
        if (cases[i].which)
        {
            YAZ_CHECK(sr && sr->which == cases[i].which);
        }
        else
        {
            YAZ_CHECK(sr == 0);
        }
        odr_destroy(o);
    }
    wrbuf_destroy(xml);
}

static void tst_srw_facet_analysis(void)
{
    /* Only facet elements become entries in the decoded facet list. */
    const char *xml = "<searchRetrieveResponse xmlns=\""
        YAZ_XMLNS_SRU_v1_1 "\"><version>1.1</version>"
        "<numberOfRecords>1</numberOfRecords>"
        "<facet_analysis><facets><other/>"
        "<facet code=\"author\">"
        "<facetvalue est_representation=\"3\">Smith</facetvalue>"
        "<other/></facet>"
        "<other/></facets></facet_analysis>"
        "</searchRetrieveResponse>";
    ODR o = odr_createmem(ODR_DECODE);
    Z_SOAP_Handler handlers[] = {
        { YAZ_XMLNS_SRU_v1_1, 0, (Z_SOAP_fun) yaz_srw_codec },
        { 0, 0, 0 }
    };
    Z_SOAP *soap = 0;
    char *buf = (char *) xml;
    int len = strlen(xml);
    Z_SRW_PDU *sr = 0;

    YAZ_CHECK_EQ(z_soap_codec(o, &soap, &buf, &len, handlers), 0);
    YAZ_CHECK(soap && soap->which == Z_SOAP_generic);
    if (soap && soap->which == Z_SOAP_generic)
        sr = (Z_SRW_PDU *) soap->u.generic->p;
    YAZ_CHECK(sr && sr->which == Z_SRW_searchRetrieve_response);
    if (sr && sr->which == Z_SRW_searchRetrieve_response)
    {
        Z_FacetList *fl = sr->u.response->facetList;

        YAZ_CHECK(fl);
        if (fl)
        {
            YAZ_CHECK_EQ(fl->num, 1);
            if (fl->num == 1)
            {
                YAZ_CHECK(fl->elements[0]);
                if (fl->elements[0])
                    YAZ_CHECK_EQ(fl->elements[0]->num_terms, 1);
            }
        }
    }
    odr_destroy(o);
}

static void tst_sru_proxy_facets(void)
{
    /* facets without a code and elements other than facet are skipped */
    const char *xml = "<searchRetrieveResponse xmlns=\""
        YAZ_XMLNS_SRU_v1_1 "\"><numberOfRecords>1</numberOfRecords>"
        "<facet_analysis><facets>"
        "<facet/>"
        "<other code=\"subject\"/>"
        "<facet code=\"author\">"
        "<facetvalue est_representation=\"3\">Smith</facetvalue>"
        "<facetvalue>Jones</facetvalue>"
        "</facet>"
        "<facet><facetvalue>x</facetvalue></facet>"
        "</facets></facet_analysis></searchRetrieveResponse>";
    ODR o = odr_createmem(ODR_DECODE);
    Z_SOAP_Handler handlers[] = {
        { YAZ_XMLNS_SRU_v1_1, 0, (Z_SOAP_fun) yaz_srw_codec },
        { 0, 0, 0 }
    };
    Z_SOAP *soap = 0;
    char *buf = (char *) xml;
    int len = strlen(xml);
    Z_SRW_PDU *sr = 0;
    Z_FacetList *fl = 0;

    YAZ_CHECK_EQ(z_soap_codec(o, &soap, &buf, &len, handlers), 0);
    YAZ_CHECK(soap && soap->which == Z_SOAP_generic);
    if (soap && soap->which == Z_SOAP_generic)
        sr = (Z_SRW_PDU *) soap->u.generic->p;
    YAZ_CHECK(sr && sr->which == Z_SRW_searchRetrieve_response);
    if (sr && sr->which == Z_SRW_searchRetrieve_response)
        fl = sr->u.response->facetList;
    YAZ_CHECK(fl != 0);
    if (fl)
    {
        YAZ_CHECK_EQ(fl->num, 1);
        if (fl->num == 1)
        {
            Z_FacetField *ff = fl->elements[0];
            YAZ_CHECK(ff && ff->attributes &&
                      ff->attributes->num_attributes == 1);
            if (ff && ff->attributes && ff->attributes->num_attributes == 1)
            {
                Z_AttributeElement *ae = ff->attributes->attributes[0];
                YAZ_CHECK(ae->which == Z_AttributeValue_complex &&
                          !strcmp(ae->value.complex->list[0]->u.string,
                                  "author"));
            }
            YAZ_CHECK(ff && ff->num_terms == 2);
            if (ff && ff->num_terms == 2)
            {
                YAZ_CHECK(*ff->terms[0]->count == 3);
                YAZ_CHECK(ff->terms[0]->term->which == Z_Term_general &&
                          ff->terms[0]->term->u.general->len == 5 &&
                          !memcmp(ff->terms[0]->term->u.general->buf,
                                  "Smith", 5));
                YAZ_CHECK(*ff->terms[1]->count == -1);
            }
        }
    }
    odr_destroy(o);
}

/* scanClause is mandatory: query_type is 0 if decoding must fail. */
static void check_scan_request(const char *clause, const char *query_type,
                               const char *scan_clause)
{
    ODR o = odr_createmem(ODR_DECODE);
    WRBUF xml = wrbuf_alloc();
    Z_SOAP *soap = 0;
    Z_SRW_PDU *sr = 0;
    char *charset = 0;
    Z_HTTP_Request *request = z_get_HTTP_Request(o)->u.HTTP_Request;

    wrbuf_printf(xml, "<s:Envelope xmlns:s=\""
                 "http://schemas.xmlsoap.org/soap/envelope/\"><s:Body>"
                 "<scanRequest xmlns=\"" YAZ_XMLNS_SRU_v1_1 "\">"
                 "<version>1.1</version>%s<maximumTerms>5</maximumTerms>"
                 "</scanRequest></s:Body></s:Envelope>", clause);
    request->method = "POST";
    request->content_buf = (char *) wrbuf_cstr(xml);
    request->content_len = (int) wrbuf_len(xml);
    z_HTTP_header_add(o, &request->headers, "Content-Type", "text/xml");
    YAZ_CHECK_EQ(yaz_srw_decode(request, &sr, &soap, o, &charset),
                 query_type ? 0 : 1);
    YAZ_CHECK(soap != 0);
    if (!query_type)
    {
        YAZ_CHECK(sr == 0);
        YAZ_CHECK(soap && soap->which == Z_SOAP_error);
    }
    else
    {
        YAZ_CHECK(sr && sr->which == Z_SRW_scan_request);
        if (sr && sr->which == Z_SRW_scan_request)
        {
            Z_SRW_scanRequest *req = sr->u.scan_request;
            YAZ_CHECK(req->queryType && !strcmp(req->queryType, query_type));
            YAZ_CHECK(req->scanClause &&
                      !strcmp(req->scanClause, scan_clause));
        }
    }
    wrbuf_destroy(xml);
    odr_destroy(o);
}

static void tst_scan_request(void)
{
    check_scan_request("", 0, 0);
    check_scan_request("<stylesheet>a.xsl</stylesheet>", 0, 0);
    check_scan_request("<scanClause/>", "cql", "");
    check_scan_request("<scanClause>water</scanClause>", "cql", "water");
    check_scan_request("<pScanClause>@attr 1=4 water</pScanClause>", "pqf",
                       "@attr 1=4 water");
}

/* A record is returned with the namespaces that it uses from the envelope. */
static void tst_record_namespaces(void)
{
    const char *xml =
        "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\""
        " xmlns:a=\"urn:a\" xmlns:b=\"urn:b\" xmlns:c=\"urn:c\"><s:Body>"
        "<searchRetrieveResponse xmlns=\"" YAZ_XMLNS_SRU_v1_1 "\">"
        "<version>1.1</version><numberOfRecords>2</numberOfRecords><records>"
        "<record><recordData>"
        "<a:r xmlns:d=\"urn:d\" xml:lang=\"en\"><e b:x=\"1\" d:y=\"2\"/>"
        "<a:e xmlns:a=\"urn:a2\" xml:id=\"i\"><a:f b:x=\"3\"/></a:e><a:f/></a:r>"
        "</recordData></record>"
        "<record><recordData>"
        "<r xmlns=\"\"><e/></r><r xmlns=\"urn:r\"><e/></r><c:r><e/></c:r>"
        "</recordData></record>"
        "</records></searchRetrieveResponse></s:Body></s:Envelope>";
    const char *expect[] = {
        "<a:r xmlns:d=\"urn:d\" xmlns:a=\"urn:a\""
        " xmlns=\"" YAZ_XMLNS_SRU_v1_1 "\" xmlns:b=\"urn:b\" xml:lang=\"en\">"
        "<e b:x=\"1\" d:y=\"2\"/>"
        "<a:e xmlns:a=\"urn:a2\" xml:id=\"i\"><a:f b:x=\"3\"/></a:e><a:f/></a:r>",
        "<yaz_record><r xmlns=\"\"><e/></r><r xmlns=\"urn:r\"><e/></r>"
        "<c:r xmlns:c=\"urn:c\" xmlns=\"" YAZ_XMLNS_SRU_v1_1 "\"><e/></c:r>"
        "</yaz_record>"
    };
    ODR o = odr_createmem(ODR_DECODE);
    Z_SOAP_Handler handlers[] = {
        { YAZ_XMLNS_SRU_v1_1, 0, (Z_SOAP_fun) yaz_srw_codec },
        { 0, 0, 0 }
    };
    Z_SOAP *soap = 0;
    char *buf = (char *) xml;
    int len = strlen(xml);

    YAZ_CHECK_EQ(z_soap_codec(o, &soap, &buf, &len, handlers), 0);
    YAZ_CHECK(soap && soap->which == Z_SOAP_generic);
    if (soap && soap->which == Z_SOAP_generic)
    {
        Z_SRW_PDU *sr = (Z_SRW_PDU *) soap->u.generic->p;
        YAZ_CHECK(sr && sr->which == Z_SRW_searchRetrieve_response);
        if (sr && sr->which == Z_SRW_searchRetrieve_response)
        {
            Z_SRW_searchRetrieveResponse *res = sr->u.response;
            int i;
            YAZ_CHECK_EQ(res->num_records, 2);
            for (i = 0; i < res->num_records && i < 2; i++)
            {
                Z_SRW_record *rec = res->records + i;
                YAZ_CHECK_EQ(rec->recordPacking, Z_SRW_recordPacking_XML);
                YAZ_CHECK(rec->recordData_len == strlen(expect[i]) &&
                          !memcmp(rec->recordData_buf, expect[i],
                                  rec->recordData_len));
            }
        }
    }
    odr_destroy(o);
}

static void tst_srw(void)
{
    const char *charset = 0;
    char *content_buf = 0;
    int content_len;
    ODR o = odr_createmem(ODR_ENCODE);
    Z_SOAP_Handler h[2] = {
        {"http://www.loc.gov/zing/srw/", 0, (Z_SOAP_fun) yaz_srw_codec},
        {0, 0, 0}
    };
    Z_SRW_PDU *sr = yaz_srw_get(o, Z_SRW_searchRetrieve_request);
    Z_SOAP *p = (Z_SOAP *) odr_malloc(o, sizeof(*p));

    YAZ_CHECK(o);
    YAZ_CHECK(sr);
    YAZ_CHECK(p);
#if 0
    sr->u.request->query = "jordb" "\xe6" "r";
#else
    sr->u.request->query = "jordbaer";
#endif

    p->which = Z_SOAP_generic;
    p->u.generic = (Z_SOAP_Generic *) odr_malloc(o, sizeof(*p->u.generic));
    p->u.generic->no = 0;
    p->u.generic->ns = 0;
    p->u.generic->p = sr;
    p->ns = "http://schemas.xmlsoap.org/soap/envelope/";

    int ret = z_soap_codec_enc(o, &p, &content_buf, &content_len, h, charset);
    YAZ_CHECK(ret == 0);  /* codec failed ? */

    /* libxml2 returns no buffer for an encoding that it does not know */
    ret = z_soap_codec_enc(o, &p, &content_buf, &content_len, h,
                           "x-no-such-charset");
    YAZ_CHECK(ret == -1);
    odr_destroy(o);
}

/* decodes a response that declares a namespace with a name of uri_len
   bytes, with data in recordData (which 0), extraRecordData (1) or
   extraResponseData (2). Returns the data as decoded, or null if the
   response was not accepted */
static const char *srw_data_ns(ODR o, int uri_len, int which,
                               const char *data)
{
    Z_SOAP_Handler h[2] = {
        { YAZ_XMLNS_SRU_v1_1, 0, (Z_SOAP_fun) yaz_srw_codec },
        { 0, 0, 0 }
    };
    Z_SOAP *soap = 0;
    WRBUF w = wrbuf_alloc();
    char *buf;
    int len, i;
    const char *res = 0;

    wrbuf_puts(w, "<s:Envelope xmlns:s=\""
               "http://schemas.xmlsoap.org/soap/envelope/\"><s:Body>"
               "<searchRetrieveResponse xmlns=\"" YAZ_XMLNS_SRU_v1_1 "\""
               " xmlns:a=\"");
    for (i = 0; i < uri_len; i++)
        wrbuf_putc(w, 'u');
    wrbuf_puts(w, "\"><version>1.1</version>"
               "<numberOfRecords>1</numberOfRecords><records><record>"
               "<recordData>");
    wrbuf_puts(w, which == 0 ? data : "x");
    wrbuf_puts(w, "</recordData>");
    if (which == 1)
    {
        wrbuf_puts(w, "<extraRecordData>");
        wrbuf_puts(w, data);
        wrbuf_puts(w, "</extraRecordData>");
    }
    wrbuf_puts(w, "</record></records>");
    if (which == 2)
    {
        wrbuf_puts(w, "<extraResponseData>");
        wrbuf_puts(w, data);
        wrbuf_puts(w, "</extraResponseData>");
    }
    wrbuf_puts(w, "</searchRetrieveResponse></s:Body></s:Envelope>");
    buf = (char *) wrbuf_buf(w);
    len = wrbuf_len(w);
    if (z_soap_codec(o, &soap, &buf, &len, h) == 0)
    {
        YAZ_CHECK(soap && soap->which == Z_SOAP_generic);
        if (soap && soap->which == Z_SOAP_generic)
        {
            Z_SRW_PDU *sr = (Z_SRW_PDU *) soap->u.generic->p;
            YAZ_CHECK(sr && sr->which == Z_SRW_searchRetrieve_response &&
                      sr->u.response->num_records == 1);
            if (sr && sr->which == Z_SRW_searchRetrieve_response &&
                sr->u.response->num_records == 1)
            {
                Z_SRW_searchRetrieveResponse *r = sr->u.response;
                if (which == 0)
                {
                    res = r->records[0].recordData_buf;
                    len = r->records[0].recordData_len;
                }
                else if (which == 1 && r->extra_records[0])
                {
                    res = r->extra_records[0]->extraRecordData_buf;
                    len = r->extra_records[0]->extraRecordData_len;
                }
                else if (which == 2)
                {
                    res = sr->extraResponseData_buf;
                    len = sr->extraResponseData_len;
                }
                YAZ_CHECK(res && len == (int) strlen(res));
            }
        }
    }
    else
    {
        YAZ_CHECK(soap && soap->which == Z_SOAP_error &&
                  !strcmp(soap->u.soap_error->fault_string,
                          "SOAP Handler returned error"));
    }
    wrbuf_destroy(w);
    return res;
}

/* a record gets a declaration of each namespace that it inherits. Every
   record, and every element at the top of it, gets a copy: they are limited
   to 256 bytes and 8 times the size of the record as it is in the message */
static void tst_srw_record_ns(void)
{
    ODR o = odr_createmem(ODR_DECODE);
    WRBUF w = wrbuf_alloc();
    const char *res;
    int i;

    res = srw_data_ns(o, 5, 0, "<a:r/>");
    YAZ_CHECK(res && !strcmp(res, "<a:r xmlns:a=\"uuuuu\"/>"));

    res = srw_data_ns(o, 5, 0, "<a:r/><a:r/>");
    YAZ_CHECK(res && !strcmp(res, "<yaz_record><a:r xmlns:a=\"uuuuu\"/>"
                             "<a:r xmlns:a=\"uuuuu\"/></yaz_record>"));

    /* 6 bytes get 11 + 293 = 256 + 8 * 6 more */
    res = srw_data_ns(o, 293, 0, "<a:r/>");
    YAZ_CHECK(res && strlen(res) == 6 + 11 + 293);
    YAZ_CHECK(srw_data_ns(o, 294, 0, "<a:r/>") == 0);
    YAZ_CHECK(srw_data_ns(o, 1000, 0, "<r xmlns=\"urn:r\"><r a:b=\"\"/></r>")
              == 0);

    /* a long name is fine for a record that is not small .. */
    res = srw_data_ns(o, 1000, 0, "<a:r>012345678901234567890123456789012345"
                      "6789012345678901234567890123456789012345678901234567"
                      "89</a:r>");
    YAZ_CHECK(res && strlen(res) == 101 + 11 + 1000);

    /* .. or that does not use the namespace */
    res = srw_data_ns(o, 1000, 0, "<r xmlns=\"urn:r\"/>");
    YAZ_CHECK(res && !strcmp(res, "<r xmlns=\"urn:r\"/>"));

    /* many elements at the top of a record */
    for (i = 0; i < 200; i++)
        wrbuf_puts(w, "<a:title>The title</a:title>");
    res = srw_data_ns(o, 60, 0, wrbuf_cstr(w));
    YAZ_CHECK(res && strlen(res) == 200 * (28 + 11 + 60) + 25);

    wrbuf_rewind(w);
    for (i = 0; i < 200; i++)
        wrbuf_puts(w, "<a:r/>");
    YAZ_CHECK(srw_data_ns(o, 30, 0, wrbuf_cstr(w)) != 0);
    YAZ_CHECK(srw_data_ns(o, 60, 0, wrbuf_cstr(w)) == 0);

    /* the same for extraRecordData and extraResponseData */
    for (i = 1; i <= 2; i++)
    {
        res = srw_data_ns(o, 5, i, "<a:r/><a:r/>");
        YAZ_CHECK(res && !strcmp(res, "<a:r xmlns:a=\"uuuuu\"/>"
                                 "<a:r xmlns:a=\"uuuuu\"/>"));
        YAZ_CHECK(srw_data_ns(o, 1000, i, "<a:r/><a:r/>") == 0);
    }

    wrbuf_destroy(w);
    odr_destroy(o);
}

static xmlReallocFunc org_realloc;
static int no_realloc;

static void *count_realloc(void *mem, size_t size)
{
    no_realloc++;
    return org_realloc(mem, size);
}

/* dumping a record must take few reallocs of the buffer it goes to: not one
   for each element at the top of the record, and not one for each piece
   that a large element is written in */
static void tst_srw_record_realloc(void)
{
    ODR o = odr_createmem(ODR_DECODE);
    WRBUF many = wrbuf_alloc(), one = wrbuf_alloc();
    xmlFreeFunc org_free;
    xmlMallocFunc org_malloc;
    xmlStrdupFunc org_strdup;
    int i;

    for (i = 0; i < 40000; i++)
        wrbuf_puts(many, "<a:title>The title</a:title>");
    wrbuf_puts(one, "<a:r>");
    wrbuf_puts(one, wrbuf_cstr(many));
    wrbuf_puts(one, "</a:r>");

    xmlMemGet(&org_free, &org_malloc, &org_realloc, &org_strdup);
    xmlMemSetup(org_free, org_malloc, count_realloc, org_strdup);
    for (i = 0; i <= 2; i++)
    {
        no_realloc = 0;
        YAZ_CHECK(srw_data_ns(o, 5, i, wrbuf_cstr(many)) != 0);
        YAZ_CHECK(no_realloc < 100);
        no_realloc = 0;
        YAZ_CHECK(srw_data_ns(o, 5, i, wrbuf_cstr(one)) != 0);
        YAZ_CHECK(no_realloc < 100);
    }
    xmlMemSetup(org_free, org_malloc, org_realloc, org_strdup);

    wrbuf_destroy(one);
    wrbuf_destroy(many);
    odr_destroy(o);
}

/* recordData_len must always match recordData_buf, also when an empty
   recordData follows one with content. */
static void check_srw_record_data(const char *record_data, const char *expect)
{
    ODR o = odr_createmem(ODR_DECODE);
    Z_SOAP_Handler h[2] = {
        {YAZ_XMLNS_SRU_v1_1, 0, (Z_SOAP_fun) yaz_srw_codec},
        {0, 0, 0}
    };
    Z_SOAP *soap = 0;
    WRBUF xml = wrbuf_alloc();
    char *buf;
    int len;

    wrbuf_printf(xml, "<s:Envelope xmlns:s=\""
                 "http://schemas.xmlsoap.org/soap/envelope/\"><s:Body>"
                 "<searchRetrieveResponse xmlns=\"" YAZ_XMLNS_SRU_v1_1 "\">"
                 "<version>1.1</version><numberOfRecords>1</numberOfRecords>"
                 "<records><record><recordSchema>dc</recordSchema>%s"
                 "<recordPosition>1</recordPosition></record></records>"
                 "</searchRetrieveResponse></s:Body></s:Envelope>",
                 record_data);
    buf = (char *) wrbuf_cstr(xml);
    len = (int) wrbuf_len(xml);
    YAZ_CHECK_EQ(z_soap_codec(o, &soap, &buf, &len, h), 0);
    YAZ_CHECK(soap && soap->which == Z_SOAP_generic);
    if (soap && soap->which == Z_SOAP_generic)
    {
        Z_SRW_PDU *sr = (Z_SRW_PDU *) soap->u.generic->p;
        YAZ_CHECK(sr && sr->which == Z_SRW_searchRetrieve_response);
        if (sr && sr->which == Z_SRW_searchRetrieve_response)
        {
            Z_SRW_searchRetrieveResponse *res = sr->u.response;
            YAZ_CHECK_EQ(res->num_records, 1);
            if (res->num_records == 1)
            {
                Z_SRW_record *rec = res->records;
                YAZ_CHECK(rec->recordData_buf != 0);
                YAZ_CHECK_EQ(rec->recordData_len, (int) strlen(expect));
                YAZ_CHECK(rec->recordData_buf &&
                          rec->recordData_len == (int) strlen(expect) &&
                          !memcmp(rec->recordData_buf, expect,
                                  rec->recordData_len));
            }
        }
    }
    wrbuf_destroy(xml);
    odr_destroy(o);
}

static void tst_srw_record_data(void)
{
    check_srw_record_data("<recordData>payload</recordData>", "payload");
    check_srw_record_data("<recordData/>", "");
    check_srw_record_data("<recordData></recordData>", "");
    check_srw_record_data("<recordData>payload</recordData><recordData/>", "");
    check_srw_record_data("<recordData><a/></recordData><recordData/>", "");
    check_srw_record_data("<recordData/><recordData>payload</recordData>",
                          "payload");
}

static void check_sru_basic_auth(const char *authorization,
                                 const char *username, const char *password)
{
    ODR o = odr_createmem(ODR_DECODE);
    Z_HTTP_Request *request = z_get_HTTP_Request(o)->u.HTTP_Request;
    Z_SRW_PDU *sr = 0;
    Z_SOAP *soap = 0;
    char *charset = 0;
    Z_SRW_diagnostic *diag = 0;
    int num_diag = 0;

    request->method = "GET";
    request->path = "/Default?version=1.1&operation=searchRetrieve&query=a";
    z_HTTP_header_add(o, &request->headers, "Authorization", authorization);
    YAZ_CHECK_EQ(yaz_sru_decode(request, &sr, &soap, o, &charset,
                                &diag, &num_diag), 0);
    YAZ_CHECK(sr != 0);
    if (sr)
    {
        YAZ_CHECK(username ?
                  sr->username && !strcmp(sr->username, username) :
                  sr->username == 0);
        YAZ_CHECK(password ?
                  sr->password && !strcmp(sr->password, password) :
                  sr->password == 0);
    }
    odr_destroy(o);
}

static void tst_sru_basic_auth(void)
{
    check_sru_basic_auth("Basic dXNlcjpwYXNz", "user", "pass");
    check_sru_basic_auth("Basic dXNlcg==", "user", 0);
    /* not Base64: must be ignored rather than partially decoded */
    check_sru_basic_auth("Basic dXNlcjpwYXNz!!!!", 0, 0);
    check_sru_basic_auth("Basic !!!!", 0, 0);
    check_sru_basic_auth("Basic dXNlcjpwYXN!", 0, 0);
}

static void check_sru_charset(const char *method, const char *parm,
                              const char *expect)
{
    ODR o = odr_createmem(ODR_DECODE);
    Z_HTTP_Request *request = z_get_HTTP_Request(o)->u.HTTP_Request;
    Z_SRW_PDU *sr = 0;
    Z_SOAP *soap = 0;
    char *charset = 0;
    Z_SRW_diagnostic *diag = 0;
    int num_diag = 0;

    request->method = odr_strdup(o, method);
    request->path = "/Default?version=1.1&operation=searchRetrieve&query=a";
    z_HTTP_header_add_content_type(o, &request->headers,
                                   "application/x-www-form-urlencoded", parm);
    YAZ_CHECK_EQ(yaz_sru_decode(request, &sr, &soap, o, &charset,
                                &diag, &num_diag), 0);
    YAZ_CHECK(!yaz_strcmp_null(charset, expect));
    odr_destroy(o);
}

static void tst_sru_charset(void)
{
    check_sru_charset("GET", 0, "UTF-8");
    check_sru_charset("POST", 0, 0);
    check_sru_charset("POST", "UTF-8", "UTF-8");
    check_sru_charset("POST", "\"utf8\"; a=b", "UTF-8");
    /* a charset other than UTF-8 counts as no charset at all */
    check_sru_charset("GET", "LATIN-GREEK", "UTF-8");
    check_sru_charset("POST", "LATIN-GREEK", 0);
    check_sru_charset("POST", "ISO-8859-1", 0);
    check_sru_charset("POST", "UTF-8//TRANSLIT", 0);
    check_sru_charset("POST", "", 0);
}

static void tst_srw_explain_response(void)
{
    /* second response has no record: nothing of the first may show up */
    const char *xml[] = {
        "<explainResponse xmlns=\"" YAZ_XMLNS_SRU_v1_1 "\"><record>"
        "<recordSchema>schema1</recordSchema>"
        "<recordData><x/></recordData>"
        "<recordIdentifier>id1</recordIdentifier>"
        "</record></explainResponse>",
        "<explainResponse xmlns=\"" YAZ_XMLNS_SRU_v1_1 "\"/>"
    };
    Z_SOAP_Handler h[2] = {
        {YAZ_XMLNS_SRU_v1_1, 0, (Z_SOAP_fun) yaz_srw_codec},
        {0, 0, 0}
    };
    ODR decode = odr_createmem(ODR_DECODE);
    ODR encode = odr_createmem(ODR_ENCODE);
    int i;

    for (i = 0; i < 2; i++)
    {
        Z_SOAP *soap = 0;
        char *buf = (char *) xml[i];
        int len = strlen(xml[i]);
        Z_SRW_explainResponse *res = 0;

        YAZ_CHECK_EQ(z_soap_codec(decode, &soap, &buf, &len, h), 0);
        YAZ_CHECK(soap && soap->which == Z_SOAP_generic);
        if (soap && soap->which == Z_SOAP_generic)
        {
            Z_SRW_PDU *sr = (Z_SRW_PDU *) soap->u.generic->p;
            YAZ_CHECK(sr && sr->which == Z_SRW_explain_response);
            if (sr && sr->which == Z_SRW_explain_response)
                res = sr->u.explain_response;
        }
        YAZ_CHECK(res);
        if (res && i == 0)
        {
            YAZ_CHECK_EQ(res->record.recordPacking, Z_SRW_recordPacking_XML);
            YAZ_CHECK(res->extra_record &&
                      res->extra_record->recordIdentifier &&
                      !strcmp(res->extra_record->recordIdentifier, "id1"));
        }
        else if (res)
        {
            YAZ_CHECK_EQ(res->record.recordPacking,
                         Z_SRW_recordPacking_string);
            YAZ_CHECK(res->extra_record == 0);
            if (res->extra_record == 0)
            {
                char *out_buf = 0;
                int out_len = 0;
                YAZ_CHECK_EQ(z_soap_codec_enc(encode, &soap, &out_buf,
                                              &out_len, h, 0), 0);
                YAZ_CHECK(out_buf && out_len > 0);
            }
        }
        odr_reset(decode);
        odr_reset(encode);
    }
    odr_destroy(decode);
    odr_destroy(encode);
}

static void tst_soap_fault(void)
{
    ODR o = odr_createmem(ODR_ENCODE);
    Z_SOAP_Handler h[1] = { {0, 0, 0} };
    Z_SOAP *p = (Z_SOAP *) odr_malloc(o, sizeof(*p));
    char *content_buf = 0;
    int content_len = 0;

    p->which = Z_SOAP_fault;
    p->ns = "http://schemas.xmlsoap.org/soap/envelope/";
    p->u.fault = (Z_SOAP_Fault *) odr_malloc(o, sizeof(*p->u.fault));
    p->u.fault->fault_code = "c";
    p->u.fault->fault_string = "a&b <\xc3\xa6\xc0\xbc&#60;";
    p->u.fault->details = 0;
    YAZ_CHECK_EQ(z_soap_codec_enc(o, &p, &content_buf, &content_len, h,
                                  "UTF-8"), 0);
    YAZ_CHECK(content_buf && strstr(
                  odr_strdupn(o, content_buf, content_len),
                  "<SOAP-ENV:faultcode>c</SOAP-ENV:faultcode>"
                  "<SOAP-ENV:faultstring>a&amp;b &lt;\xc3\xa6"
                  "\xef\xbf\xbd\xef\xbf\xbd&amp;#60;"
                  "</SOAP-ENV:faultstring></SOAP-ENV:Fault>"));
    odr_destroy(o);
}

static void tst_stylesheet(void)
{
    /* value that attempts to end href and the processing instruction */
    const char *stylesheet = "a.xsl?x=1&y=2\"?><!DOCTYPE x []><?x \""
        "\xc0\xbe"; /* overlong > */
    char *content_buf = 0;
    int content_len = 0;
    int ret;
    ODR o = odr_createmem(ODR_ENCODE);
    Z_SOAP_Handler h[2] = {
        {"http://www.loc.gov/zing/srw/", 0, (Z_SOAP_fun) yaz_srw_codec},
        {0, 0, 0}
    };
    Z_SRW_PDU *sr = yaz_srw_get(o, Z_SRW_searchRetrieve_response);
    Z_SOAP *p = (Z_SOAP *) odr_malloc(o, sizeof(*p));

    p->which = Z_SOAP_generic;
    p->u.generic = (Z_SOAP_Generic *) odr_malloc(o, sizeof(*p->u.generic));
    p->u.generic->no = 0;
    p->u.generic->ns = 0;
    p->u.generic->p = sr;
    p->ns = "SRU";

    ret = z_soap_codec_enc_xsl(o, &p, &content_buf, &content_len, h, 0,
                               stylesheet);
    YAZ_CHECK(ret == 0);
    if (ret == 0)
    {
        xmlDocPtr doc = xmlParseMemory(content_buf, content_len);
        YAZ_CHECK(doc);
        if (doc)
        {
            xmlNodePtr ptr = doc->children;
            YAZ_CHECK(xmlGetIntSubset(doc) == 0);
            YAZ_CHECK(ptr && ptr->type == XML_PI_NODE);
            if (ptr && ptr->type == XML_PI_NODE)
            {
                YAZ_CHECK(!strcmp((const char *) ptr->name, "xml-stylesheet"));
                YAZ_CHECK(!strcmp((const char *) ptr->content,
                                  "type=\"text/xsl\" href=\"a.xsl?x=1&amp;y=2"
                                  "&quot;?&gt;&lt;!DOCTYPE x []&gt;&lt;?x "
                                  "&quot;\xef\xbf\xbd\xef\xbf\xbd\""));
                YAZ_CHECK(ptr->next == xmlDocGetRootElement(doc));
            }
            xmlFreeDoc(doc);
        }
    }
    odr_destroy(o);
}

/* encodes PDU as SOAP in UTF-8 and checks that the result is XML with
   the text expect in it */
static void check_srw_text(ODR o, Z_SRW_PDU *sr, const char *expect)
{
    Z_SOAP_Handler h[2] = {
        { YAZ_XMLNS_SRU_v1_1, 0, (Z_SOAP_fun) yaz_srw_codec },
        { 0, 0, 0 }
    };
    Z_SOAP *p = (Z_SOAP *) odr_malloc(o, sizeof(*p));
    char *buf = 0;
    int len = 0;
    xmlDocPtr doc;

    p->which = Z_SOAP_generic;
    p->u.generic = (Z_SOAP_Generic *) odr_malloc(o, sizeof(*p->u.generic));
    p->u.generic->no = 0;
    p->u.generic->ns = 0;
    p->u.generic->p = sr;
    p->ns = "http://schemas.xmlsoap.org/soap/envelope/";

    YAZ_CHECK_EQ(z_soap_codec_enc(o, &p, &buf, &len, h, "UTF-8"), 0);
    YAZ_CHECK(buf && len >= 0 &&
              strstr(odr_strdupn(o, buf, len), expect));
    doc = buf ? xmlParseMemory(buf, len) : 0;
    YAZ_CHECK(doc);
    xmlFreeDoc(doc);
}

/* text from records and indexes that is not XML characters in UTF-8
   must not make the response ill-formed */
static void tst_srw_bad_text(void)
{
    ODR o = odr_createmem(ODR_ENCODE);
    Z_SRW_PDU *sr = yaz_srw_get(o, Z_SRW_scan_response);
    Z_SRW_scanTerm *terms = (Z_SRW_scanTerm *) odr_malloc(o, sizeof(*terms));
    Z_SRW_record *rec;

    terms->value = "Caf\xc3\xa9";
    terms->numberOfRecords = 0;
    terms->displayTerm = 0;
    terms->whereInList = 0;
    sr->u.scan_response->terms = terms;
    sr->u.scan_response->num_terms = 1;
    check_srw_text(o, sr, ">Caf\xc3\xa9</");

    terms->value = "Caf\xe9";  /* Latin-1 */
    check_srw_text(o, sr, ">Caf\xef\xbf\xbd</");
    terms->value = "a\x01" "b\xef\xbf\xbf" "c"; /* control, U+FFFF */
    check_srw_text(o, sr, ">a\xef\xbf\xbd" "b\xef\xbf\xbd" "c</");
    terms->value = "a\xed\xa0\x80" "b\xc0\xbc"; /* surrogate, overlong */
    check_srw_text(o, sr, ">a\xef\xbf\xbd\xef\xbf\xbd\xef\xbf\xbd"
                   "b\xef\xbf\xbd\xef\xbf\xbd</");
    terms->value = "a\xe2\x82";  /* incomplete */
    check_srw_text(o, sr, ">a\xef\xbf\xbd\xef\xbf\xbd</");

    sr = yaz_srw_get(o, Z_SRW_searchRetrieve_response);
    rec = yaz_srw_get_record(o);
    rec->recordSchema = "s";
    rec->recordPacking = Z_SRW_recordPacking_string;
    rec->recordData_buf = "<t>Caf\xe9</t>\xc3\xa9";
    rec->recordData_len = 12; /* part of the last character */
    sr->u.response->records = rec;
    sr->u.response->num_records = 1;
    check_srw_text(o, sr, ">&lt;t&gt;Caf\xef\xbf\xbd&lt;/t&gt;\xef\xbf\xbd</");
    odr_destroy(o);
}

/* recordData with packing XML comes out as it went in: namespaces, names
   with prefix xml and other node types, for each of several records */
static void tst_srw_record_xml_ns(void)
{
    const char *data =
        "<r xmlns=\"urn:r\" xmlns:a=\"urn:a\" xml:lang=\"en\" a:x=\"1\">"
        "<a:e xml:id=\"i\" a:x=\"2\">t<!--c--><?p q?><![CDATA[<]]></a:e>"
        "<e xmlns=\"\" xmlns:a=\"urn:b\" a:x=\"3\"/><xml:e/></r>";
    ODR o = odr_createmem(ODR_ENCODE);
    Z_SRW_PDU *sr = yaz_srw_get(o, Z_SRW_searchRetrieve_response);
    WRBUF w = wrbuf_alloc();
    int i;

    sr->u.response->records = yaz_srw_get_records(o, 3);
    sr->u.response->num_records = 3;
    for (i = 0; i < 3; i++)
    {
        Z_SRW_record *rec = sr->u.response->records + i;
        rec->recordPacking = Z_SRW_recordPacking_XML;
        rec->recordData_buf = odr_strdup(o, i == 1 ? "<r/>" : data);
        rec->recordData_len = (int) strlen(rec->recordData_buf);
    }
    wrbuf_printf(w, "<zs:recordData>%s</zs:recordData></zs:record>"
                 "<zs:record>", data);
    check_srw_text(o, sr, wrbuf_cstr(w));
    wrbuf_rewind(w);
    wrbuf_printf(w, "<zs:recordData>%s</zs:recordData></zs:record>"
                 "</zs:records>", data);
    check_srw_text(o, sr, wrbuf_cstr(w));
    wrbuf_destroy(w);
    odr_destroy(o);
}

/* recordData with packing XML is a copy of the root element only: a record
   with a document type declaration is left out */
static void tst_srw_record_xml(void)
{
    static const char *data[] = {
        "<r>a &amp; &#228;</r>",
        "<!DOCTYPE r><r/>",
        "<!DOCTYPE r SYSTEM \"r.dtd\"><r>a &amp; &#228;</r>",
        "<!DOCTYPE r SYSTEM \"r.dtd\"><r>a &any;</r>",
        "<!DOCTYPE r [<!ENTITY e \"x\">]><r>a &e;</r>",
        "<!DOCTYPE r [<!ENTITY e \"x\">]><r><b c=\"&e;\"/></r>",
        "<!DOCTYPE r [<!ENTITY e \"x\">]><r xmlns=\"http://&e;\"/>",
        "<r xmlns=\"http://h/&lt;\"/>",
        "<r><y:a/></r>",
        0
    };
    int i;

    for (i = 0; data[i]; i++)
    {
        char *buf = 0;
        int len = 0;
        ODR o = odr_createmem(ODR_ENCODE);
        Z_SOAP_Handler h[2] = {
            { YAZ_XMLNS_SRU_v1_1, 0, (Z_SOAP_fun) yaz_srw_codec },
            { 0, 0, 0 }
        };
        Z_SRW_PDU *sr = yaz_srw_get(o, Z_SRW_searchRetrieve_response);
        Z_SOAP *p = (Z_SOAP *) odr_malloc(o, sizeof(*p));

        sr->u.response->records = yaz_srw_get_records(o, 1);
        sr->u.response->num_records = 1;
        sr->u.response->records[0].recordPacking = Z_SRW_recordPacking_XML;
        sr->u.response->records[0].recordData_buf = odr_strdup(o, data[i]);
        sr->u.response->records[0].recordData_len = (int) strlen(data[i]);

        p->which = Z_SOAP_generic;
        p->u.generic = (Z_SOAP_Generic *) odr_malloc(o, sizeof(*p->u.generic));
        p->u.generic->no = 0;
        p->u.generic->ns = 0;
        p->u.generic->p = sr;
        p->ns = "http://schemas.xmlsoap.org/soap/envelope/";

        YAZ_CHECK_EQ(z_soap_codec_enc(o, &p, &buf, &len, h, 0), 0);
        if (buf)
            buf = odr_strdupn(o, buf, len);   /* is not 0-terminated */
        YAZ_CHECK(buf && strstr(buf, "recordXMLEscaping>xml</"));
        if (buf && i == 0)
        {
            YAZ_CHECK(strstr(buf, "recordData><r>a &amp; &#xE4;</r></"));
        }
        else if (buf)
        {
            YAZ_CHECK(!strstr(buf, "recordData"));
        }
        /* The full response must always be well-formed, including its
           namespace bindings. */
        if (buf)
        {
            xmlParserCtxtPtr ctxt = xmlNewParserCtxt();
            xmlDocPtr doc = xmlCtxtReadMemory(ctxt, buf, len, 0, 0,
                                             XML_PARSE_NONET);
            YAZ_CHECK(doc && ctxt->wellFormed && ctxt->nsWellFormed);
            xmlFreeDoc(doc);
            xmlFreeParserCtxt(ctxt);
        }
        odr_destroy(o);
    }
}

static int xml_error_lines;

static void count_xml_errors(int level, const char *msg, void *info)
{
    if (strstr(msg, "XML: "))
        xml_error_lines++;
}

/* errors in XML from clients must not fill the log */
static void tst_xml_error_log(void)
{
    static const char start[] = "<x>";
    int i, j;

    yaz_log_xml_errors(0, YLOG_WARN);
    log_event_start(count_xml_errors, 0);
    xml_error_lines = 0;
    for (i = 0; i < 100; i++)
    {
        ODR o = odr_createmem(ODR_DECODE);
        Z_SOAP_Handler h[1] = { { 0, 0, 0 } };
        Z_SOAP *p = 0;
        int len = 200;
        char *buf = (char *) odr_malloc(o, len);

        memcpy(buf, start, 3);
        for (j = 3; j < len; j++)
            buf[j] = 1;
        YAZ_CHECK(z_soap_codec(o, &p, &buf, &len, h) != 0);
        if (i == 0)
            YAZ_CHECK(xml_error_lines > 0);
        odr_destroy(o);
    }
    /* 31 lines in a period; allow for a slow machine */
    YAZ_CHECK(xml_error_lines <= 10 * 31);
    log_event_start(0, 0);
    yaz_log_xml_errors(0, 0);
}

static void tst_sru_echoed_args(void)
{
    ODR o = odr_createmem(ODR_ENCODE);
    Z_SOAP_Handler h[2] = {
        {YAZ_XMLNS_SRU_v1_1, 0, (Z_SOAP_fun) yaz_srw_codec},
        {0, 0, 0}
    };
    Z_HTTP_Request *hreq = z_get_HTTP_Request(o)->u.HTTP_Request;
    Z_SRW_PDU *sr = 0;
    Z_SOAP *soap = 0;
    char *charset = 0;
    Z_SRW_diagnostic *diag = 0;
    int num_diag = 0;
    char *content_buf = 0;
    int content_len = 0;
    int ret;

    /* x- names are echoed as elements; only proper names may be used */
    hreq->method = "GET";
    hreq->path = "/Default?version=1.2&query=a&x-ok=1"
        "&x-a></zs:a><forged/><zs:a=2&x-3=3&x-=4&x-b:c=5";
    ret = yaz_sru_decode(hreq, &sr, &soap, o, &charset, &diag, &num_diag);
    YAZ_CHECK_EQ(ret, 0);
    YAZ_CHECK(sr && sr->which == Z_SRW_searchRetrieve_request);
    YAZ_CHECK(soap && soap->which == Z_SOAP_generic);
    if (ret == 0 && sr && soap && soap->which == Z_SOAP_generic)
    {
        soap->u.generic->p =
            yaz_srw_get_pdu_e(o, Z_SRW_searchRetrieve_response, sr);
        ret = z_soap_codec_enc(o, &soap, &content_buf, &content_len, h, 0);
        YAZ_CHECK_EQ(ret, 0);
        YAZ_CHECK(content_buf != 0);
        if (ret == 0 && content_buf)
        {
            const char *xml = odr_strdupn(o, content_buf, content_len);
            xmlDocPtr doc = xmlParseMemory(content_buf, content_len);
            YAZ_CHECK(doc != 0);
            if (doc)
                xmlFreeDoc(doc);
            YAZ_CHECK(strstr(xml, "<zs:query>a</zs:query>") != 0);
            YAZ_CHECK(strstr(xml, "<zs:extraRequestData><zs:ok>1</zs:ok>"
                             "</zs:extraRequestData>") != 0);
            YAZ_CHECK(strstr(xml, "forged") == 0);
        }
    }
    odr_destroy(o);
}
#endif

static void tst_array_to_uri(void)
{
    ODR odr = odr_createmem(ODR_ENCODE);
    char **names;
    char **values;
    char *query_string;

    int r = yaz_uri_to_array("&", odr, &names, &values);
    YAZ_CHECK_EQ(r, 0);
    if (r == 0)
    {
        YAZ_CHECK(names[0] == 0);
        YAZ_CHECK(values[0] == 0);
    }
    r = yaz_uri_to_array("&&", odr, &names, &values);
    YAZ_CHECK_EQ(r, 0);
    if (r == 0)
    {
        yaz_array_to_uri(&query_string, odr, names, values);
        YAZ_CHECK(!strcmp(query_string, ""));

        YAZ_CHECK(names[0] == 0);
        YAZ_CHECK(values[0] == 0);
    }
    r = yaz_uri_to_array("a=AA&bb=%42B", odr, &names, &values);
    YAZ_CHECK_EQ(r, 2);
    if (r == 2)
    {
        YAZ_CHECK(names[0] && !strcmp(names[0], "a"));
        YAZ_CHECK(values[0] && !strcmp(values[0], "AA"));

        YAZ_CHECK(names[1] && !strcmp(names[1], "bb"));
        YAZ_CHECK(values[1] && !strcmp(values[1], "BB"));

        YAZ_CHECK(names[2] == 0);
        YAZ_CHECK(values[2] == 0);

        yaz_array_to_uri(&query_string, odr, names, values);
        YAZ_CHECK(!strcmp(query_string, "a=AA&bb=BB"));
    }
    r = yaz_uri_to_array("a=AA&bb&x", odr, &names, &values);
    YAZ_CHECK_EQ(r, 3);
    if (r == 3)
    {
        YAZ_CHECK(names[0] && !strcmp(names[0], "a"));
        YAZ_CHECK(values[0] && !strcmp(values[0], "AA"));

        YAZ_CHECK(names[1] && !strcmp(names[1], "bb"));
        YAZ_CHECK(values[1] && !strcmp(values[1], ""));

        YAZ_CHECK(names[2] && !strcmp(names[2], "x"));
        YAZ_CHECK(values[2] && !strcmp(values[1], ""));

        YAZ_CHECK(names[3] == 0);
        YAZ_CHECK(values[3] == 0);

        yaz_array_to_uri(&query_string, odr, names, values);
        YAZ_CHECK(!strcmp(query_string, "a=AA&bb=&x="));
    }

    r = yaz_uri_to_array("a=AA&bb=&x=", odr, &names, &values);
    YAZ_CHECK_EQ(r, 3);
    if (r == 3)
    {
        YAZ_CHECK(names[0] && !strcmp(names[0], "a"));
        YAZ_CHECK(values[0] && !strcmp(values[0], "AA"));

        YAZ_CHECK(names[1] && !strcmp(names[1], "bb"));
        YAZ_CHECK(values[1] && !strcmp(values[1], ""));

        YAZ_CHECK(names[2] && !strcmp(names[2], "x"));
        YAZ_CHECK(values[2] && !strcmp(values[1], ""));

        YAZ_CHECK(names[3] == 0);
        YAZ_CHECK(values[3] == 0);

        yaz_array_to_uri(&query_string, odr, names, values);
        YAZ_CHECK(!strcmp(query_string, "a=AA&bb=&x="));
    }

    r = yaz_uri_to_array("a=AA&&&bb&x&&", odr, &names, &values);
    YAZ_CHECK_EQ(r, 3);
    if (r == 3)
    {
        YAZ_CHECK(names[0] && !strcmp(names[0], "a"));
        YAZ_CHECK(values[0] && !strcmp(values[0], "AA"));

        YAZ_CHECK(names[1] && !strcmp(names[1], "bb"));
        YAZ_CHECK(values[1] && !strcmp(values[1], ""));

        YAZ_CHECK(names[2] && !strcmp(names[2], "x"));
        YAZ_CHECK(values[2] && !strcmp(values[2], ""));

        YAZ_CHECK(names[3] == 0);
        YAZ_CHECK(values[3] == 0);

        yaz_array_to_uri(&query_string, odr, names, values);
        YAZ_CHECK(!strcmp(query_string, "a=AA&bb=&x="));
    }

    /* incomplete escapes are kept as is; heap copy so that a read
       beyond the terminating NUL is seen by valgrind/ASan */
    query_string = xstrdup("a=%&b=%4&c=%");
    r = yaz_uri_to_array(query_string, odr, &names, &values);
    YAZ_CHECK_EQ(r, 3);
    if (r == 3)
    {
        YAZ_CHECK(names[0] && !strcmp(names[0], "a"));
        YAZ_CHECK(values[0] && !strcmp(values[0], "%"));

        YAZ_CHECK(names[1] && !strcmp(names[1], "b"));
        YAZ_CHECK(values[1] && !strcmp(values[1], "%4"));

        YAZ_CHECK(names[2] && !strcmp(names[2], "c"));
        YAZ_CHECK(values[2] && !strcmp(values[2], "%"));

        YAZ_CHECK(names[3] == 0);
        YAZ_CHECK(values[3] == 0);
    }
    xfree(query_string);

    /* names are checked, also the first one */
    YAZ_CHECK_EQ(yaz_uri_to_array("b=2&foo bar=1", odr, &names, &values), 0);
    YAZ_CHECK_EQ(yaz_uri_to_array("foo bar=1&b=2", odr, &names, &values), 0);
    YAZ_CHECK_EQ(yaz_uri_to_array("?foo bar=1", odr, &names, &values), 0);
    YAZ_CHECK_EQ(yaz_uri_to_array("foo\tbar=1", odr, &names, &values), 0);
    YAZ_CHECK_EQ(yaz_uri_to_array("foo\177=1", odr, &names, &values), 0);
    YAZ_CHECK_EQ(yaz_uri_to_array("\303\246=1", odr, &names, &values), 0);
    /* values are not */
    YAZ_CHECK_EQ(yaz_uri_to_array("a=b c&d=\303\246", odr, &names, &values),
                 2);

    odr_destroy(odr);
}

static int extra_args_count(const char *extra_args)
{
    ODR odr = odr_createmem(ODR_ENCODE);
    Z_SRW_PDU *sr = yaz_srw_get(odr, Z_SRW_searchRetrieve_request);
    Z_SRW_extra_arg *ea;
    int no = 0;

    yaz_encode_sru_extra(sr, odr, extra_args);
    for (ea = sr->extra_args; ea; ea = ea->next)
        no++;
    odr_destroy(odr);
    return no;
}

static void tst_encode_sru_extra(void)
{
    YAZ_CHECK_EQ(extra_args_count(0), 0);
    YAZ_CHECK_EQ(extra_args_count("x=1"), 1);
    YAZ_CHECK_EQ(extra_args_count("x=1&y=2"), 2);
    /* nothing to add */
    YAZ_CHECK_EQ(extra_args_count(""), 0);
    YAZ_CHECK_EQ(extra_args_count("?"), 0);
    YAZ_CHECK_EQ(extra_args_count("&"), 0);
    /* bad name */
    YAZ_CHECK_EQ(extra_args_count("x=1&foo bar=2"), 0);
    YAZ_CHECK_EQ(extra_args_count("foo bar=1"), 0);
}

static void tst_surrogate_diagnostics(void)
{
    const char *diagnostic = "<diagnostic xmlns=\""
        "http://www.loc.gov/zing/srw/diagnostic/\">"
        "<uri>info:srw/diagnostic/1/1</uri></diagnostic>";
    ODR o = odr_createmem(ODR_DECODE);
    WRBUF xml = wrbuf_alloc();
    Z_SRW_diagnostic *diag = 0;
    int num = 0;

    sru_decode_surrogate_diagnostics(diagnostic, strlen(diagnostic),
                                     &diag, &num, o);
    YAZ_CHECK_EQ(num, 1);
    YAZ_CHECK(diag && diag->uri
              && !strcmp(diag->uri, "info:srw/diagnostic/1/1"));

    /* with a document type declaration: refused, not parsed */
    diag = 0;
    num = 0;
    wrbuf_printf(xml, "<!DOCTYPE diagnostic [<!ENTITY %% a \"<?x y?>\">"
                 "%%a;]>%s", diagnostic);
    sru_decode_surrogate_diagnostics(wrbuf_buf(xml), wrbuf_len(xml),
                                     &diag, &num, o);
    YAZ_CHECK_EQ(num, 0);
    YAZ_CHECK(diag == 0);

    wrbuf_destroy(xml);
    odr_destroy(o);
}

static void tst_sru_surrogate(void)
{
    /* details is plain text and must not become markup in the record */
    const char *details = "x</details><script xmlns=\"http://www.w3.org/"
        "1999/xhtml\">alert(1)</script><details>R&D";
    ODR o = odr_createmem(ODR_ENCODE);
    Z_SRW_record record;

    yaz_mk_sru_surrogate(o, &record, 1, 66, details);
    YAZ_CHECK(record.recordData_buf != 0);
    if (record.recordData_buf)
    {
        YAZ_CHECK_EQ(record.recordData_len,
                     (int) strlen(record.recordData_buf));
        YAZ_CHECK(strstr(record.recordData_buf, " <details>x&lt;/details&gt;"
                         "&lt;script xmlns=&quot;http://www.w3.org/1999/xhtml"
                         "&quot;&gt;alert(1)&lt;/script&gt;&lt;details&gt;"
                         "R&amp;D</details>\n") != 0);
        YAZ_CHECK(strstr(record.recordData_buf, "<script") == 0);
#if YAZ_HAVE_XML2
        {
            Z_SRW_diagnostic *diag = 0;
            int num = 0;

            sru_decode_surrogate_diagnostics(record.recordData_buf,
                                             record.recordData_len,
                                             &diag, &num, o);
            YAZ_CHECK_EQ(num, 1);
            if (num == 1)
            {
                YAZ_CHECK(diag[0].uri &&
                          !strcmp(diag[0].uri, "info:srw/diagnostic/1/66"));
                YAZ_CHECK(diag[0].details &&
                          !strcmp(diag[0].details, details));
            }
        }
#endif
    }
    odr_destroy(o);
}

static void tst_sru_get_long_query(void)
{
    const char *tail = "&maximumRecords=1&x-access=public";
    ODR o = odr_createmem(ODR_ENCODE);
    Z_SRW_PDU *sr = yaz_srw_get_pdu(o, Z_SRW_searchRetrieve_request, "1.2");
    Z_HTTP_Request *hreq =
        z_get_HTTP_Request_uri(o, "http://localhost/db", 0, 0)->u.HTTP_Request;
    char query[5001];

    /* what comes after a long query must not be cut off */
    memset(query, 'x', sizeof(query) - 1);
    query[sizeof(query) - 1] = '\0';
    sr->u.request->query = query;
    sr->u.request->maximumRecords = odr_intdup(o, 1);
    yaz_encode_sru_extra(sr, o, "x-access=public");
    YAZ_CHECK_EQ(yaz_sru_get_encode(hreq, sr, o, 0), 0);
    const char *cp = strstr(hreq->path, query);
    YAZ_CHECK(cp && !strcmp(cp + strlen(query), tail));
    odr_destroy(o);
}

int main(int argc, char **argv)
{
    YAZ_CHECK_INIT(argc, argv);
#if YAZ_HAVE_XML2
    LIBXML_TEST_VERSION;
    tst_srw();
    tst_soap_namespaces();
    tst_record_namespaces();
    tst_scan_response_terms();
    tst_ucp_methods();
    tst_srw_facet_analysis();
    tst_srw_record_ns();
    tst_srw_record_realloc();
    tst_srw_record_data();
    tst_sru_basic_auth();
    tst_sru_charset();
    tst_surrogate_diagnostics();
    tst_srw_explain_response();
    tst_sru_proxy_facets();
    tst_scan_request();
    tst_stylesheet();
    tst_soap_fault();
    tst_srw_bad_text();
    tst_srw_record_xml();
    tst_srw_record_xml_ns();
    tst_xml_error_log();
    tst_sru_echoed_args();
#endif
    tst_array_to_uri();
    tst_encode_sru_extra();
    tst_sru_surrogate();
    tst_sru_get_long_query();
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

