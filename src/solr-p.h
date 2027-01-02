/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
/**
 * \file solr-p.h
 * \brief Internal header for conversions to Solr
 */
#ifndef SOLR_P_H
#define SOLR_P_H

#include <yaz/yconfig.h>

YAZ_BEGIN_CDECL

/* returns 1 if s has a character that Solr may take for white space */
int yaz_solr_has_space(const char *s);

/* returns 1 if s is a plain Solr field name, without any Solr syntax */
int yaz_solr_is_field_name(const char *s);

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

