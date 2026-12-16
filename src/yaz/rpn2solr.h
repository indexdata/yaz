/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */

/** \file
    \brief Header for RPN to SOLR tranform
*/

#ifndef RPN2SOLR_H_INCLUDED
#define RPN2SOLR_H_INCLUDED
#include <yaz/z-core.h>
#include <yaz/solr.h>
#include <yaz/wrbuf.h>

YAZ_BEGIN_CDECL

/** \brief transforms RPN query to SOLR output stream (re-entrant)
    \param ct SOLR transform handle
    \param addinfo additional info on error
    \param pr print function
    \param client_data opaque data to be passed to print handler
    \param q RPN Query
    \retval 0 success
    \retval !=0 failure (error code)
 */
YAZ_EXPORT
int solr_transform_rpn2solr_stream_r(solr_transform_t ct,
                                     WRBUF addinfo,
                                     void (*pr)(const char *buf, void *client_data),
                                     void *client_data,
                                     Z_RPNQuery *q);

/** \brief transforms RPN query to SOLR output stream (NOT re-entrant)
    \param ct SOLR transform handle
    \param pr print function
    \param client_data opaque data to be passed to print handler
    \param q RPN Query
    \retval 0 success
    \retval !=0 failure (error code)
 */
YAZ_EXPORT
int solr_transform_rpn2solr_stream(solr_transform_t ct,
                                 void (*pr)(const char *buf, void *client_data),
                                 void *client_data,
                                 Z_RPNQuery *q);


/** \brief transforms RPN query to SOLR WRBUF
    \param ct SOLR transform handle
    \param w WRBUF handle for result
    \param q RPN Query
    \retval 0 success
    \retval !=0 failure (error code)
 */
YAZ_EXPORT
int solr_transform_rpn2solr_wrbuf(solr_transform_t ct,
                                WRBUF w,
                                Z_RPNQuery *q);

/** \brief find a pattern that has a subset of attributes
    \param ct SOLR transform handle
    \param category pattern category
    \param attributes RPN attributes
    \returns pattern value or NULL if not found
 */
YAZ_EXPORT
const char *solr_lookup_reverse(solr_transform_t ct,
                               const char *category,
                               Z_AttributeList *attributes);

YAZ_END_CDECL

#endif
/* SOLR_H_INCLUDED */
/*
 * Local variables:
 * c-basic-offset: 4
 * c-file-style: "Stroustrup"
 * indent-tabs-mode: nil
 * End:
 * vim: shiftwidth=4 tabstop=8 expandtab
 */

