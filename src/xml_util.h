/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
/**
 * \file xml_util.h
 * \brief Private XML utilities (not installed)
 */
#ifndef YAZ_XML_UTIL_H
#define YAZ_XML_UTIL_H

#include <stddef.h>

#if YAZ_HAVE_XML2
#include <libxml/parser.h>

/* Returns NULL on parse failure or when len exceeds INT_MAX. */
xmlDocPtr yaz_xml_parse_memory(const char *buf, size_t len);

/* Whether the root can be serialized without its DTD as well-formed,
   namespace-well-formed XML. Does not expand entity references. */
int yaz_xml_is_standalone(xmlNodePtr root);

/* As yaz_xml_parse_memory, but also returns NULL for a document with a
   document type declaration; none of it is parsed. For protocol messages
   from a peer: a DTD has no place in them and its entities make the cost
   of parsing out of proportion to the size of the message. */
xmlDocPtr yaz_xml_parse_memory_no_dtd(const char *buf, size_t len);
#endif

#endif

/*
 * Local variables:
 * c-basic-offset: 4
 * c-file-style: "Stroustrup"
 * indent-tabs-mode: nil
 * End:
 * vim: shiftwidth=4 tabstop=8 expandtab
 */
