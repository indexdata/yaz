/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */

/** \file xml_get.h
    \brief XML node getter/creation utilities
*/

#ifndef YAZ_XML_GET_H
#define YAZ_XML_GET_H

#include <yaz/yconfig.h>
#include <yaz/xmltypes.h>

YAZ_BEGIN_CDECL

#if YAZ_HAVE_XML2

YAZ_EXPORT const char *yaz_xml_get_prop(const xmlNode *n, const char *fmt, ...);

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

