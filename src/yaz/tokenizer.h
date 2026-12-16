/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */

/** \file tokenizer.h
    \brief Header with public definitions about YAZ' tokenizer
*/

#ifndef YAZ_TOKENIZER
#define YAZ_TOKENIZER
#include <yaz/nmem.h>

YAZ_BEGIN_CDECL

#define YAZ_TOK_EOF 0
#define YAZ_TOK_ERROR (-1)
#define YAZ_TOK_STRING (-2)
#define YAZ_TOK_QSTRING (-3)

typedef struct yaz_tok_cfg *yaz_tok_cfg_t;
typedef struct yaz_tok_parse *yaz_tok_parse_t;

typedef int (*yaz_tok_get_byte_t)(void **vp);

YAZ_EXPORT
yaz_tok_cfg_t yaz_tok_cfg_create(void);

YAZ_EXPORT
void yaz_tok_cfg_destroy(yaz_tok_cfg_t t);

YAZ_EXPORT
void yaz_tok_cfg_single_tokens(yaz_tok_cfg_t t, const char *simple);

YAZ_EXPORT
yaz_tok_parse_t yaz_tok_parse_buf(yaz_tok_cfg_t t, const char *buf);

YAZ_EXPORT
yaz_tok_parse_t yaz_tok_parse_create(yaz_tok_cfg_t t, yaz_tok_get_byte_t h,
                                     void *vp);

YAZ_EXPORT
void yaz_tok_parse_destroy(yaz_tok_parse_t tp);

YAZ_EXPORT
int yaz_tok_move(yaz_tok_parse_t tp);

YAZ_EXPORT
const char *yaz_tok_parse_string(yaz_tok_parse_t tp);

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

