/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */

/**
 * \file spipe.h
 * \brief socket-pipe header
 */
#ifndef YAZ_SPIPE_H
#define YAZ_SPIPE_H

#include <stddef.h>
#include <time.h>
#include <yaz/yconfig.h>
#include <yaz/wrbuf.h>

YAZ_BEGIN_CDECL

/** \brief YAZ socket pipe opaque pointer */
typedef struct yaz_spipe *yaz_spipe_t;

/** \brief create socket pipe
    \param port_to_use port that we temporarily bind to
    \param err_msg error message reference (0 if not to be set)
    \returns 0 on failure; != 0 on success
 */
YAZ_EXPORT yaz_spipe_t yaz_spipe_create(int port_to_use, WRBUF *err_msg);

/** \brief destroys socket pipe
    \param p socket pipe pointer
 */
YAZ_EXPORT void yaz_spipe_destroy(yaz_spipe_t p);

/** \brief returns reading socket
    \param p socket pipe pointer
 */
YAZ_EXPORT int yaz_spipe_get_read_fd(yaz_spipe_t p);

/** \brief returns writing socket
    \param p socket pipe pointer
 */
YAZ_EXPORT int yaz_spipe_get_write_fd(yaz_spipe_t p);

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

