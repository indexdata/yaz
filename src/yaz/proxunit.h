/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */

/** \file proxunit.h
    \brief Header for JSON functions
*/

#ifndef YAZ_PROXUNIT_H
#define YAZ_PROXUNIT_H

#include <yaz/yconfig.h>

YAZ_BEGIN_CDECL

/** \brief converts prox unit integer to string
    \param u unit
    \returns result name or NULL if not-found
*/
YAZ_EXPORT
const char *z_ProxUnit_to_str(int u);

/** \brief converts unit name string to unit integer
    \param str unit name
    \returns unit code (positive integer) or 0 if unknown name
*/
YAZ_EXPORT
int z_str_to_ProxUnit(const char *str);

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

