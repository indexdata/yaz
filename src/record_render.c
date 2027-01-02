/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
/**
 * \file record_render.c
 * \brief Render Z39.50 records (NamePlusRecord)
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <assert.h>
#include <string.h>
#include <errno.h>
#include <limits.h>

#include <yaz/marcdisp.h>
#include <yaz/record_render.h>
#include <yaz/yaz-iconv.h>
#include <yaz/proto.h>
#include <yaz/oid_db.h>
#include <yaz/base64.h>
#include <yaz/xml_util.h>
#include <yaz/srw.h>
#include "sru-p.h"

#if YAZ_HAVE_XML2
#include <libxml/parser.h>
#include <libxml/xpath.h>
#include <libxml/xpathInternals.h>
#endif

static yaz_iconv_t iconv_create_charset(const char *record_charset,
                                        yaz_iconv_t *cd2,
                                        const char *marc_buf,
                                        int sz)
{
    char charset_buf[40];
    yaz_iconv_t cd = 0;
    char *from_set1 = 0;
    char *from_set2 = 0;
    char *to_set = "utf-8";
    if (record_charset && *record_charset)
    {
        char *cp = charset_buf;

        strncpy(charset_buf, record_charset, sizeof(charset_buf)-1);
        charset_buf[sizeof(charset_buf)-1] = '\0';

        from_set1 = cp;
        while (*cp && *cp != ',' && *cp != '/')
            cp++;
        if (*cp == '/')
        {
            *cp++ = '\0'; /* terminate from_set1 */
            from_set2 = cp;
            while (*cp && *cp != ',')
                cp++;
        }
        if (*cp == ',')
        {
            *cp++ = '\0';  /* terminate from_set1 or from_set2 */
            to_set = cp;
            while (*cp)
                cp++;
        }
    }

    if (from_set1)
    {
        if (yaz_marc_check_marc21_coding(from_set1, marc_buf, sz))
            from_set1 = "utf-8";
        cd = yaz_iconv_open(to_set, from_set1);
    }
    if (cd2)
    {
        if (from_set2)
            *cd2 = yaz_iconv_open(to_set, from_set2);
        else
            *cd2 = 0;
    }
    return cd;
}

static const char *return_marc_record(WRBUF wrbuf,
                                      int marc_type,
                                      size_t *len,
                                      const char *buf, int sz,
                                      const char *record_charset)
{
    yaz_iconv_t cd = iconv_create_charset(record_charset, 0, buf, sz);
    yaz_marc_t mt = yaz_marc_create();
    const char *ret_string = 0;

    if (cd)
        yaz_marc_iconv(mt, cd);
    yaz_marc_xml(mt, marc_type);
    if (yaz_marc_decode_wrbuf(mt, buf, sz, wrbuf) > 0)
    {
        *len = wrbuf_len(wrbuf);
        ret_string = wrbuf_cstr(wrbuf);
    }
    yaz_marc_destroy(mt);
    if (cd)
        yaz_iconv_close(cd);
    return ret_string;
}

static const char *return_opac_record(WRBUF wrbuf,
                                      int marc_type,
                                      size_t *len,
                                      Z_OPACRecord *opac_rec,
                                      const char *record_charset)
{
    yaz_iconv_t cd, cd2;
    const char *marc_buf = 0;
    int marc_sz = 0;
    yaz_marc_t mt = yaz_marc_create();

    if (opac_rec->bibliographicRecord)
    {
        Z_External *ext = opac_rec->bibliographicRecord;
        if (ext->which == Z_External_octet)
        {
            marc_buf = (const char *) ext->u.octet_aligned->buf;
            marc_sz = ext->u.octet_aligned->len;
        }
    }
    cd = iconv_create_charset(record_charset, &cd2, marc_buf, marc_sz);

    if (cd)
        yaz_marc_iconv(mt, cd);
    yaz_marc_xml(mt, marc_type);

    if (cd2)
        yaz_opac_decode_wrbuf2(mt, opac_rec, wrbuf, cd2);
    else
        yaz_opac_decode_wrbuf(mt, opac_rec, wrbuf);

    yaz_marc_destroy(mt);

    if (cd)
        yaz_iconv_close(cd);
    if (cd2)
        yaz_iconv_close(cd2);
    *len = wrbuf_len(wrbuf);
    return wrbuf_cstr(wrbuf);
}

static const char *return_string_record(WRBUF wrbuf,
                                        size_t *len,
                                        const char *buf, size_t sz,
                                        const char *record_charset)
{
    yaz_iconv_t cd = iconv_create_charset(record_charset, 0, 0, 0);

    if (cd)
    {
        wrbuf_iconv_write(wrbuf, cd, buf, sz);
        wrbuf_iconv_reset(wrbuf, cd);

        buf = wrbuf_cstr(wrbuf);
        sz = wrbuf_len(wrbuf);
        yaz_iconv_close(cd);
    }
    *len = sz;
    return buf;
}

static int has_iso2709_rs(const char *buf, size_t sz)
{
    return sz && memchr(buf, ISO2709_RS, sz);
}

/* returns whether buf is ISO2709, including a record that can not be read */
static int looks_like_iso2709(const char *buf, int sz)
{
    int v;
    return sz >= 24 && atoi_n_check(buf, 5, &v)
        && atoi_n_check(buf + 12, 5, &v);
}

static const char *return_record_wrbuf(WRBUF wrbuf, size_t *len,
                                       Z_NamePlusRecord *npr,
                                       int marctype, const char *charset)
{
    Z_External *r = (Z_External *) npr->u.databaseRecord;
    const Odr_oid *oid = r->direct_reference;

    wrbuf_rewind(wrbuf);
    /* render bibliographic record .. */
    if (r->which == Z_External_OPAC)
    {
        return return_opac_record(wrbuf, marctype, len,
                                  r->u.opac, charset);
    }
    if (r->which == Z_External_sutrs)
        return return_string_record(wrbuf, len,
                                    (char*) r->u.sutrs->buf,
                                    r->u.sutrs->len,
                                    charset);
    else if (r->which == Z_External_octet)
    {
        if (oid_oidcmp(oid, yaz_oid_recsyn_xml)
            && oid_oidcmp(oid, yaz_oid_recsyn_application_xml)
            && oid_oidcmp(oid, yaz_oid_recsyn_mab)
            && oid_oidcmp(oid, yaz_oid_recsyn_html))
        {
            const char *ret_buf = return_marc_record(
                wrbuf, marctype, len,
                (const char *) r->u.octet_aligned->buf,
                r->u.octet_aligned->len,
                charset);
            if (ret_buf)
                return ret_buf;
            /* not ISO2709. Return fail unless raw (ISO2709) is wanted */
            if (yaz_oid_is_iso2709(oid) && marctype != YAZ_MARC_ISO2709)
                return 0;
        }
        const char *buf = (const char *) r->u.octet_aligned->buf;
        int m_len, sz = r->u.octet_aligned->len;
        const char *res = return_string_record(wrbuf, len, buf, sz, charset);
        /* ISO2709 converted as text has wrong lengths, and the conversion may
           make terminators that split it in two records. So return fail */
        if (marctype == YAZ_MARC_ISO2709 && res != buf
            && (looks_like_iso2709(buf, sz)
                || ((yaz_oid_is_iso2709(oid)
                     || (sz >= 5 && atoi_n_check(buf, 5, &m_len)))
                    && (has_iso2709_rs(buf, sz)
                        || has_iso2709_rs(res, *len)))))
        {
            *len = 0;
            return 0;
        }
        return res;
    }
    else if (r->which == Z_External_grs1)
    {
        /* return_string_record appends the converted text to wrbuf, so
           the text to be converted must not live in wrbuf itself */
        WRBUF grs1_wrbuf = wrbuf_alloc();
        const char *ret_buf;

        yaz_display_grs1(grs1_wrbuf, r->u.grs1, 0);
        ret_buf = return_string_record(wrbuf, len,
                                       wrbuf_buf(grs1_wrbuf),
                                       wrbuf_len(grs1_wrbuf),
                                       charset);
        if (ret_buf == wrbuf_buf(grs1_wrbuf))
        {
            /* no conversion: result must outlive grs1_wrbuf */
            wrbuf_write(wrbuf, wrbuf_buf(grs1_wrbuf), wrbuf_len(grs1_wrbuf));
            ret_buf = wrbuf_cstr(wrbuf);
        }
        wrbuf_destroy(grs1_wrbuf);
        return ret_buf;
    }
    return 0;
}

static const char *get_record_format(WRBUF wrbuf, size_t *len,
                                     Z_NamePlusRecord *npr,
                                     int marctype, const char *charset,
                                     const char *format)
{
    const char *res = return_record_wrbuf(wrbuf, len, npr, marctype, charset);
#if YAZ_HAVE_XML2
    if (*format == '1')
    {
        /* try to XML format res */
        xmlKeepBlanksDefault(0); /* get get xmlDocFormatMemory to work! */
        xmlDocPtr doc = yaz_xml_parse_memory(res, *len);
        if (doc)
        {
            xmlChar *xml_mem;
            int xml_size;
            yaz_xml_dump_memory(doc, &xml_mem, &xml_size, 0, 1);
            if (xml_mem && xml_size >= 0)
            {
                wrbuf_rewind(wrbuf);
                wrbuf_write(wrbuf, (const char *) xml_mem, xml_size);
                res = wrbuf_cstr(wrbuf);
                *len = wrbuf_len(wrbuf);
            }
            xmlFree(xml_mem);
            xmlFreeDoc(doc);
        }
    }
#endif
    return res;
}

#if YAZ_HAVE_XML2
static int replace_node(NMEM nmem, xmlNode *ptr,
                        const char *type_spec, char *record_buf)
{
    int ret = -1;
    int len;
    int m_len;
    Z_NamePlusRecord *npr;
    size_t rec_len = strlen(record_buf);
    if (rec_len > INT_MAX)
        return ret;

    WRBUF wrbuf = wrbuf_alloc();
    ODR odr = odr_createmem(ODR_ENCODE);
    npr = odr_malloc(odr, sizeof(*npr));
    npr->which = Z_NamePlusRecord_databaseRecord;
    if (atoi_n_check(record_buf, 5, &m_len))
        npr->u.databaseRecord =
            z_ext_record_usmarc(odr, record_buf, (int) rec_len);
    else
        npr->u.databaseRecord =
            z_ext_record_xml(odr, record_buf, (int) rec_len);
    const char *res = yaz_record_render(npr, 0, wrbuf, type_spec, &len);
    if (res && len >= 0)
    {
        xmlDoc *doc = yaz_xml_parse_memory(res, len);
        /* Keep XML that cannot be embedded as text. */
        if (doc && yaz_xml_is_standalone(xmlDocGetRootElement(doc)))
        {
            xmlNode *nptr = yaz_xml_move_root(doc, ptr->doc);
            xmlReplaceNode(ptr, nptr);
        }
        else
        {
            xmlNode *nptr = yaz_xml_new_text(res, len);
            xmlReplaceNode(ptr, nptr);
        }
        if (doc)
            xmlFreeDoc(doc);
        ret = 0;
    }
    wrbuf_destroy(wrbuf);
    odr_destroy(odr);
    return ret;
}
#endif

static const char *base64_render(NMEM nmem, WRBUF wrbuf,
                                 const char *buf, int *len,
                                 const char *expr, const char *type_spec)
{
#if YAZ_HAVE_XML2
    xmlDocPtr doc = yaz_xml_parse_memory(buf, *len);
    if (doc)
    {
        xmlChar *buf_out;
        int len_out;
        xmlXPathContextPtr xpathCtx = xmlXPathNewContext(doc);
        if (xpathCtx)
        {
            xmlXPathObjectPtr xpathObj =
                xmlXPathEvalExpression((const xmlChar *) expr, xpathCtx);
            if (xpathObj)
            {
                xmlNodeSetPtr nodes = xpathObj->nodesetval;
                if (nodes)
                {
                    for (int i = 0; i < nodes->nodeNr; i++)
                    {
                        xmlNode *ptr = nodes->nodeTab[i];
                        if (ptr->type == XML_TEXT_NODE)
                        {
                            /* this node only; the text nodes that follow
                               are selected (or not) by the expression */
                            const char *input = ptr->content ?
                                (const char *) ptr->content : "";
                            char *output = nmem_malloc(
                                nmem, strlen(input) + 1);
                            if (yaz_base64decode(input, output) == 0)
                            {
                                if (!replace_node(nmem, ptr, type_spec, output))
                                {
                                    /* replacement OK */
                                    xmlFreeNode(ptr);
                                    /* unset below to avoid a bad reference in
                                       xmlXPathFreeObject below */
                                    nodes->nodeTab[i] = 0;
                                }
                            }
                        }
                    }
                }
                xmlXPathFreeObject(xpathObj);
            }
            xmlXPathFreeContext(xpathCtx);
        }
        yaz_xml_dump_memory(doc, &buf_out, &len_out, 0, 0);
        if (buf_out)
        {
            wrbuf_rewind(wrbuf);
            wrbuf_write(wrbuf, (const char *) buf_out, len_out);
            buf = wrbuf_cstr(wrbuf);
            *len = len_out;
        }
        xmlFreeDoc(doc);
        xmlFree(buf_out);
    }
#endif
    return buf;
}

/* Returns 1 if record is XML as it is, that is without conversion */
static int is_xml_record(Z_NamePlusRecord *npr)
{
#if YAZ_HAVE_XML2
    Z_External *r;

    if (npr->which != Z_NamePlusRecord_databaseRecord)
        return 0;
    r = npr->u.databaseRecord;
    if (r->which == Z_External_octet
        && (!oid_oidcmp(r->direct_reference, yaz_oid_recsyn_xml)
            || !oid_oidcmp(r->direct_reference,
                           yaz_oid_recsyn_application_xml)))
    {
        xmlDocPtr doc = yaz_xml_parse_memory(
            (const char *) r->u.octet_aligned->buf, r->u.octet_aligned->len);
        if (doc)
        {
            xmlFreeDoc(doc);
            return 1;
        }
    }
#endif
    return 0;
}

const char *yaz_record_render(Z_NamePlusRecord *npr, const char *schema,
                              WRBUF wrbuf,
                              const char *type_spec, int *len)
{
    const char *ret = 0;
    NMEM nmem = 0;
    char *base64_xpath = 0;
    size_t i;
    char type[40];
    char charset[40];
    char format[3];
    const char *cp = type_spec;
    size_t len0 = -1;
    const char *rec_charset = charset;

    for (i = 0; cp[i] && cp[i] != ';' && cp[i] != ' ' && i < sizeof(type)-1;
         i++)
        type[i] = cp[i];
    type[i] = '\0';
    charset[0] = '\0';
    format[0] = '\0';
    while (1)
    {
        while (cp[i] == ' ')
            i++;
        if (cp[i] != ';')
            break;
        i++;
        while (cp[i] == ' ')
            i++;
        if (!strncmp(cp + i, "charset=", 8))
        {
            size_t j = 0;
            i = i + 8; /* skip charset= */
            while (cp[i] == ' ')
                i++;
            for (j = 0; cp[i] && cp[i] != ';' && cp[i] != ' '; i++)
            {
                if (j < sizeof(charset)-1)
                    charset[j++] = cp[i];
            }
            charset[j] = '\0';
        }
        else if (!strncmp(cp + i, "format=", 7))
        {
            size_t j = 0;
            i = i + 7;
            while (cp[i] == ' ')
                i++;
            for (j = 0; cp[i] && cp[i] != ';' && cp[i] != ' '; i++)
            {
                if (j < sizeof(format)-1)
                    format[j++] = cp[i];
            }
            format[j] = '\0';
        }
        else if (!strncmp(cp + i, "base64=", 7))
        {
            i = i + 7;
            while (cp[i] == ' ')
                i++;
            size_t i0 = i;
            while (cp[i] && cp[i] != ';')
                i++;

            nmem = nmem_create();
            base64_xpath = nmem_strdupn(nmem, cp + i0, i - i0);
        }
    }
    /* With base64, charset is for the records inside the XML. The XML has its
       own encoding. Converting that could make markup of text: @003C of
       danMARC becomes < */
    if (base64_xpath && *charset && is_xml_record(npr))
        rec_charset = "";
    if (!strcmp(type, "database"))
    {
        len0 = (npr->databaseName ? strlen(npr->databaseName) : 0);
        ret = npr->databaseName;
    }
    else if (!strcmp(type, "schema"))
    {
        len0 = schema ? strlen(schema) : 0;
        ret = schema;
    }
    else if (!strcmp(type, "syntax"))
    {
        const char *desc = 0;
        if (npr->which == Z_NamePlusRecord_databaseRecord)
        {
            Z_External *r = (Z_External *) npr->u.databaseRecord;
            desc = yaz_oid_to_string(yaz_oid_std(), r->direct_reference, 0);
        }
        if (!desc)
            desc = "none";
        len0 = strlen(desc);
        ret = desc;
    }
    if (npr->which != Z_NamePlusRecord_databaseRecord)
        ;
    else if (!strcmp(type, "render"))
    {
        ret = get_record_format(wrbuf, &len0, npr, YAZ_MARC_LINE,
                                rec_charset, format);
    }
    else if (!strcmp(type, "xml"))
    {
        ret = get_record_format(wrbuf, &len0, npr, YAZ_MARC_MARCXML,
                                rec_charset, format);
    }
    else if (!strcmp(type, "txml"))
    {
        ret = get_record_format(wrbuf, &len0, npr, YAZ_MARC_TURBOMARC,
                                rec_charset, format);
    }
    else if (!strcmp(type, "json"))
    {
        ret = get_record_format(wrbuf, &len0, npr, YAZ_MARC_JSON,
                                rec_charset, format);
    }
    else if (!strcmp(type, "raw"))
    {
        ret = get_record_format(wrbuf, &len0, npr, YAZ_MARC_ISO2709,
                                rec_charset, format);
    }
    else if (!strcmp(type, "ext"))
    {
        ret = (const char *) npr->u.databaseRecord;
    }
    else if (!strcmp(type, "opac"))
    {
        if (npr->u.databaseRecord->which == Z_External_OPAC)
            ret = get_record_format(wrbuf, &len0, npr, YAZ_MARC_MARCXML,
                                rec_charset, format);
    }

    if (base64_xpath && len0 != -1 && len0 <= INT_MAX)
    {
        int blen = (int) len0;
        char *type_spec = nmem_malloc(nmem,
                                      strlen(type) + strlen(charset) + 11);
        strcpy(type_spec, type);
        if (*charset)
        {
            strcat(type_spec, "; charset=");
            strcat(type_spec, charset);
        }
        ret = base64_render(nmem, wrbuf, ret, &blen, base64_xpath, type_spec);
        len0 = blen;
    }
    nmem_destroy(nmem);
    if (len)
    {
        if (!ret)
            *len = 0;
        else if (len0 == (size_t) (-1))
            *len = -1;
        else if (len0 < INT_MAX)
            *len = (int) len0;
        else
            *len = INT_MAX;
    }
    return ret;
}

/*
 * Local variables:
 * c-basic-offset: 4
 * c-file-style: "Stroustrup"
 * indent-tabs-mode: nil
 * End:
 * vim: shiftwidth=4 tabstop=8 expandtab
 */

