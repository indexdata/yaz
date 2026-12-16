/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */

/**
 * \file cookie.h
 * \brief HTTP cookie handling
 */

#ifndef YAZ_COOKIE_H
#define YAZ_COOKIE_H

#include <yaz/zgdu.h>

YAZ_BEGIN_CDECL

typedef struct yaz_cookies_s *yaz_cookies_t;

YAZ_EXPORT yaz_cookies_t yaz_cookies_create(void);

YAZ_EXPORT void yaz_cookies_destroy(yaz_cookies_t yt);

YAZ_EXPORT void yaz_cookies_response(yaz_cookies_t yc, Z_HTTP_Response *res);

YAZ_EXPORT void yaz_cookies_request(yaz_cookies_t yc, ODR odr,
                                    Z_HTTP_Request *req);
YAZ_EXPORT void yaz_cookies_reset(yaz_cookies_t yc);

/** Return nonzero if no cookies are stored. */
YAZ_EXPORT int yaz_cookies_is_empty(yaz_cookies_t yc);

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

