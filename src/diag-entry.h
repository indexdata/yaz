/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */

/**
 * \file diag-entry.h
 * \brief Diagnostic table lookup header
 */

struct yaz_diag_entry {
    int code;
    char *msg;
};

const char *yaz_diag_to_str(struct yaz_diag_entry *tab, int code);
/*
 * Local variables:
 * c-basic-offset: 4
 * c-file-style: "Stroustrup"
 * indent-tabs-mode: nil
 * End:
 * vim: shiftwidth=4 tabstop=8 expandtab
 */

