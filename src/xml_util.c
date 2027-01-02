/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
/**
 * \file xml_util.c
 * \brief XML utilities
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <limits.h>
#include <yaz/srw.h>
#include <yaz/xml_util.h>
#include "sru-p.h"

#if YAZ_HAVE_XML2
#include <libxml/parserInternals.h>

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

xmlDocPtr yaz_xml_parse_memory(const char *buf, size_t len)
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
    /* Without recovery, libxml2 makes no SAX calls after an error, but goes
       on parsing. An error before the DTD would then let the DTD through.
       The document is not well-formed, so it is refused below anyway. */
#if LIBXML_VERSION >= 21400
    xmlCtxtSetOptions(ctxt, xmlCtxtGetOptions(ctxt) | XML_PARSE_RECOVER);
#else
    ctxt->recovery = 1;
#endif
    xmlParseDocument(ctxt);
    doc = ctxt->myDoc;
    ctxt->myDoc = NULL;
    /* at a limit for memory the parser stops, but it may leave wellFormed as
       it is, also if there is no root element yet */
    if (!ctxt->wellFormed || ctxt->errNo == XML_ERR_NO_MEMORY)
    {
        xmlFreeDoc(doc);
        doc = NULL;
    }
    xmlFreeParserCtxt(ctxt);
    return doc;
}

/* Check the serialized root. In particular, libxml2 does not escape
   namespace values, and accepts prefixes that are not declared. */
int yaz_xml_is_standalone(xmlNodePtr root)
{
    xmlBufferPtr buf;
    xmlOutputBufferPtr out;
    xmlParserCtxtPtr ctxt;
    xmlDocPtr doc;
    int ok = 0;

    if (!root)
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

xmlNodePtr yaz_xml_move_root(xmlDocPtr doc, xmlDocPtr dest)
{
    xmlNodePtr root = xmlDocGetRootElement(doc);
    xmlNsPtr *last = &doc->oldNs;

    /* names may be part of the dictionary. Our parser does not make one */
    if (!dest || doc->dict)
        return xmlDocCopyNode(root, dest, 1);
    xmlUnlinkNode(root);
    xmlSetTreeDoc(root, dest);
    /* doc has the namespace of xml:lang etc. Give that to dest too */
    while (*last)
        last = &(*last)->next;
    *last = dest->oldNs;
    dest->oldNs = doc->oldNs;
    doc->oldNs = 0;
    return root;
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
