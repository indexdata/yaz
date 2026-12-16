/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */

/**
 * \file
 * \brief backtrace handling
 */
#ifndef YAZ_BACKTRACE_H
#define YAZ_BACKTRACE_H

#include <stddef.h>
#include <yaz/yconfig.h>

YAZ_BEGIN_CDECL

/** \brief enables backtrace when SIGSEGV/SIGABRT/.. signal is received
    \param progname name of executable that we run
*/

YAZ_EXPORT void yaz_enable_panic_backtrace(const char *progname);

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

