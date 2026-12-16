/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */

/**
 * \file ccl_xml.h
 * \brief Header for CCL + XML stuff
 */
#ifndef YAZ_CCL_XML_H
#define YAZ_CCL_XML_H

#include <yaz/ccl.h>
#include <yaz/xmltypes.h>

YAZ_BEGIN_CDECL

#if YAZ_HAVE_XML2
/** \brief configures CCL bibset using XML configuration
    \param bibset CCL bibliographic profile
    \param ptr xml node pointer pointing to "cclmap" element
    \param addinfo has error message if configuration could not be parsed
    \retval 0 OK
    \retval -1 errors. Inspect addinfo for error message

    Configuration example:
\verbatim
<cclmap defaultattrset="bib-1">
   <qual name="term">
       <attr type="u" value="1016"/>
       <attr type="s" value="pw"/>
   </qual>
   <qual name="title">
       <attr type="u" value="4"/>
   </qual>
   <qual name="distributor">
       <attr attrset="gils" type="u" value="2000"/>
   </qual>
  <directive name="and" value="+"/>
</cclmap>
\endverbatim
*/
YAZ_EXPORT
int ccl_xml_config(CCL_bibset bibset, const xmlNode *ptr,
                   const char **addinfo);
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

