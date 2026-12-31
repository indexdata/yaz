#!/bin/sh
# Tests reading of ISO2709 and checks that we get identical MARCXML
#
# Reads marc?.marc files , Generates marc*.xml files
# If Libxml2 is present, also turbomarc*xml.
# as well as reverse transformation from *marc*.xml files are parsed again..
#
srcdir=${srcdir:-.}
ecode=0

../util/yaz-marcdump -i marcxml >/dev/null 2>&1
if test $? = "3"; then
    noxml=1
fi

../util/yaz-marcdump -o xml,marcxml >/dev/null 2>&1
if test $? = "4"; then
    noxmlwrite=1
fi

test -d marc-files || mkdir marc-files

binmarc_convert() {
    OUTPUT_FORMAT="$1"
    REVERT_FORMAT="$2"
    PREFIX="$3"
    SUFFIX="$4"
    for f in ${srcdir}/marc-files/marc[0-9].marc ${srcdir}/marc-files/marc[1-9][0-9].marc; do
        fb=`basename ${f} .marc`
        CHR=`cat ${srcdir}/marc-files/${fb}.chr`
        NEW=marc-files/${PREFIX}${fb}.new.${SUFFIX}
        OLD=${srcdir}/marc-files/${PREFIX}${fb}.${SUFFIX}
        DIFF=marc-files/`basename ${f}`.diff
        ../util/yaz-marcdump -f $CHR -t utf-8 -i marc -o ${OUTPUT_FORMAT} $f > $NEW
        if test $? != "0"; then
       	    echo "$f: yaz-marcdump returned error"
    	    ecode=1
        elif test -f $OLD; then
            if diff $OLD $NEW >$DIFF; then
    		rm $DIFF
    		rm $NEW
    	    else
    		echo "$f: $NEW and $OLD differ"
    		ecode=1
    	    fi
        else
    	    echo "$f: Making test result $OLD for the first time"
	    if test "$SUFFIX" = "xml"; then
    		if test -x /usr/bin/xmllint; then
    		    if xmllint --noout $NEW >out 2>stderr; then
    			echo "$f: $NEW is well-formed"
    			mv $NEW $OLD
    		    else
     			echo "$f: $NEW not well-formed"
    			ecode=1
    		    fi
    		else
    		    echo "xmllint not found. install libxml2-utils"
    		    ecode=1
    		fi
	    elif test "$SUFFIX" = "json"; then
		if ../util/yaz-json-parse < $NEW >out 2>stderr; then
		    echo "$f: $NEW is JSON OK"
    		    mv $NEW $OLD
		else
     		    echo "$f: $NEW is NOT JSON OK"
		    ecode=1
		fi
	    else
		echo "Bad suffix $SUFFIX"
		ecode = 1
	    fi
        fi

        if test -z "$noxml"; then
	    ORIGINAL=${f}
    	    f=$OLD
	    # compare with original (binary) marc record.
    	    OLD=${f}.marc
            NEW=marc-files/`basename ${f}`.new.marc
            DIFF=marc-files/`basename ${f}`.diff
   	    # echo "../util/yaz-marcdump -f utf-8 -t utf-8 -i ${REVERT_FORMAT} -o marc $f > $NEW"
    	    ../util/yaz-marcdump -f utf-8 -t utf-8 -i ${REVERT_FORMAT} -o marc $f > $NEW
    	    if test $? != "0"; then
    		echo "Failed decode of $f"
    		ecode=1
    	    elif test -f $OLD; then
		if diff $OLD $NEW >$DIFF; then
    		    rm $DIFF
    		    rm $NEW
    		else
    		    echo "$f: $NEW and $OLD Differ"
    		    ecode=1
    		fi
    	    else
    		echo "$f: Making test result $OLD for the first time"
    		mv $NEW $OLD
    	    fi
	    # check with original
    	    REVERT=`basename ${f}`.marc.revert
    	    #../util/yaz-marcdump -f utf-8 -t $CHR  -i ${REVERT_FORMAT} -o marc $f > $REVERT
	    #hexdump -cx $REVERT   > $REVERT.hex
	    #hexdump -cx $ORIGINAL > $ORIGINAL.hex
	    #diff $REVERT.hex $ORIGINAL.hex > $REVERT.diff
        fi
    done
    return $ecode
}

for f in ${srcdir}/marc-files/marc[0-9].marc; do
    ../util/yaz-marcdump $f > /dev/null
    if test $? != "0"; then
	echo "$f: yaz-marcdump returned error"
	ecode=1
    fi
done

binmarc_convert "marcxml"  "marcxml" "" xml
echo "binmarc -> marcxml: $?"

if test -z "$noxmlwrite"; then
    binmarc_convert "xml,marcxml" "marcxml" "xml2" xml
    echo "binmarc -> marcxml(libxml2): $?"
fi

binmarc_convert "turbomarc"  "turbomarc" "t" xml
echo "binmarc -> turbomarc: $?"

if test -z "$noxmlwrite"; then
    binmarc_convert "xml,turbomarc"  "turbomarc" "xml2t" xml
    echo "binmarc -> turbomarc(libxml2): $?"
fi

binmarc_convert "json"  "json" "" json
echo "binmarc -> json: $?"

# A record that cannot be decoded (field length beyond record) must be
# reported and left out of the C file made by option -c. The C file
# for a good record must hold every byte of that record.
GOOD=marc-files/cfile-good.marc
BAD=marc-files/cfile-bad.marc
printf '00050nam a2200037 a 4500245001200000\03600\037aA title\036\035' > $GOOD
printf '00050nam a2200037 a 4500245999900000\03600\037aA title\036\035' > $BAD
cat $GOOD >> $BAD
../util/yaz-marcdump -c $GOOD.c $GOOD >/dev/null
if test $? != "0"; then
    echo "$GOOD: yaz-marcdump returned error"
    ecode=1
fi
diff - $GOOD.c <<'EOF'
char *marc_records[] = {

  "00050nam a220003"
  "7 a 450024500120"
  "0000" "\x1E" "00" "\x1F" "aA title"
  "" "\x1E" "" "\x1D" ""
};
EOF
if test $? != "0"; then
    echo "$GOOD: $GOOD.c does not hold the complete record"
    ecode=1
fi
../util/yaz-marcdump -c $BAD.c $BAD >/dev/null 2>&1
if test $? != "5"; then
    echo "$BAD: yaz-marcdump did not report bad record"
    ecode=1
elif cmp $GOOD.c $BAD.c >/dev/null; then
    rm $GOOD $GOOD.c $BAD $BAD.c
else
    echo "$BAD: $BAD.c and $GOOD.c differ"
    ecode=1
fi

exit $ecode

# Local Variables:
# mode:shell-script
# sh-indentation: 2
# sh-basic-offset: 4
# End:
