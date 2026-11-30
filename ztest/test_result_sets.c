/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
#if HAVE_CONFIG_H
#include <config.h>
#endif
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
/* Match ztest.c's include order: MSVC math.h defines complex, which also
   occurs as a member name in the YAZ protocol structures. */
#include <math.h>
#include <yaz/test.h>
#include <yaz/pquery.h>
#include <yaz/snprintf.h>

/* The result sets of a session are private to ztest.c. */
#define main ztest_main
#include "ztest.c"
#undef main

static int search(struct session_handle *sh, const char *setname,
                  const char *db)
{
    ODR odr = odr_createmem(ODR_ENCODE);
    bend_search_rr rr;
    Z_Query query;
    char *basenames[1];
    int errcode;

    memset(&rr, 0, sizeof(rr));
    query.which = Z_Query_type_1;
    query.u.type_1 = p_query_rpn(odr, "computer");
    basenames[0] = (char *) db;
    rr.setname = (char *) setname;
    rr.replace_set = 1;
    rr.num_bases = 1;
    rr.basenames = basenames;
    rr.query = &query;
    rr.stream = odr;
    ztest_search(sh, &rr);
    errcode = rr.errcode;
    odr_destroy(odr);
    return errcode;
}

static int present(struct session_handle *sh, const char *setname)
{
    ODR odr = odr_createmem(ODR_ENCODE);
    bend_present_rr rr;
    int errcode;

    memset(&rr, 0, sizeof(rr));
    rr.setname = (char *) setname;
    rr.stream = odr;
    ztest_present(sh, &rr);
    errcode = rr.errcode;
    odr_destroy(odr);
    return errcode;
}

static int no_sets(struct session_handle *sh)
{
    struct result_set *set = sh->result_sets;
    int no = 0;
    for (; set; set = set->next)
        no++;
    return no;
}

static void tst_delete(void)
{
    struct session_handle sh;
    bend_delete_rr rr;
    char *setnames[2];
    int statuses[2];

    sh.result_sets = 0;
    YAZ_CHECK_EQ(search(&sh, "1", "Default"), 0);
    YAZ_CHECK_EQ(search(&sh, "2", "Default"), 0);
    YAZ_CHECK_EQ(search(&sh, "3", "Default"), 0);
    YAZ_CHECK_EQ(search(&sh, "2", "Default"), 0);
    YAZ_CHECK_EQ(no_sets(&sh), 3);

    memset(&rr, 0, sizeof(rr));
    setnames[0] = "2";
    setnames[1] = "unknown";
    statuses[0] = statuses[1] = 0;
    rr.function = Z_DeleteResultSetRequest_list;
    rr.num_setnames = 2;
    rr.setnames = setnames;
    rr.statuses = statuses;
    ztest_delete(&sh, &rr);
    YAZ_CHECK_EQ(statuses[0], Z_DeleteStatus_success);
    YAZ_CHECK_EQ(statuses[1], Z_DeleteStatus_resultSetDidNotExist);
    YAZ_CHECK_EQ(rr.delete_status, Z_DeleteStatus_resultSetDidNotExist);
    YAZ_CHECK_EQ(no_sets(&sh), 2);
    YAZ_CHECK_EQ(present(&sh, "1"), 0);
    YAZ_CHECK_EQ(present(&sh, "2"),
                 YAZ_BIB1_SPECIFIED_RESULT_SET_DOES_NOT_EXIST);
    YAZ_CHECK_EQ(present(&sh, "3"), 0);

    rr.num_setnames = 1;
    setnames[0] = "3";
    ztest_delete(&sh, &rr);
    YAZ_CHECK_EQ(statuses[0], Z_DeleteStatus_success);
    YAZ_CHECK_EQ(rr.delete_status, Z_DeleteStatus_success);
    YAZ_CHECK_EQ(no_sets(&sh), 1);

    YAZ_CHECK_EQ(search(&sh, "4", "Default"), 0);
    memset(&rr, 0, sizeof(rr));
    rr.function = Z_DeleteResultSetRequest_all;
    ztest_delete(&sh, &rr);
    YAZ_CHECK_EQ(rr.delete_status, Z_DeleteStatus_success);
    YAZ_CHECK_EQ(no_sets(&sh), 0);
    YAZ_CHECK_EQ(present(&sh, "1"),
                 YAZ_BIB1_SPECIFIED_RESULT_SET_DOES_NOT_EXIST);
    remove_sets(&sh);
}

static void tst_limits(void)
{
    struct session_handle sh;
    char name[MAX_DBNAME_LEN + 2];
    int i;

    sh.result_sets = 0;
    /* the oldest sets make room for new ones */
    for (i = 0; i < MAX_RESULT_SETS + 10; i++)
    {
        yaz_snprintf(name, sizeof(name), "%d", i);
        YAZ_CHECK_EQ(search(&sh, name, "Default"), 0);
    }
    YAZ_CHECK_EQ(no_sets(&sh), MAX_RESULT_SETS);
    YAZ_CHECK_EQ(present(&sh, "9"),
                 YAZ_BIB1_SPECIFIED_RESULT_SET_DOES_NOT_EXIST);
    YAZ_CHECK_EQ(present(&sh, "10"), 0);
    yaz_snprintf(name, sizeof(name), "%d", MAX_RESULT_SETS + 9);
    YAZ_CHECK_EQ(present(&sh, name), 0);
    /* replacing an existing set removes none */
    YAZ_CHECK_EQ(search(&sh, "10", "Default"), 0);
    YAZ_CHECK_EQ(no_sets(&sh), MAX_RESULT_SETS);
    YAZ_CHECK_EQ(present(&sh, "11"), 0);
    remove_sets(&sh);

    memset(name, 'a', sizeof(name));
    name[MAX_SETNAME_LEN] = '\0';
    YAZ_CHECK_EQ(search(&sh, name, "Default"), 0);
    name[MAX_SETNAME_LEN] = 'a';
    name[MAX_SETNAME_LEN + 1] = '\0';
    YAZ_CHECK_EQ(search(&sh, name, "Default"),
                 YAZ_BIB1_ILLEGAL_RESULT_SET_NAME);
    YAZ_CHECK_EQ(no_sets(&sh), 1);

    memset(name, 'b', sizeof(name));
    name[0] = 'd';
    name[MAX_DBNAME_LEN] = '\0';
    YAZ_CHECK_EQ(search(&sh, "1", name), 0);
    name[MAX_DBNAME_LEN] = 'b';
    name[MAX_DBNAME_LEN + 1] = '\0';
    YAZ_CHECK_EQ(search(&sh, "2", name), YAZ_BIB1_DATABASE_UNAVAILABLE);
    YAZ_CHECK_EQ(no_sets(&sh), 2);
    remove_sets(&sh);
}

int main(int argc, char **argv)
{
    YAZ_CHECK_INIT(argc, argv);
    YAZ_CHECK_LOG();
    tst_delete();
    tst_limits();
    YAZ_CHECK_TERM;
}
/*
 * Local variables:
 * c-basic-offset: 4
 * c-file-style: "Stroustrup"
 * indent-tabs-mode: nil
 * End:
 * vim: shiftwidth=4 tabstop=8 expandtab
 */
