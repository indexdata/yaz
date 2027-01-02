/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */

/**
 * \file marc_read_sax.c
 * \brief Implements reading of MARCXML using SAX parsing.
 */

#if HAVE_CONFIG_H
#include <config.h>
#endif
#include <stdio.h>
#include <yaz/log.h>
#include <yaz/marc_sax.h>
#include <yaz/wrbuf.h>
#include <yaz/nmem_xml.h>

#define MAX_IND 9

#if YAZ_HAVE_XML2

struct yaz_marc_sax_t_
{
    xmlSAXHandler saxHandler;
    void (*cb_func)(yaz_marc_t, void *);
    void *cb_data;
    yaz_marc_t mt;
    WRBUF cdata;
    WRBUF tag;
    WRBUF indicators;
    int indicator_length;
    int have_leader;
    int invalid_record;
};

static int get_attribute(const char *name, int nb_attributes, const xmlChar **attributes, WRBUF result)
{
    for (int i = 0; i < nb_attributes; i++)
    {
        if (strcmp(name, (const char *)attributes[5 * i]) == 0)
        {
            const char *buf = (const char *)attributes[5 * i + 3];
            const char *end = (const char *)attributes[5 * i + 4];
            size_t len = end - buf;
            for (size_t i = 0; i < len; i++) {
                wrbuf_putc(result, buf[i]);
                if (i + 4 < len && buf[i] == '&'
                     && buf[i+1] == '#' && buf[i+2] == '3' && buf[i+3] == '8' && buf[i+4] == ';')
                    i += 4;
            }
            return 1;
        }
    }
    return 0;
}

static void get_indicators(yaz_marc_sax_t ctx, int nb_attributes, const xmlChar **attributes)
{
    char ind_cstr[5];
    strcpy(ind_cstr, "indX");
    wrbuf_rewind(ctx->indicators);
    for (int i = 0; i < ctx->indicator_length; i++)
    {
        ind_cstr[3] = '1' + i;
        if (!get_attribute(ind_cstr, nb_attributes, attributes, ctx->indicators))
            wrbuf_putc(ctx->indicators, ' ');
    }
}

/* Called before anything else in a document. startDocument can not be used,
   as it is not called if the XML declaration is bad, but text may follow */
static void yaz_set_document_locator(void *vp, xmlSAXLocatorPtr loc)
{
    yaz_marc_sax_t ctx = vp;
    /* a document starts outside a record, also if the one before it
       stopped inside a record */
    ctx->have_leader = 0;
    ctx->invalid_record = 1;
    wrbuf_rewind(ctx->cdata);
}

static void yaz_start_element_ns(void *vp,
              const xmlChar *localname, const xmlChar *prefix,
              const xmlChar *URI, int nb_namespaces, const xmlChar **namespaces,
              int nb_attributes, int nb_defaulted, const xmlChar **attributes)
{
    yaz_marc_sax_t ctx = vp;

    /* leave out defaults from a DTD, which libxml2 puts last. Otherwise
       each element would get its own copy of them */
    nb_attributes -= nb_defaulted;
    wrbuf_rewind(ctx->cdata);
    if (strcmp((const char *)localname, "record") == 0)
    {
        yaz_marc_reset(ctx->mt);
        ctx->indicator_length = 0;
        ctx->have_leader = 0;
        ctx->invalid_record = 0;
        return;
    }
    if (!ctx->have_leader &&
        (!strcmp((const char *)localname, "controlfield") ||
         !strcmp((const char *)localname, "datafield") ||
         !strcmp((const char *)localname, "subfield")))
        ctx->invalid_record = 1;
    if (ctx->invalid_record)
        return;
    if (strcmp((const char *)localname, "controlfield") == 0)
    {
        wrbuf_rewind(ctx->tag);
        get_attribute("tag", nb_attributes, attributes, ctx->tag);
    }
    else if (strcmp((const char *)localname, "datafield") == 0)
    {
        wrbuf_rewind(ctx->tag);
        get_attribute("tag", nb_attributes, attributes, ctx->tag);
        get_indicators(ctx, nb_attributes, attributes);
        yaz_marc_add_datafield(ctx->mt, wrbuf_cstr(ctx->tag),
                               wrbuf_buf(ctx->indicators), wrbuf_len(ctx->indicators));
    }
    else if (strcmp((const char *)localname, "subfield") == 0)
    {
        get_attribute("code", nb_attributes, attributes, ctx->cdata);
    }
}

static void yaz_end_element_ns(void *vp, const xmlChar *localname,
                               const xmlChar *prefix, const xmlChar *URI)
{
    yaz_marc_sax_t ctx = vp;
    if (strcmp((const char *)localname, "record") == 0)
    {
        if (ctx->have_leader && !ctx->invalid_record)
            ctx->cb_func(ctx->mt, ctx->cb_data);
        /* record complete: ignore content until the next record start,
           so that the end of an enclosing record does not deliver again */
        ctx->have_leader = 0;
        ctx->invalid_record = 1;
        wrbuf_rewind(ctx->cdata);
        return;
    }
    if (ctx->invalid_record)
    {
        wrbuf_rewind(ctx->cdata);
        return;
    }
    if (strcmp((const char *)localname, "leader") == 0)
    {
        int identifier_length;
        int base_address;
        int length_data_entry;
        int length_starting;
        int length_implementation;
        if (wrbuf_len(ctx->cdata) != 24)
        {
            ctx->invalid_record = 1;
            wrbuf_rewind(ctx->cdata);
            return;
        }
        yaz_marc_set_leader(ctx->mt, wrbuf_cstr(ctx->cdata),
                            &ctx->indicator_length, &identifier_length, &base_address,
                            &length_data_entry, &length_starting, &length_implementation);
        ctx->have_leader = 1;
    }
    else if (strcmp((const char *)localname, "controlfield") == 0)
    {
        yaz_marc_add_controlfield(ctx->mt, wrbuf_cstr(ctx->tag),
                                  wrbuf_buf(ctx->cdata), wrbuf_len(ctx->cdata));
        /* tag belongs to this element only; an enclosing controlfield
           must not add it again */
        wrbuf_rewind(ctx->tag);
    }
    else if (strcmp((const char *)localname, "subfield") == 0)
    {
        yaz_marc_add_subfield(ctx->mt, wrbuf_buf(ctx->cdata), wrbuf_len(ctx->cdata));
    }
    wrbuf_rewind(ctx->cdata);
}

static void yaz_characters(void *vp, const xmlChar *text, int len)
{
    yaz_marc_sax_t ctx = vp;
    /* After an error there may be text, but no tags that clear cdata. So
       do not keep text outside a record */
    if (!ctx->invalid_record)
        wrbuf_write(ctx->cdata, (const char *)text, len);
}

yaz_marc_sax_t yaz_marc_sax_new(yaz_marc_t mt, void (*cb)(yaz_marc_t, void *), void *cb_data)
{
    yaz_marc_sax_t ctx = xmalloc(sizeof(*ctx));

    ctx->mt = mt;
    ctx->indicator_length = 0;
    ctx->have_leader = 0;
    ctx->invalid_record = 1; /* no record start tag seen so far */
    ctx->cb_data = cb_data;
    ctx->cb_func = cb;
    ctx->cdata = wrbuf_alloc();
    ctx->tag = wrbuf_alloc();
    ctx->indicators = wrbuf_alloc();
    memset(&ctx->saxHandler, 0, sizeof(ctx->saxHandler));
    ctx->saxHandler.initialized = XML_SAX2_MAGIC;
    ctx->saxHandler.setDocumentLocator = yaz_set_document_locator;
    ctx->saxHandler.startElementNs = yaz_start_element_ns;
    ctx->saxHandler.endElementNs = yaz_end_element_ns;
    ctx->saxHandler.characters = yaz_characters;
    return ctx;
}

xmlSAXHandlerPtr yaz_marc_sax_get_handler(yaz_marc_sax_t ctx)
{
    return &ctx->saxHandler;
}

void yaz_marc_sax_destroy(yaz_marc_sax_t ctx)
{
    wrbuf_destroy(ctx->indicators);
    wrbuf_destroy(ctx->cdata);
    wrbuf_destroy(ctx->tag);
    xfree(ctx);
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
