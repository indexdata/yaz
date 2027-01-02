/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */

/**
 * \file pquery.h
 * \brief Header for PQF parsing
 */

#ifndef PQUERY_H
#define PQUERY_H

#include <yaz/yconfig.h>
#include <yaz/proto.h>

YAZ_BEGIN_CDECL

typedef struct yaz_pqf_parser *YAZ_PQF_Parser;

/** Maximum simultaneous PQF parsing steps, including modifiers and leaves. */
#define YAZ_PQF_MAX_DEPTH 256
/** Maximum total PQF parsing steps in one query, including modifiers. */
#define YAZ_PQF_MAX_NODES 4096
/** Maximum number of attributes given to all terms of one query. Includes
    those that are overridden by a later attribute of the same type. */
#define YAZ_PQF_MAX_APPLIED 65536
/** Maximum octets of string values in the attributes of all terms.
    Attributes that are overridden are not included. */
#define YAZ_PQF_MAX_APPLIED_BYTES 1048576

/** Parse PQF with the same complexity limits as yaz_pqf_parse.
    Returns an ODR-owned query on success, or NULL on failure. */
YAZ_EXPORT Z_RPNQuery *p_query_rpn(ODR o, const char *qbuf);

YAZ_EXPORT YAZ_PQF_Parser yaz_pqf_create(void);
/** Parse PQF into an ODR-owned RPN query, or return NULL on failure.
    Nesting and total structural parsing steps are bounded by
    YAZ_PQF_MAX_DEPTH and YAZ_PQF_MAX_NODES. Boolean operators, operands,
    and each \@attr or \@term modifier count as steps. Every term carries
    each \@attr in whose scope it is: over the whole query, terms may be
    given at most YAZ_PQF_MAX_APPLIED attributes, including overridden
    ones. Those not overridden may hold at most YAZ_PQF_MAX_APPLIED_BYTES
    octets of string values. Exceeding any limit
    reports YAZ_PQF_ERROR_COMPLEXITY through yaz_pqf_error.
    Error state and complexity counters are reset for each parse.
    On failure, partial allocations remain in o until it is reset or freed.
*/
YAZ_EXPORT Z_RPNQuery *yaz_pqf_parse(YAZ_PQF_Parser p, ODR o,
                                     const char *qbuf);
/** Parse a PQF scan clause into an ODR-owned term with attributes, or
    return NULL on failure. On return *attributeSetId is the attribute set
    of the clause (Bib-1 unless given with \@attrset), or NULL if the
    clause names an unknown attribute set.
*/
YAZ_EXPORT Z_AttributesPlusTerm *yaz_pqf_scan(YAZ_PQF_Parser p, ODR o,
                                              Odr_oid **attributeSetId,
                                              const char *qbuf);

/** As yaz_pqf_scan, but parses only the leading \@attrset and \@attr
    part of the clause and returns its attribute list.
*/
YAZ_EXPORT Z_AttributeList *yaz_pqf_scan_attribute_list(YAZ_PQF_Parser p, ODR o,
                                              Odr_oid **attributeSetId,
                                              const char *qbuf);

YAZ_EXPORT
Z_FacetList *yaz_pqf_parse_facet_list(ODR odr, const char *args );

YAZ_EXPORT void yaz_pqf_destroy(YAZ_PQF_Parser p);

YAZ_EXPORT int yaz_pqf_error(YAZ_PQF_Parser p, const char **msg, size_t *off);

/** \brief create a term from a buffer
    \param o ODR memory pool and error state
    \param term_type term representation
    \param buf source buffer
    \param len length of source buffer
    \return term, or NULL with OLENOV set for an oversized general term
*/
YAZ_EXPORT
Z_Term *z_Term_create(ODR o, int term_type, const char *buf, size_t len);


/* no error */
#define YAZ_PQF_ERROR_NONE     0

/* extra token (end of query expected) */
#define YAZ_PQF_ERROR_EXTRA    1

/* missing token (at least one token expected) */
#define YAZ_PQF_ERROR_MISSING  2

/* bad attribute set (for @attr and @attrset) */
#define YAZ_PQF_ERROR_ATTSET   3

/* too many items (limit reached - too many attributes, etc) */
#define YAZ_PQF_ERROR_TOOMANY  4

/* bad format of attribute (missing =) */
#define YAZ_PQF_ERROR_BADATTR  5

/* internal failure */
#define YAZ_PQF_ERROR_INTERNAL 6

/* bad proximity args */
#define YAZ_PQF_ERROR_PROXIMITY 7

/* bad unsigned integer */
#define YAZ_PQF_ERROR_BAD_INTEGER 8

/* query nesting, parsing work or attributes given to terms exceed a limit */
#define YAZ_PQF_ERROR_COMPLEXITY 9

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

