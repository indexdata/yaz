## This file is part of the YAZ toolkit.
## Copyright (C) Index Data

check_PROGRAMS = test_client_connect test_client_record test_ccl test_charneg test_comstack test_cql2ccl \
 test_daemon test_daemon_no_groups test_daemon_no_passwd \
 test_errno test_statserv_startup test_embed_record test_eventl test_filepath test_file_glob \
 test_iconv test_icu test_json \
 test_libstemmer test_log test_log_thread \
 test_match_glob test_matchstr test_mutex \
 test_nmem test_odr test_odrstack test_oid test_options test_otherinfo \
 test_poll test_pquery test_query_charset \
 test_record_conv test_rpn2cql test_rpn2solr test_retrieval test_scan_limits \
 test_search_present \
 test_shared_ptr test_soap1 test_soap2 test_solr test_sortspec test_sru_limits \
 test_timing test_tpath test_url test_wrbuf \
 test_xmalloc test_xml_include test_xmlquery test_zgdu \
 test_gfs_log test_gfs_requests test_gfs_vhosts test_marc_read_iso2709 test_marc_read_sax \
 test_present_limits test_requestq test_sru_update test_zoom_facet test_zoom_record \
 test_zoom_record_cache test_zoom_release test_zoom_scan test_zoom_send \
 test_zoom_shared_cache

check_SCRIPTS = test_marc.sh test_marccol.sh test_jsonlines.sh test_cql2xcql.sh \
	test_cql2pqf.sh test_icu.sh

TESTS = $(check_PROGRAMS) $(check_SCRIPTS)

EXTRA_DIST = tstodr.asn test_odrcodec.c test_odrcodec.h cql2xcqlsample \
 cql2pqf-order.txt cql2pqfsample \
 $(check_SCRIPTS) \
 test_icu.0.input test_icu.0.output \
 test_icu.1.input test_icu.1.output \
 test_icu.2.input test_icu.2.output \
 test_icu.3.input test_icu.3.output \
 test_icu.4.input test_icu.4.output \
 test_record_conv.xsl test_redirect_cookies.py test_tls_cacert.py

YAZCOMP = ../src/yaz-asncomp
YAZCOMPLINE = $(YAZCOMP) -d z.tcl -i yaz -I../src $(YCFLAGS)

AM_CPPFLAGS=-I$(top_srcdir)/src $(XML2_CFLAGS) $(ICU_CFLAGS)

dist-hook:
	mkdir -p $(distdir)/cql
	cp $(srcdir)/cql/*.err $(srcdir)/cql/*.out $(distdir)/cql
	mkdir -p $(distdir)/cql2pqf
	cp $(srcdir)/cql2pqf/*.err $(srcdir)/cql2pqf/*.out $(distdir)/cql2pqf
	cp $(srcdir)/*.xml $(distdir)
	mkdir -p $(distdir)/marc-files
	cp $(srcdir)/marc-files/* $(distdir)/marc-files

# Rule for generating codecs for our small ASN.1 spec
test_odrcodec.c test_odrcodec.h: tstodr.asn $(YAZCOMP)
	cd $(srcdir); $(TCLSH) $(YAZCOMP) tstodr.asn

LDADD = ../src/libyaz.la
test_icu_LDADD = ../src/libyaz_icu.la ../src/libyaz.la $(ICU_LIBS)
test_libstemmer_LDADD = ../src/libyaz_icu.la ../src/libyaz.la $(ICU_LIBS)

BUILT_SOURCES = test_odrcodec.c test_odrcodec.h

CONFIG_CLEAN_FILES=*.log

test_cql2ccl_SOURCES = test_cql2ccl.c
test_xmalloc_SOURCES = test_xmalloc.c
test_iconv_SOURCES = test_iconv.c
test_nmem_SOURCES = test_nmem.c
test_matchstr_SOURCES = test_matchstr.c
test_wrbuf_SOURCES = test_wrbuf.c
test_odr_SOURCES = test_odrcodec.c test_odrcodec.h test_odr.c
test_odrstack_SOURCES = test_odrstack.c
test_ccl_SOURCES = test_ccl.c
test_charneg_SOURCES = test_charneg.c
test_log_SOURCES = test_log.c
test_mutex_SOURCES = test_mutex.c
test_soap1_SOURCES = test_soap1.c
test_soap2_SOURCES = test_soap2.c
test_solr_SOURCES = test_solr.c
test_sortspec_SOURCES = test_sortspec.c
test_log_thread_SOURCES = test_log_thread.c
test_xmlquery_SOURCES = test_xmlquery.c
test_options_SOURCES = test_options.c
test_poll_SOURCES = test_poll.c
test_pquery_SOURCES = test_pquery.c
test_comstack_SOURCES = test_comstack.c
test_filepath_SOURCES = test_filepath.c
test_oid_SOURCES = test_oid.c
test_record_conv_SOURCES = test_record_conv.c
test_retrieval_SOURCES = test_retrieval.c
test_tpath_SOURCES = test_tpath.c
test_timing_SOURCES = test_timing.c
test_url_SOURCES = test_url.c ../src/url.c
test_url_CPPFLAGS = $(AM_CPPFLAGS) -Dcs_create_host2=test_url_create_host2 \
 -Dyaz_poll=test_url_poll
test_query_charset_SOURCES = test_query_charset.c
test_icu_SOURCES = test_icu.c
test_match_glob_SOURCES = test_match_glob.c
test_rpn2cql_SOURCES = test_rpn2cql.c
test_rpn2solr_SOURCES = test_rpn2solr.c
test_json_SOURCES = test_json.c
test_xml_include_SOURCES = test_xml_include.c
test_file_glob_SOURCES = test_file_glob.c
test_shared_ptr_SOURCES = test_shared_ptr.c
test_libstemmer_SOURCES = test_libstemmer.c
test_embed_record_SOURCES = test_embed_record.c
test_eventl_SOURCES = test_eventl.c
test_eventl_LDADD = ../src/libyaz_server.la ../src/libyaz.la
test_present_limits_SOURCES = test_present_limits.c
test_present_limits_LDADD = ../src/libyaz_server.la ../src/libyaz.la
test_requestq_SOURCES = test_requestq.c ../src/requestq.c
test_sru_limits_SOURCES = test_sru_limits.c
test_sru_limits_LDADD = ../src/libyaz_server.la ../src/libyaz.la
test_scan_limits_SOURCES = test_scan_limits.c
test_scan_limits_LDADD = ../src/libyaz_server.la ../src/libyaz.la
test_search_present_SOURCES = test_search_present.c
test_search_present_LDADD = ../src/libyaz_server.la ../src/libyaz.la
test_zgdu_SOURCES = test_zgdu.c
test_marc_read_sax_SOURCES = test_marc_read_sax.c

test_daemon_SOURCES = test_daemon.c
test_daemon_no_groups_SOURCES = test_daemon.c
test_daemon_no_groups_CPPFLAGS = $(AM_CPPFLAGS) -DTEST_DAEMON_NO_GROUPS

test_errno_SOURCES = test_errno.c
test_statserv_startup_SOURCES = test_statserv_startup.c
test_statserv_startup_LDADD = ../src/libyaz_server.la ../src/libyaz.la \
	$(TCPD_LIBS)
test_daemon_no_passwd_SOURCES = test_daemon.c
test_daemon_no_passwd_CPPFLAGS = $(AM_CPPFLAGS) -DTEST_DAEMON_NO_PASSWD

test_zoom_facet_SOURCES = test_zoom_facet.c
test_zoom_release_SOURCES = test_zoom_release.c
test_zoom_record_SOURCES = test_zoom_record.c
test_zoom_record_cache_SOURCES = test_zoom_record_cache.c
test_zoom_send_SOURCES = test_zoom_send.c
test_zoom_shared_cache_SOURCES = test_zoom_shared_cache.c
test_zoom_scan_SOURCES = test_zoom_scan.c

test_sru_update_SOURCES = test_sru_update.c
test_sru_update_LDADD = ../src/libyaz_server.la ../src/libyaz.la

test_marc_read_iso2709_SOURCES = test_marc_read_iso2709.c

test_gfs_log_SOURCES = test_gfs_log.c
test_gfs_log_LDADD = ../src/libyaz_server.la ../src/libyaz.la

# Keep HTTP handling with the statserv.c embedded by the test. Shared
# libraries on macOS bind their internal calls to their own server state.
test_gfs_vhosts_SOURCES = test_gfs_vhosts.c ../src/seshigh.c
test_gfs_vhosts_LDADD = ../src/libyaz_server.la ../src/libyaz.la

test_gfs_requests_SOURCES = test_gfs_requests.c
test_gfs_requests_LDADD = ../src/libyaz_server.la ../src/libyaz.la

test_client_connect_SOURCES = test_client_connect.c ../client/admin.c \
 ../client/tabcomplete.c ../client/fhistory.c
test_client_connect_LDADD = ../src/libyaz.la $(READLINE_LIBS)

test_client_record_SOURCES = test_client_record.c ../client/admin.c \
 ../client/tabcomplete.c ../client/fhistory.c
test_client_record_LDADD = ../src/libyaz.la $(READLINE_LIBS)

test_otherinfo_SOURCES = test_otherinfo.c
