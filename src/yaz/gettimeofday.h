/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */

/**
 * \file gettimeofday.h
 * \brief Header for gettimeofday wrapper
 */
#ifndef YAZ_GETTIMEOFDAY_H
#define YAZ_GETTIMEOFDAY_H

#include <yaz/yconfig.h>

YAZ_BEGIN_CDECL

struct timeval;

/** \brief gettimeofday
    \param tval timeval for resulting time

    Semantics like gettimeofday.
*/
YAZ_EXPORT
int yaz_gettimeofday(struct timeval *tval);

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

