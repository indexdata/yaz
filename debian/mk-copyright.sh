#!/bin/sh
# Writes debian/copyright, a copy of LICENSE. Run from the top of the
# source tree, by debian/rules and by id-mk-deb-src.sh (git-tools)
# before it builds the source package.
set -e
cp LICENSE debian/copyright
