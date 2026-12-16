/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
/**
 * \file query-charset.h
 * \brief Query to WRBUF (to strings)
 */

#ifndef YAZ_QUERY_CHARSET_H
#define YAZ_QUERY_CHARSET_H

#include <yaz/yconfig.h>
#include <yaz/proto.h>
#include <yaz/yaz-iconv.h>

YAZ_BEGIN_CDECL

YAZ_EXPORT void yaz_query_charset_convert_apt(Z_AttributesPlusTerm *apt,
                                              ODR o, yaz_iconv_t cd);

YAZ_EXPORT void yaz_query_charset_convert_rpnquery(Z_RPNQuery *q,
                                                   ODR o, yaz_iconv_t cd);

YAZ_EXPORT int yaz_query_charset_convert_rpnquery_check(Z_RPNQuery *q,
                                                        ODR o, yaz_iconv_t cd);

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

