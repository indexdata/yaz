/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */

/** \file xmlquery.h
    \brief Query / XML conversions
*/

#ifndef YAZ_XMLQUERY_H
#define YAZ_XMLQUERY_H

#include <yaz/yconfig.h>
#include <yaz/proto.h>
#include <yaz/xmltypes.h>

YAZ_BEGIN_CDECL

/** Size charged for one operator, operand or attribute value of a query. */
#define YAZ_QUERY2XML_NODE_SIZE 1024
/** Largest query, measured that way, that is converted to XML. */
#define YAZ_QUERY2XML_MAX_SIZE (65536 * YAZ_QUERY2XML_NODE_SIZE)

#if YAZ_HAVE_XML2
/** Makes an XML document of a query. No document is made, and *docp is
    set to NULL, for a query type that is not supported and for a query
    whose size is greater than YAZ_QUERY2XML_MAX_SIZE. The size of a query
    is YAZ_QUERY2XML_NODE_SIZE per operator, operand and attribute value,
    with the length of each string attribute value, term and result set
    name added.

    Terms, string attribute values and result set names may have octets that
    are not part of an XML character in UTF-8. An octet 0xHL of these is given
    as the two characters U+FDDH U+FDEL. This includes NUL in a general term.
*/
YAZ_EXPORT void yaz_query2xml(const Z_Query *q, xmlDocPtr *docp);
YAZ_EXPORT void yaz_rpnquery2xml(const Z_RPNQuery *rpn, xmlDocPtr *docp);

/** \brief makes query from XML tree
    \param xmlnodep root element, "query"
    \param query the query
    \param odr memory for query
    \param error_code 0 if OK; otherwise a diagnostic
    \param addinfo additional information for diagnostic

    Octets that are escaped by yaz_query2xml are turned back. NUL is only
    turned back in a general term.
*/
YAZ_EXPORT void yaz_xml2query(const xmlNode *xmlnodep, Z_Query **query,
                              ODR odr, int *error_code, const char **addinfo);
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

