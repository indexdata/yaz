/* This file is part of the YAZ toolkit.
 * Copyright (C) Index Data
 * See the file LICENSE for details.
 */
/** \file
    \brief Log XML / XSLT Errors via yaz_log
*/
#if HAVE_CONFIG_H
#include <config.h>
#endif

#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <time.h>
#include <yaz/log.h>
#include <yaz/snprintf.h>

#if YAZ_HAVE_XML2
#include <libxml/parser.h>
#include <libxml/tree.h>
#endif
#if YAZ_HAVE_XSLT
#include <libxslt/xsltutils.h>
#endif

static int xml_error_log_level = YLOG_WARN;

/* Libxml2 does not stop at the first error and the document may come from a
   remote client. So at most this many lines are logged in each period. One
   parser error makes up to 6 lines. */
#define XML_ERROR_MAX_LINES 30
#define XML_ERROR_PERIOD 10 /* seconds */

#if YAZ_HAVE_XML2
/* returns 1 if line may be logged; 0 if not. The last one that may be logged
   is marked */
static int xml_error_permit(int *last)
{
    static time_t period_start = 0;
    static int no_lines = 0;
    time_t now;
    int ret = 0;

    yaz_log_lock();
    now = time(0); /* with the lock, so that it is not older than the period */
    if (now < period_start || now - period_start >= XML_ERROR_PERIOD)
    {
        period_start = now;
        no_lines = 0;
    }
    if (no_lines < XML_ERROR_MAX_LINES)
    {
        no_lines++;
        ret = 1;
    }
    *last = no_lines == XML_ERROR_MAX_LINES;
    yaz_log_unlock();
    return ret;
}

static void xml_error_handler(void *ctx, const char *fmt, ...)
{
    char buf[1024];
    const char *prefix = (const char *) ctx;
    int last;

    if (!xml_error_permit(&last))
        return;

    va_list ap;
    va_start(ap, fmt);

    yaz_vsnprintf(buf, sizeof(buf), fmt, ap);
    size_t l = strlen(buf);
    if (l > 0 && buf[l-1] == '\n')
        buf[l-1] = '\0';
    /* the message may quote the document, which must not start a new line
       in the log */
    for (char *cp = buf; *cp; cp++)
        if ((unsigned char) *cp < ' ' || *cp == 127)
            *cp = ' ';
    yaz_log(xml_error_log_level, "%s: %s", prefix, buf);
    if (last)
        yaz_log(xml_error_log_level, "%s: too many errors. Logging is resumed "
                "in %d seconds at most", prefix, XML_ERROR_PERIOD);

    va_end (ap);
}
#endif

void yaz_log_xml_errors(const char *prefix, int log_level)
{
    xml_error_log_level = log_level;

#if YAZ_HAVE_XML2
    xmlSetGenericErrorFunc((void *) (prefix ? prefix : "XML"),
                           xml_error_handler);
#if YAZ_HAVE_XSLT
    xsltSetGenericErrorFunc((void *) (prefix ? prefix : "XSLT"),
                            xml_error_handler);
#endif
#endif
}

/*
 * Local variables:
 * c-basic-offset: 4
 * c-file-style: "Stroustrup"
 * indent-tabs-mode: nil
 * End:
 * vim: shiftwidth=4 tabstop=8 expandtab
 */

