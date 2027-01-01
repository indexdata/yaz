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
