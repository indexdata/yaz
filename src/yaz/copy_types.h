/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
/**
 * \file copy_types.h
 * \brief Copies various Z39.50 types
 */

#ifndef YAZ_COPY_TYPES_H
#define YAZ_COPY_TYPES_H

#include <yaz/yconfig.h>
#include <yaz/proto.h>

YAZ_BEGIN_CDECL

YAZ_EXPORT
Z_RPNQuery *yaz_copy_z_RPNQuery(Z_RPNQuery *q, ODR out);

YAZ_EXPORT
Z_Query *yaz_copy_Z_Query(Z_Query *q, ODR out);

YAZ_EXPORT
Z_RPNQuery *yaz_clone_z_RPNQuery(Z_RPNQuery *q, NMEM out);

YAZ_EXPORT
int yaz_compare_z_RPNQuery(Z_RPNQuery *a, Z_RPNQuery *b);

YAZ_EXPORT
Z_Query *yaz_clone_z_Query(Z_Query *q, NMEM out);

YAZ_EXPORT
int yaz_compare_z_Query(Z_Query *a, Z_Query *b);

YAZ_EXPORT
Z_NamePlusRecord *yaz_clone_z_NamePlusRecord(Z_NamePlusRecord *s, NMEM out);
YAZ_EXPORT
int yaz_compare_z_NamePlusRecord(Z_NamePlusRecord *a, Z_NamePlusRecord *b);

YAZ_EXPORT
Z_RecordComposition *yaz_clone_z_RecordComposition(Z_RecordComposition *s,
                                                   NMEM out);
YAZ_EXPORT
int yaz_compare_z_RecordComposition(Z_RecordComposition *a,
                                    Z_RecordComposition *b);

YAZ_EXPORT
Z_OtherInformation *yaz_clone_z_OtherInformation(Z_OtherInformation *s,
                                                 NMEM out);

YAZ_EXPORT
int yaz_compare_z_OtherInformation(Z_OtherInformation *a,
                                   Z_OtherInformation *b);

YAZ_EXPORT
Z_SortKeySpecList *yaz_clone_z_SortKeySpecList(Z_SortKeySpecList *s,
                                               NMEM out);

YAZ_EXPORT
int yaz_compare_z_SortKeySpecList(Z_SortKeySpecList *a,
                                  Z_SortKeySpecList *b);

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

