/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
/**
 * \file xml_util.c
 * \brief Private XML utilities
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <limits.h>
#include "xml_util.h"

#if YAZ_HAVE_XML2
#include <libxml/parserInternals.h>

xmlDocPtr yaz_xml_parse_memory(const char *buf, size_t len)
{
    if (len > INT_MAX)
        return NULL;
    return xmlParseMemory(buf, (int) len);
}

/* SAX internalSubset: called when the name of the document type is read
   and before any of its declarations are */
static void refuse_doctype(void *ctx, const xmlChar *name,
                           const xmlChar *external_id,
                           const xmlChar *system_id)
{
    xmlParserCtxtPtr ctxt = (xmlParserCtxtPtr) ctx;

    ctxt->wellFormed = 0;
    xmlStopParser(ctxt);
}

xmlDocPtr yaz_xml_parse_memory_no_dtd(const char *buf, size_t len)
{
    xmlDocPtr doc;
    xmlParserCtxtPtr ctxt;

    if (len > INT_MAX)
        return NULL;
    /* as xmlParseMemory, except for the SAX handler */
    xmlInitParser();
    ctxt = xmlCreateMemoryParserCtxt(buf, (int) len);
    if (!ctxt)
        return NULL;
    ctxt->sax->internalSubset = refuse_doctype;
    xmlParseDocument(ctxt);
    doc = ctxt->myDoc;
    ctxt->myDoc = NULL;
    if (!ctxt->wellFormed)
    {
        xmlFreeDoc(doc);
        doc = NULL;
    }
    xmlFreeParserCtxt(ctxt);
    return doc;
}

static int has_entity_ref(const xmlNode *ptr)
{
    const xmlAttr *attr;
    const xmlNode *c;

    if (!ptr)
        return 0;
    if (ptr->type == XML_ENTITY_REF_NODE)
        return 1;
    if (ptr->type != XML_ELEMENT_NODE)
        return 0;
    for (attr = ptr->properties; attr; attr = attr->next)
        for (c = attr->children; c; c = c->next)
            if (has_entity_ref(c))
                return 1;
    for (c = ptr->children; c; c = c->next)
        if (has_entity_ref(c))
            return 1;
    return 0;
}
/* Check the serialized root without its DTD. In particular, namespace
   values can serialize badly even when there are no entity-ref nodes. */
int yaz_xml_is_standalone(xmlNodePtr root)
{
    xmlBufferPtr buf;
    xmlOutputBufferPtr out;
    xmlParserCtxtPtr ctxt;
    xmlDocPtr doc;
    int ok = 0;

    if (!root || has_entity_ref(root))
        return 0;
    buf = xmlBufferCreate();
    if (!buf)
        return 0;
    /* Not xmlNodeDump: when memory runs out it leaves buf with content
       that is already freed. An output buffer only appends to buf and
       reports the failure on close. Grow buf by doubling, since the
       output arrives in small pieces. */
    xmlBufferSetAllocationScheme(buf, XML_BUFFER_ALLOC_DOUBLEIT);
    out = xmlOutputBufferCreateBuffer(buf, 0);
    if (out)
        xmlNodeDumpOutput(out, root->doc, root, 0, 0, 0);
    if (out && xmlOutputBufferClose(out) >= 0)
    {
        ctxt = xmlNewParserCtxt();
        if (ctxt)
        {
            /* Do not expand entities or load external DTDs. */
            doc = xmlCtxtReadMemory(ctxt, (const char *) xmlBufferContent(buf),
                                    xmlBufferLength(buf), 0, 0,
                                    XML_PARSE_NONET | XML_PARSE_NOERROR |
                                    XML_PARSE_NOWARNING);
            ok = doc && ctxt->wellFormed && ctxt->nsWellFormed;
            xmlFreeDoc(doc);
            xmlFreeParserCtxt(ctxt);
        }
    }
    xmlBufferFree(buf);
    return ok;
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
