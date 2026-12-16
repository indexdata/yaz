/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */

/**
 * \file snprintf.h
 * \brief Header for config file reading utilities
 */

#ifndef YAZ_SNPRINTF_H
#define YAZ_SNPRINTF_H

#include <stdio.h>
#include <stdarg.h>
#include <yaz/yconfig.h>

YAZ_BEGIN_CDECL

YAZ_EXPORT void yaz_snprintf(char *buf, size_t size, const char *fmt, ...);
YAZ_EXPORT void yaz_vsnprintf(char *buf, size_t size, const char *fmt,
                              va_list ap);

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

