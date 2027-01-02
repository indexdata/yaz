/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
/**
 * \file xml_add.c
 * \brief XML node creation utilities
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <stdio.h>

#include <yaz/srw.h>
#include <yaz/snprintf.h>
#include <yaz/wrbuf.h>
#include <yaz/yaz-iconv.h>

#if YAZ_HAVE_XML2
#include <libxml/chvalid.h>
#include "sru-p.h"
#include <yaz/xml_util.h>

void add_XML_n(xmlNodePtr ptr, const char *elem, char *val, int len,
               xmlNsPtr ns_ptr)
{
    if (val)
    {
        xmlDocPtr doc = yaz_xml_parse_memory(val, len);
        if (doc)
        {
            xmlNodePtr t = xmlDocGetRootElement(doc);
            /* The embedded root must be well-formed by itself. */
            if (yaz_xml_is_standalone(t))
            {
                xmlNodePtr c = xmlNewChild(ptr, ns_ptr, BAD_CAST elem, 0);
                xmlAddChild(c, yaz_xml_move_root(doc, ptr->doc));
            }
            xmlFreeDoc(doc);
        }
    }
}

/* Libxml2 does not check the content of text nodes and writes it as is.
   So val (from records, indexes, ..) is only used verbatim if it consists
   of XML characters in UTF-8. Otherwise, each offending byte/character
   is replaced by U+FFFD to keep the document well-formed */
static xmlNodePtr new_text(const char *val, int len)
{
    WRBUF w = 0;
    xmlNodePtr t;
    int i = 0, start = 0;

    while (i < len && val[i])
    {
        size_t no_read;
        int error = 0;
        unsigned long c = yaz_read_UTF8_char((const unsigned char *) val + i,
                                             len - i, &no_read, &error);
        if (no_read && xmlIsCharQ(c))
            i += no_read;
        else
        {
            if (!w)
                w = wrbuf_alloc();
            wrbuf_write(w, val + start, i - start);
            wrbuf_puts(w, "\xef\xbf\xbd");
            i += no_read ? no_read : 1;
            start = i;
        }
    }
    if (!w)
        return xmlNewTextLen(BAD_CAST val, len);
    wrbuf_write(w, val + start, i - start);
    t = xmlNewText(BAD_CAST wrbuf_cstr(w));
    wrbuf_destroy(w);
    return t;
}

xmlNodePtr add_xsd_string_n(xmlNodePtr ptr, const char *elem, const char *val,
                            int len)
{
    if (val)
    {
        xmlNodePtr c = xmlNewChild(ptr, 0, BAD_CAST elem, 0);
        xmlNodePtr t = new_text(val, len);
        xmlAddChild(c, t);
        return t;
    }
    return 0;
}

xmlNodePtr add_xsd_string_ns(xmlNodePtr ptr, const char *elem, const char *val,
                             xmlNsPtr ns_ptr)
{
    if (val)
    {
        xmlNodePtr c = xmlNewChild(ptr, ns_ptr, BAD_CAST elem, 0);
        xmlNodePtr t = new_text(val, xmlStrlen(BAD_CAST val));
        xmlAddChild(c, t);
        return t;
    }
    return 0;
}

xmlNodePtr add_xsd_string(xmlNodePtr ptr, const char *elem, const char *val)
{
    return add_xsd_string_ns(ptr, elem, val, 0);
}

void add_xsd_integer(xmlNodePtr ptr, const char *elem,
                            const Odr_int *val)
{
    if (val)
    {
        char str[40];
        yaz_snprintf(str, sizeof str, ODR_INT_PRINTF, *val);
        xmlNewTextChild(ptr, 0, BAD_CAST elem, BAD_CAST str);
    }
}

#endif

/*
 * Local variables:
 * c-basic-offset: 4
 * c-file-style: "Stroustrup"
 * indent-tabs-mode: nil
 * End:
 * vim: shiftwidth=4 tabstop=8 expandtab
 */

