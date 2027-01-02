/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */

/**
 * \file marc_sax.h
 * \brief Parsing MARCXML collection using Libxml2's SAX parser.
 */

#ifndef MARC_SAX_H
#define MARC_SAX_H

#include <yaz/yconfig.h>
#include <yaz/marcdisp.h>

#if YAZ_HAVE_XML2
#include <libxml/parser.h>
#endif

YAZ_BEGIN_CDECL

typedef struct yaz_marc_sax_t_ *yaz_marc_sax_t;

#if YAZ_HAVE_XML2

/** \brief construct marc SAX parser
    \param mt marc handle
    \param cb function called for each accepted record
    \param cb_data data to be passed to each cb call

    A record must have a 24-byte leader before its fields. Records with
    missing or incorrectly sized leaders, or fields before the leader,
    are skipped without calling cb. Parsing continues with the next record.
    A record ends at the first record end tag; cb is called at most once
    per record start tag. Content between that end tag and the next record
    start tag, such as the remainder of an enclosing record element, is
    ignored, and so is content before the first record start tag. If a
    document ends inside a record, the next document does not continue it.
    XML fragments have no document start, so use a new handler for each.
    Attribute defaults declared in a DTD are not used.
    This handler does not perform full MARCXML schema validation.
  */
YAZ_EXPORT yaz_marc_sax_t yaz_marc_sax_new(yaz_marc_t mt,
    void (*cb)(yaz_marc_t mt, void *), void *cb_data);

/** \brief return Libxml SAX handler pointer
    \returns pointer
  */
YAZ_EXPORT xmlSAXHandlerPtr yaz_marc_sax_get_handler(yaz_marc_sax_t ctx);

/** \brief destroys marc SAX parser
    \param ctx
  */
YAZ_EXPORT void yaz_marc_sax_destroy(yaz_marc_sax_t ctx);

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

