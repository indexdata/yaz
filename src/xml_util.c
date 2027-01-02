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
#include <string.h>
#include <yaz/srw.h>
#include <yaz/wrbuf.h>
#include <yaz/xml_util.h>
#include <yaz/yaz-iconv.h>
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

size_t yaz_xml_text_len(const char *buf, size_t len)
{
    size_t i = 0;

    while (i < len && buf[i])
    {
        size_t no_read;
        int error = 0;
        unsigned long c = yaz_read_UTF8_char((const unsigned char *) buf + i,
                                             len - i, &no_read, &error);
        if (no_read == 0 || !xmlIsCharQ(c))
            break;
        i += no_read;
    }
    return i;
}

void yaz_xml_fix_text(WRBUF w)
{
    size_t i = yaz_xml_text_len(wrbuf_buf(w), wrbuf_len(w));
    WRBUF org;
    const char *buf;

    if (i == wrbuf_len(w))
        return;
    org = wrbuf_alloc();
    wrbuf_write(org, wrbuf_buf(w), wrbuf_len(w));
    buf = wrbuf_cstr(org);
    wrbuf_rewind(w);
    wrbuf_write(w, buf, i);
    while (buf[i])
    {
        size_t no_read, len = wrbuf_len(org) - i;
        int error = 0;

        yaz_read_UTF8_char((const unsigned char *) buf + i, len,
                           &no_read, &error);
        wrbuf_puts(w, "\xef\xbf\xbd");
        i += no_read ? no_read : 1;
        len = yaz_xml_text_len(buf + i, wrbuf_len(org) - i);
        wrbuf_write(w, buf + i, len);
        i += len;
    }
    wrbuf_destroy(org);
}

xmlNodePtr yaz_xml_new_text(const char *val, int len)
{
    size_t i = yaz_xml_text_len(val, len);
    WRBUF w;
    xmlNodePtr t;

    if (i == (size_t) len || !val[i])
        return xmlNewTextLen(BAD_CAST val, len);
    w = wrbuf_alloc();
    wrbuf_write(w, val, len);
    yaz_xml_fix_text(w);
    t = xmlNewText(BAD_CAST wrbuf_cstr(w));
    wrbuf_destroy(w);
    return t;
}

/* Returns 1 if ASCII characters are the same in the encoding */
static int has_ascii(xmlCharEncodingHandlerPtr handler)
{
    xmlBufferPtr in = xmlBufferCreate(), out = xmlBufferCreate();
    char ascii[] = "\t\n\r";
    int ok;

    xmlBufferAdd(in, BAD_CAST ascii, 3);
    for (ascii[0] = ' '; ascii[0] < 127; ascii[0]++)
        xmlBufferAdd(in, BAD_CAST ascii, 1);
    ok = xmlCharEncOutFunc(handler, out, in) >= 0
        && xmlBufferLength(out) == 3 + 127 - ' '
        && !memcmp(xmlBufferContent(out), "\t\n\r !\"#$%&'()*+,-./", 19);
    for (int i = 3; ok && i < xmlBufferLength(out); i++)
        ok = xmlBufferContent(out)[i] == ' ' + i - 3;
    xmlBufferFree(in);
    xmlBufferFree(out);
    return ok;
}

/* Converts UTF-8 to an encoding that has ASCII. Characters that it lacks are
   written as references. Returns 1 if there are none of these, 0 if there
   are some, and -1 if the encoding can not be used for the text.
   Each character is converted by itself. When given more, libxml2 before
   2.14 moves the rest of the text for each one that is missing. A result
   that looks like ASCII is not used: iconv may use a similar character. If
   there is no result, iconv dropped the character, or keeps it in order to
   combine it with the next one, and would write it later */
static int encode_utf8(WRBUF w, xmlCharEncodingHandlerPtr handler,
                          const char *buf, size_t len)
{
    xmlBufferPtr in = xmlBufferCreate(), out = xmlBufferCreate();
    size_t i = 0;
    int ret = 1;

    while (i < len)
    {
        size_t start = i, no_read;
        int error = 0, ok;
        unsigned long c;

        while (i < len && !(buf[i] & 0x80))
            i++;
        wrbuf_write(w, buf + start, i - start);
        if (i == len)
            break;
        c = yaz_read_UTF8_char((const unsigned char *) buf + i, len - i,
                               &no_read, &error);
        if (no_read == 0)
            no_read = 1;
        xmlBufferEmpty(in);
        xmlBufferEmpty(out);
        xmlBufferAdd(in, BAD_CAST buf + i, (int) no_read);
        ok = xmlCharEncOutFunc(handler, out, in) >= 0;
        if (ok && xmlBufferLength(out) == 0)
        {
            ret = -1;
            break;
        }
        if (ok && (xmlBufferContent(out)[0] & 0x80))
            wrbuf_write(w, (const char *) xmlBufferContent(out),
                        xmlBufferLength(out));
        else
        {
            wrbuf_printf(w, "&#%lu;", c);
            ret = 0;
        }
        i += no_read;
    }
    xmlBufferFree(in);
    xmlBufferFree(out);
    return ret;
}

/* Writes doc in the encoding of handler. Returns 0 if that is not possible */
static int dump_encoded(xmlDocPtr doc, xmlChar **mem, int *size,
                        xmlCharEncodingHandlerPtr handler,
                        const char *encoding, int format,
                        const xmlChar *plain, int plain_size)
{
    static const char decl[] = "encoding=\"UTF-8\"";
    WRBUF w = wrbuf_alloc();
    xmlChar *utf8 = 0;
    int ok = 0, utf8_size = 0;

    /* names, comments and the like are the same in plain, which has
       references for the rest. They can not be written as references */
    if (encode_utf8(w, handler, (const char *) plain, plain_size) == 1)
        xmlDocDumpFormatMemoryEnc(doc, &utf8, &utf8_size, "UTF-8", format);
    if (utf8)
    {
        const char *buf = (const char *) utf8;
        const char *cp = strstr(buf, decl);
        if (cp)
        {
            wrbuf_rewind(w);
            wrbuf_write(w, buf, cp - buf);
            wrbuf_printf(w, "encoding=\"%s\"", encoding);
            cp += strlen(decl);
            if (encode_utf8(w, handler, cp, utf8_size - (cp - buf)) >= 0
                && wrbuf_len(w) <= INT_MAX)
            {
                *size = (int) wrbuf_len(w);
                *mem = xmlStrndup(BAD_CAST wrbuf_buf(w), *size);
                ok = *mem != 0;
            }
        }
        xmlFree(utf8);
    }
    wrbuf_destroy(w);
    return ok;
}

void yaz_xml_dump_memory(xmlDocPtr doc, xmlChar **mem, int *size,
                         const char *encoding, int format)
{
    xmlChar *doc_encoding = (xmlChar *) doc->encoding;
    const char *enc = encoding ? encoding : (const char *) doc_encoding;
    xmlCharEncodingHandlerPtr handler = 0;
    xmlChar *plain = 0;
    int plain_size = 0;

    *mem = 0;
    *size = 0;
    if (!enc || !xmlStrcasecmp(BAD_CAST enc, BAD_CAST "UTF-8")
        || !xmlStrncasecmp(BAD_CAST enc, BAD_CAST "UTF-16", 6))
    {   /* these have all characters */
        xmlDocDumpFormatMemoryEnc(doc, mem, size, enc, format);
        return;
    }
    handler = xmlFindCharEncodingHandler(enc);
    if (encoding && !handler)
        return;
    doc->encoding = 0;
    xmlDocDumpFormatMemory(doc, &plain, &plain_size, format);
    doc->encoding = doc_encoding;
    if (plain && plain_size >= 0 && handler && has_ascii(handler)
        && dump_encoded(doc, mem, size, handler, enc, format,
                        plain, plain_size))
        xmlFree(plain);
    else
    {
        *mem = plain;
        *size = plain_size;
    }
    if (handler)
        xmlCharEncCloseFunc(handler);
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
