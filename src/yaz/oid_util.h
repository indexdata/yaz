/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */

/**
 * \file oid_util.h
 * \brief Header for OID basic functions
 */
#ifndef OID_UTIL_H
#define OID_UTIL_H

#include <yaz/yconfig.h>

YAZ_BEGIN_CDECL

#define OID_SIZE 20
#define OID_STR_MAX 256

typedef short Odr_oid;   /* terminate by -1 */

typedef enum oid_proto
{
    PROTO_NOP=0,
    PROTO_Z3950,
    PROTO_HTTP
} oid_proto;


/** \brief copies OID
    \param t destination OID
    \param s source OID
*/
YAZ_EXPORT void oid_oidcpy(Odr_oid *t, const Odr_oid *s);

/** \brief appends to OID
    \param t destination OID
    \param s source OID
*/
YAZ_EXPORT void oid_oidcat(Odr_oid *t, const Odr_oid *s);


/** \brief compares OIDs
    \param o1 first OID
    \param o2 second OID
    \retval 0 equal
    \retval >0 o1 greater than o2
    \retval <0 o1 less than o2

    An OID may be NULL (absent). It is less than any other OID and equal to
    NULL only.
*/
YAZ_EXPORT int oid_oidcmp(const Odr_oid *o1, const Odr_oid *o2);


/** \brief returns length of OIDs
    \param o OID
    \returns length as number of Odr_oids; 0 if o is NULL
*/
YAZ_EXPORT int oid_oidlen(const Odr_oid *o);

/** \brief converts OID to string (dot notation)
    \param oid OID
    \param oidbuf resulting buffer which should be at least of size OID_STR_MAX
    \returns result (same as oidbuf); an empty string if oid is NULL
*/
YAZ_EXPORT char *oid_oid_to_dotstring(const Odr_oid *oid, char *oidbuf);


/** \brief converts dot string to OID
    \param name dot string OID, e.g. "1.2.840.10003.2.1"
    \param oid resulting OID buffer which should be at least of size OID_SIZE
    \retval 0 OK
    \retval -1 failure

    Fails if the OID, including the terminating -1, does not fit in
    OID_SIZE elements.
*/
YAZ_EXPORT int oid_dotstring_to_oid(const char *name, Odr_oid *oid);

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

