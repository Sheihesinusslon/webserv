#!/bin/sh
# location /kapouet in config/default.conf serves /tmp/www: the subject's own
# example of alias semantics, /kapouet/pouic/toto/pouet -> /tmp/www/pouic/toto/pouet.
# /tmp/www is outside the repo, so run this once on the machine that runs the
# server:  sh www/setup_kapouet.sh
set -e
mkdir -p /tmp/www/pouic/toto
printf 'pouet: /tmp/www/pouic/toto/pouet, served at /kapouet/pouic/toto/pouet\n' \
	> /tmp/www/pouic/toto/pouet
echo "created /tmp/www/pouic/toto/pouet"
