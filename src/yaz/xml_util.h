/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
/** \file
    \brief XML utilities
*/

#ifndef YAZ_XML_UTIL_H
#define YAZ_XML_UTIL_H

#include <stddef.h>
#include <yaz/yconfig.h>
#include <yaz/xmltypes.h>

YAZ_BEGIN_CDECL

#if YAZ_HAVE_XML2

/** \brief parses XML from a source that is not trusted
    \param buf XML document
    \param len length of document in bytes
    \returns document (to be freed with xmlFreeDoc) or NULL on failure

    To be used for protocol messages and records from a peer or a database.
    Fails if the document is not well-formed, if it has a document type
    declaration, or if len exceeds INT_MAX. Nothing of a DTD is parsed: it
    makes the cost of a document out of proportion to its size. So the tree
    has no entity references either, which XSLT and XPath can not handle
    safely.
*/
YAZ_EXPORT
xmlDocPtr yaz_xml_parse_memory(const char *buf, size_t len);

/** \brief writes XML document to memory
    \param doc XML document
    \param mem result (to be freed with xmlFree). NULL on failure, such as an
    encoding that is not known
    \param size size of result in bytes
    \param encoding encoding of result. If NULL, that of doc is used
    \param format whether to indent, as for xmlDocDumpFormatMemory

    Same as xmlDocDumpFormatMemoryEnc, but takes linear time also if the
    encoding lacks many of the characters. The result has no encoding
    declaration and is UTF-8 in two cases: if the encoding is not a superset
    of ASCII (UTF-16 is supported, but not UTF-7 or UTF-32), or if the
    document can not be written in it one character at a time, such as when
    the name of an element can not, or if characters are combined, as for
    EUC-JISX0213.
*/
YAZ_EXPORT
void yaz_xml_dump_memory(xmlDocPtr doc, xmlChar **mem, int *size,
                         const char *encoding, int format);

#endif
YAZ_END_CDECL

#endif

/*
 * Local variables:
 * c-basic-offset: 4
 * c-file-style: "Stroustrup"
 * indent-tabs-mode: nil
 * End:
 * vim: shiftwidth=4 tabstop=8 expandtab
 */
