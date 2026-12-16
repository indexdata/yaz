/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */

/**
 * \file yconfig.h
 * \brief Header with fundamental macros
 */

#ifndef YCONFIG_H
#define YCONFIG_H

#ifndef YAZ_EXPORT
# ifdef _WIN32
#  define YAZ_EXPORT __declspec(dllexport)
#  define YAZ_IMPORT __declspec(dllimport)
# else
#  define YAZ_EXPORT
#  define YAZ_IMPORT
# endif
#endif

#ifndef _WIN32
# ifndef O_BINARY
#  define O_BINARY 0
# endif
#endif

#ifdef __cplusplus
#define YAZ_BEGIN_CDECL extern "C" {
#define YAZ_END_CDECL }
#else
#define YAZ_BEGIN_CDECL
#define YAZ_END_CDECL
#endif

YAZ_BEGIN_CDECL
YAZ_EXPORT void yaz_init_globals(void);
YAZ_EXPORT void yaz_deinit_globals(void);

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

