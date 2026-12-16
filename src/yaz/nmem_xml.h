/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */

/**
 * \file nmem_xml.h
 * \brief Header for Nibble Memory functions + Libxml2 specific stuff
 */
#ifndef NMEM_XML_H
#define NMEM_XML_H

#include <yaz/nmem.h>

#include <yaz/xmltypes.h>

YAZ_BEGIN_CDECL

#if YAZ_HAVE_XML2
/** \brief copies TEXT Libxml2 node data to NMEM */
YAZ_EXPORT char *nmem_text_node_cdata(const xmlNode *ptr, NMEM nmem);

/** \brief copies xmlBuffer data to NMEM
    \returns copy, or NULL if the buffer is too long for an int length
*/
YAZ_EXPORT char *nmem_from_xml_buffer(NMEM nmem, const xmlBufferPtr buf, int *len);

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

