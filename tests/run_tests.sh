#!/bin/bash

cd "$(dirname "$0")/.." || exit 1

BIN=./webserv
CHECK="$BIN -t"
PASSED=0
FAILED=0

ok()
{
	echo "OK   $1"
	PASSED=$((PASSED + 1))
}

ko()
{
	echo "KO   $1"
	FAILED=$((FAILED + 1))
}

run_test()
{
	NAME=$1
	EXPECTED=$2
	shift 2
	"$@" >/dev/null 2>&1
	STATUS=$?
	if [ $STATUS -eq $EXPECTED ]; then
		ok "$NAME"
	else
		ko "$NAME (expected exit $EXPECTED, got $STATUS)"
	fi
}

expect_output()
{
	NAME=$1
	NEEDLE=$2
	shift 2
	if "$@" 2>&1 | grep -qF "$NEEDLE"; then
		ok "$NAME"
	else
		ko "$NAME (missing: $NEEDLE)"
	fi
}

if [ ! -x $BIN ]; then
	echo "KO   $BIN not found, run make first"
	exit 1
fi

echo "-- arguments"
run_test "no argument"           0 $CHECK
run_test "one argument"          0 $CHECK config/default.conf
run_test "too many arguments"    1 $BIN a b
run_test "unknown flag"          1 $BIN -x
run_test "-t twice"              1 $BIN -t -t
run_test "missing config file"   1 $CHECK config/does_not_exist.conf
run_test "config path is a dir"  1 $CHECK config

echo "-- -t validates, -T validates and dumps"
expect_output "-t reports success on stderr"   "test is successful"  $BIN -t config/default.conf
if [ -z "$($BIN -t config/default.conf 2>/dev/null)" ]; then ok "-t prints nothing on stdout"; else ko "-t prints nothing on stdout"; fi
expect_output "-T dumps the config"            "server[0] listen"    $BIN -T config/default.conf
expect_output "-T also reports success"        "test is successful"  $BIN -T config/default.conf
run_test      "-t and -T together rejected"    1 $BIN -t -T
run_test      "-T on an invalid config exits 1" 1 $BIN -T tests/configs/invalid/bad_port.conf

echo "-- valid configs are accepted"
for CONF in tests/configs/valid/*.conf; do
	run_test "valid   $(basename "$CONF")" 0 $CHECK "$CONF"
done

echo "-- invalid configs are rejected"
for CONF in tests/configs/invalid/*.conf; do
	run_test "invalid $(basename "$CONF")" 1 $CHECK "$CONF"
done

echo "-- listen hosts are resolved at load"
expect_output "unresolvable host"        "host not found in listen 'my_host.local:8500'" \
	$CHECK tests/configs/invalid/listen_unresolvable.conf
expect_output "localhost is 127.0.0.1"   "two server blocks without 'server_name' on listener 127.0.0.1:8310" \
	$CHECK tests/configs/invalid/listen_alias_collision.conf

echo "-- error messages point at the right line"
expect_output "unknown directive line"   "line 3:"                  $CHECK tests/configs/invalid/unknown_server_directive.conf
expect_output "missing semicolon line"   "line 2:"                  $CHECK tests/configs/invalid/missing_semicolon.conf
expect_output "missing semicolon cause" "'listen' expects 1"       $CHECK tests/configs/invalid/missing_semicolon.conf
expect_output "names the bad directive"  "autoindeks"               $CHECK tests/configs/invalid/unknown_server_directive.conf
expect_output "names the bad method"     "PATCH"                    $CHECK tests/configs/invalid/bad_method.conf
expect_output "reports missing listen"   "no 'listen'"              $CHECK tests/configs/invalid/no_listen.conf
expect_output "reports duplicate loc"    "duplicate location '/a'"  $CHECK tests/configs/invalid/duplicate_location.conf
expect_output "relative interpreter"     "cgi interpreter must be an absolute path, got 'python3'" \
	$CHECK tests/configs/invalid/cgi_relative_interpreter.conf
expect_output "return only redirects"    "invalid redirect code '200'" \
	$CHECK tests/configs/invalid/return_not_redirect.conf

echo "-- server blocks must stay reachable"
expect_output "duplicate server_name"    "duplicate server_name 'shop.test' on listener 0.0.0.0:8300" \
	$CHECK tests/configs/invalid/duplicate_server_name.conf
expect_output "two nameless defaults"    "two server blocks without 'server_name' on listener 0.0.0.0:8301" \
	$CHECK tests/configs/invalid/two_default_servers.conf

echo "-- listen values must be a real host"
expect_output "junk host rejected"       "invalid listen value" \
	$CHECK tests/configs/invalid/bad_listen_host.conf
expect_output "junk host with port too"  "invalid listen value" \
	$CHECK tests/configs/invalid/bad_listen_host_port.conf

echo "-- paths on disk: a bad path is a warning, not an error"
for CONF in tests/configs/warn/*.conf; do
	run_test      "warn    $(basename "$CONF") loads"   0         $CHECK "$CONF"
	expect_output "warn    $(basename "$CONF") warns"   "warning:" $CHECK "$CONF"
done
if $CHECK tests/configs/valid/paths_exist.conf 2>&1 | grep -q "warning:"; then
	ko "existing paths: no warning"
else
	ok "existing paths: no warning"
fi
expect_output "missing root"             "server 0.0.0.0:8601: root 'tests/configs/no_such_dir' not found" \
	$CHECK tests/configs/warn/root_missing.conf
expect_output "root is a file"           "root 'tests/configs/valid/minimal.conf' is not a directory" \
	$CHECK tests/configs/warn/root_not_dir.conf
expect_output "missing location root"    "location /kapouet: root 'tests/configs/no_such_dir' not found" \
	$CHECK tests/configs/warn/location_root_missing.conf
expect_output "missing error page"       "error_page 404 'tests/configs/no_such_page.html' not found" \
	$CHECK tests/configs/warn/error_page_missing.conf
expect_output "error page is a dir"      "error_page 500 'tests/configs' is not a regular file" \
	$CHECK tests/configs/warn/error_page_dir.conf
expect_output "missing upload_store"     "location /uploads: upload_store 'tests/configs/no_such_dir' not found" \
	$CHECK tests/configs/warn/upload_store_missing.conf
expect_output "missing interpreter"      "cgi_ext .py '/no/such/python3' not found" \
	$CHECK tests/configs/warn/cgi_missing.conf
expect_output "interpreter not runnable" "cgi_ext .py '/etc/hosts' is not executable" \
	$CHECK tests/configs/warn/cgi_not_executable.conf
if [ -z "$($CHECK tests/configs/warn/root_missing.conf 2>/dev/null)" ]; then
	ok "warnings go to stderr"
else
	ko "warnings go to stderr"
fi

echo "-- server: bind, answer HTTP, stop on SIGINT"
SOCK_OUT="$(mktemp /tmp/webserv_sock.XXXXXX)"
$BIN tests/configs/valid/bind.conf > "$SOCK_OUT" 2>&1 &
SOCK_PID=$!
( sleep 10; kill -9 $SOCK_PID 2>/dev/null ) 2>/dev/null &
WATCHDOG=$!
sleep 0.3
if ss -ltn 2>/dev/null | grep -q ":8700 "; then ok "port 8700 is listening"; else ko "port 8700 is listening"; fi
if ss -ltn 2>/dev/null | grep -q "127.0.0.1:8701 "; then ok "port 8701 is loopback only"; else ko "port 8701 is loopback only"; fi
REPLY=$(timeout 3 bash -c 'exec 3<>/dev/tcp/127.0.0.1/8700; printf "GET / HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n" >&3; cat <&3' 2>/dev/null)
case "$REPLY" in
	"HTTP/1.1 200 OK"*) ok "answers HTTP on 8700" ;;
	*) ko "answers HTTP on 8700" ;;
esac
REPLY=$(timeout 3 bash -c 'exec 3<>/dev/tcp/127.0.0.1/8701; printf "GET / HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n" >&3; cat <&3' 2>/dev/null)
case "$REPLY" in
	"HTTP/1.1 200 OK"*) ok "answers HTTP on 8701" ;;
	*) ko "answers HTTP on 8701" ;;
esac
# num_connects: new connections each transfer opened. "1 0" = the second reused the first.
# (Not curl -v's "Re-using existing connection" line: its wording changes between versions.)
CONNECTS=$(curl -s -o /dev/null -o /dev/null --max-time 3 -w '%{num_connects} ' http://127.0.0.1:8700/ http://127.0.0.1:8700/ 2>/dev/null)
if [ "$CONNECTS" = "1 0 " ]; then ok "keep-alive: curl reuses the connection"; else ko "keep-alive: curl reuses the connection (num_connects: $CONNECTS)"; fi
REPLY=$(timeout 3 bash -c 'exec 3<>/dev/tcp/127.0.0.1/8700; printf "GET / HTTP/1.1\r\n\r\n" >&3; cat <&3' 2>/dev/null)
case "$REPLY" in
	"HTTP/1.1 400 Bad Request"*) ok "HTTP/1.1 without Host: 400, then closed" ;;
	*) ko "HTTP/1.1 without Host: 400, then closed" ;;
esac
if kill -0 $SOCK_PID 2>/dev/null; then ok "server keeps running after requests"; else ko "server keeps running after requests"; fi
kill -INT $SOCK_PID
wait $SOCK_PID
SOCK_RC=$?
kill $WATCHDOG 2>/dev/null; wait $WATCHDOG 2>/dev/null
if [ $SOCK_RC -eq 0 ]; then ok "SIGINT: exits 0"; else ko "SIGINT: exits 0 (got $SOCK_RC)"; fi
if ss -ltn 2>/dev/null | grep -q ":8700 "; then ko "ports released on exit"; else ok "ports released on exit"; fi
if grep -q "listening on 0.0.0.0:8700" "$SOCK_OUT"; then ok "announces its listeners"; else ko "announces its listeners"; fi

$BIN tests/configs/valid/bind.conf > /dev/null 2>&1 &
SOCK_PID=$!
sleep 0.3
timeout 5 $BIN tests/configs/valid/bind.conf > "$SOCK_OUT" 2>&1
SOCK_RC=$?
if [ $SOCK_RC -eq 1 ]; then ok "second instance on the same ports exits 1"; else ko "second instance on the same ports exits 1 (got $SOCK_RC)"; fi
if grep -q "cannot bind: Address already in use" "$SOCK_OUT"; then ok "port conflict names the reason"; else ko "port conflict names the reason"; fi
kill -INT $SOCK_PID 2>/dev/null
wait $SOCK_PID 2>/dev/null
rm -f "$SOCK_OUT"

echo "-- wildcard and specific address on one port: -t and a run agree"
run_test "-t accepts the overlap" 0 $CHECK tests/configs/valid/listen_overlap.conf
SOCK_OUT="$(mktemp /tmp/webserv_sock.XXXXXX)"
$BIN tests/configs/valid/listen_overlap.conf > "$SOCK_OUT" 2>&1 &
SOCK_PID=$!
sleep 0.3
if kill -0 $SOCK_PID 2>/dev/null; then ok "server starts instead of failing to bind"; else ko "server starts instead of failing to bind"; fi
if ss -ltn 2>/dev/null | grep -q "0.0.0.0:8710 "; then ok "only the wildcard socket for 8710"; else ko "only the wildcard socket for 8710"; fi
if ss -ltn 2>/dev/null | grep -q "127.0.0.1:8710 "; then ko "no separate 127.0.0.1:8710 socket"; else ok "no separate 127.0.0.1:8710 socket"; fi
REPLY=$(timeout 3 bash -c 'exec 3<>/dev/tcp/127.0.0.1/8710; printf "GET / HTTP/1.1\r\nHost: b.test\r\nConnection: close\r\n\r\n" >&3; cat <&3' 2>/dev/null)
case "$REPLY" in
	"HTTP/1.1 200 OK"*) ok "answers on 127.0.0.1:8710" ;;
	*) ko "answers on 127.0.0.1:8710" ;;
esac
kill -INT $SOCK_PID 2>/dev/null
wait $SOCK_PID 2>/dev/null
rm -f "$SOCK_OUT"

echo "-- out of memory: drop the client, keep serving"
# Probe: can the binary start under a memory cap at all? A sanitizer build cannot
# (ASan reserves shadow memory far beyond the cap). Its startup failure must not
# be mistaken for a finding, so the probe runs with ASAN_OPTIONS cleared - otherwise
# CI's log_path would capture it as a report.
if (ulimit -v 65536; ASAN_OPTIONS= $BIN -t tests/configs/valid/oom.conf) > /dev/null 2>&1; then
	SOCK_OUT="$(mktemp /tmp/webserv_oom.XXXXXX)"
	(ulimit -v 65536; exec $BIN tests/configs/valid/oom.conf) > "$SOCK_OUT" 2>&1 &
	SOCK_PID=$!
	sleep 0.3
	{ printf "POST / HTTP/1.1\r\nHost: x\r\nContent-Length: 314572800\r\n\r\n"; head -c 300M /dev/zero; } \
		| timeout 20 bash -c 'cat > /dev/tcp/127.0.0.1/8720' 2>/dev/null
	sleep 0.3
	if grep -q "bad_alloc" "$SOCK_OUT"; then ok "allocation failure is caught and logged"; else ko "allocation failure is caught and logged"; fi
	if kill -0 $SOCK_PID 2>/dev/null; then ok "server survives it"; else ko "server survives it"; fi
	REPLY=$(timeout 3 bash -c 'exec 3<>/dev/tcp/127.0.0.1/8720; printf "GET / HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n" >&3; cat <&3' 2>/dev/null)
	case "$REPLY" in
		"HTTP/1.1 200 OK"*) ok "still answers other clients" ;;
		*) ko "still answers other clients" ;;
	esac
	kill -INT $SOCK_PID 2>/dev/null
	wait $SOCK_PID 2>/dev/null
	SOCK_RC=$?
	if [ $SOCK_RC -eq 0 ]; then ok "still exits 0 on SIGINT"; else ko "still exits 0 on SIGINT (got $SOCK_RC)"; fi
	rm -f "$SOCK_OUT"
else
	echo "SKIP the binary cannot start under ulimit -v (sanitizer build)"
fi

echo "-- out of fds: stop accepting, keep serving"
# 16 fds: stdio and two listeners leave about ten for clients. Twenty clients
# connect at once; the rest wait in the backlog. The server must not spin on its
# readable listener meanwhile, and must take new clients once fds free up.
SOCK_OUT="$(mktemp /tmp/webserv_fds.XXXXXX)"
(ulimit -n 16; exec $BIN tests/configs/valid/bind.conf) > "$SOCK_OUT" 2>&1 &
SOCK_PID=$!
sleep 0.3
timeout 5 bash -c 'for i in $(seq 1 20); do exec {fd}<>/dev/tcp/127.0.0.1/8700 || break; done; sleep 2' 2>/dev/null &
HOLDERS=$!
sleep 0.5
CPU_BEFORE=$(awk '{print $14 + $15}' /proc/$SOCK_PID/stat 2>/dev/null)
sleep 1
CPU_AFTER=$(awk '{print $14 + $15}' /proc/$SOCK_PID/stat 2>/dev/null)
if [ -n "$CPU_BEFORE" ] && [ $((CPU_AFTER - CPU_BEFORE)) -lt 20 ]; then
	ok "no busy loop while out of fds"
else
	ko "no busy loop while out of fds (cpu ticks: $CPU_BEFORE -> $CPU_AFTER)"
fi
wait $HOLDERS 2>/dev/null
sleep 0.3
REPLY=$(timeout 3 bash -c 'exec 3<>/dev/tcp/127.0.0.1/8700; printf "GET / HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n" >&3; cat <&3' 2>/dev/null)
case "$REPLY" in
	"HTTP/1.1 200 OK"*) ok "answers again once fds are free" ;;
	*) ko "answers again once fds are free" ;;
esac
if kill -0 $SOCK_PID 2>/dev/null; then ok "server survives it"; else ko "server survives it"; fi
kill -INT $SOCK_PID 2>/dev/null
wait $SOCK_PID 2>/dev/null
rm -f "$SOCK_OUT"

echo "-- CGI: scripts run through the event loop"
# cgi_ext needs an absolute interpreter, so the cgi_tester line is added here.
CGI_CONF="$(mktemp /tmp/webserv_cgi.XXXXXX)"
CGI_TMP="$(mktemp -d /tmp/webserv_cgi.XXXXXX)"
sed "s|cgi_ext .py /usr/bin/python3;|&\n\t\tcgi_ext .bla $PWD/tests/cgi_tester;|" \
	tests/configs/valid/cgi.conf > "$CGI_CONF"
$BIN "$CGI_CONF" > /dev/null 2>&1 &
SOCK_PID=$!
( sleep 20; kill -9 $SOCK_PID 2>/dev/null ) 2>/dev/null &
WATCHDOG=$!
sleep 0.3
CGI=http://127.0.0.1:8930/cgi-bin
cgi_expect()
{
	NAME=$1
	NEEDLE=$2
	shift 2
	if curl -s -i --max-time 5 "$@" 2>/dev/null | tr -d '\r' | grep -qF -- "$NEEDLE"; then
		ok "$NAME"
	else
		ko "$NAME (missing: $NEEDLE)"
	fi
}
cgi_expect "GET runs the script"         "HTTP/1.1 200 OK"            "$CGI/echo.py"
cgi_expect "query string"                "QUERY_STRING=a=1&b=%20"     "$CGI/echo.py?a=1&b=%20"
cgi_expect "path info"                   "PATH_INFO=/x/y"             "$CGI/echo.py/x/y"
cgi_expect "headers as HTTP_*"           "HTTP_X_TEST=yes"            -H "X-Test: yes" "$CGI/echo.py"
cgi_expect "runs in the script's dir"    "cwd=cgi"                    "$CGI/echo.py"
cgi_expect "POST body on stdin"          "body=name=ana"              -d "name=ana" "$CGI/echo.py"
cgi_expect "POST CONTENT_LENGTH"         "CONTENT_LENGTH=8"           -d "name=ana" "$CGI/echo.py"
cgi_expect "chunked body, de-chunked"    "body=sent in chunks"        -H "Transfer-Encoding: chunked" \
	--data-binary "sent in chunks" "$CGI/echo.py"
cgi_expect "chunked CONTENT_LENGTH"      "CONTENT_LENGTH=14"          -H "Transfer-Encoding: chunked" \
	--data-binary "sent in chunks" "$CGI/echo.py"
cgi_expect "output without headers: 502" "HTTP/1.1 502"               "$CGI/bad.py"
cgi_expect "Location alone: 302"         "HTTP/1.1 302"               "$CGI/redirect.py"
cgi_expect "missing script: 404"         "HTTP/1.1 404"               "$CGI/missing.py"
cgi_expect "directory as script: 403"    "HTTP/1.1 403"               "$CGI/dir.py"
cgi_expect "cgi_tester GET"              "HTTP/1.1 200 OK"            "$CGI/youpi.bla"
cgi_expect "cgi_tester POST"             "HELLO TESTER"               -d "hello tester" "$CGI/youpi.bla"
# larger than a pipe buffer both ways: the loop must interleave writes and reads
head -c 300000 /dev/urandom > "$CGI_TMP/in"
curl -s --max-time 5 --data-binary @"$CGI_TMP/in" -o "$CGI_TMP/out" "$CGI/cat.py" 2>/dev/null
if cmp -s "$CGI_TMP/in" "$CGI_TMP/out"; then ok "300 KB body echoed intact"; else ko "300 KB body echoed intact"; fi
# a second interpreter in the same location (bonus: multiple CGI)
if [ -x /usr/bin/php-cgi ]; then
	cgi_expect "php: GET, query parsed"     "get.name=ana b"             "$CGI/info.php?name=ana%20b"
	cgi_expect "php: path info"             "path_info=/x/y"             "$CGI/info.php/x/y"
	cgi_expect "php: form POST parsed"      "post.name=bob"              -d "name=bob" "$CGI/info.php"
	cgi_expect "php: chunked form POST"     "post.name=chunky"           -H "Transfer-Encoding: chunked" \
		-d "name=chunky" "$CGI/info.php"
	cgi_expect "php: status from the script" "HTTP/1.1 404"             "$CGI/info.php?status=404"
	cgi_expect "php: Location: 302"         "Location: /elsewhere"       "$CGI/info.php?go=/elsewhere"
	cgi_expect "php: fatal error: 500"      "HTTP/1.1 500"               "$CGI/fatal.php"
	CONNECTS=$(curl -s -o /dev/null -o /dev/null --max-time 5 -w '%{num_connects} %{http_code} ' \
		"$CGI/echo.py" "$CGI/info.php" 2>/dev/null)
	if [ "$CONNECTS" = "1 200 0 200 " ]; then ok "python then php on one connection"; else ko "python then php on one connection ($CONNECTS)"; fi
else
	echo "SKIP php: /usr/bin/php-cgi not installed"
fi
if [ -z "$(ps -o pid= --ppid $SOCK_PID 2>/dev/null)" ]; then ok "no script left running"; else ko "no script left running"; fi
if ps -o stat= --ppid $SOCK_PID 2>/dev/null | grep -q Z; then ko "no zombie"; else ok "no zombie"; fi
if kill -0 $SOCK_PID 2>/dev/null; then ok "server keeps running"; else ko "server keeps running"; fi
kill -INT $SOCK_PID 2>/dev/null
wait $SOCK_PID 2>/dev/null
kill $WATCHDOG 2>/dev/null; wait $WATCHDOG 2>/dev/null
rm -rf "$CGI_CONF" "$CGI_TMP"

echo "-- POST: uploads through a running server"
UP_TMP="$(mktemp -d /tmp/webserv_up.XXXXXX)"
mkdir "$UP_TMP/store"
cat > "$UP_TMP/up.conf" <<EOF
server {
	listen 8941;
	location /uploads {
		root $UP_TMP/store;
		allow_methods GET POST DELETE;
		upload_store $UP_TMP/store;
		client_max_body_size 300000;
	}
	location /readonly {
		root $UP_TMP/store;
		allow_methods GET;
	}
}
EOF
$BIN "$UP_TMP/up.conf" > /dev/null 2>&1 &
SOCK_PID=$!
( sleep 20; kill -9 $SOCK_PID 2>/dev/null ) 2>/dev/null &
WATCHDOG=$!
sleep 0.3
UP=http://127.0.0.1:8941/uploads
head -c 200000 /dev/urandom > "$UP_TMP/photo.bin"
cgi_expect "curl -F: 201"                "HTTP/1.1 201"             -F "f=@$UP_TMP/photo.bin" "$UP"
if cmp -s "$UP_TMP/photo.bin" "$UP_TMP/store/photo.bin"; then ok "multipart file stored intact"; else ko "multipart file stored intact"; fi
cgi_expect "same name again: renamed"    "Location: /uploads/photo-1.bin" -F "f=@$UP_TMP/photo.bin" "$UP"
cgi_expect "curl --data-binary: 201"     "Location: /uploads/raw.bin" --data-binary @"$UP_TMP/photo.bin" "$UP/raw.bin"
if cmp -s "$UP_TMP/photo.bin" "$UP_TMP/store/raw.bin"; then ok "raw body stored intact"; else ko "raw body stored intact"; fi
cgi_expect "chunked body: 201"           "HTTP/1.1 201"             -H "Transfer-Encoding: chunked" \
	--data-binary "sent in chunks" "$UP/chunked.txt"
if [ "$(cat "$UP_TMP/store/chunked.txt" 2>/dev/null)" = "sent in chunks" ]; then ok "chunked body de-chunked"; else ko "chunked body de-chunked"; fi
cgi_expect "path in filename dropped"    "Location: /uploads/evil.txt" -F "f=@$UP_TMP/photo.bin;filename=../../evil.txt" "$UP"
head -c 300001 /dev/zero > "$UP_TMP/big"
cgi_expect "over client_max_body_size: 413" "HTTP/1.1 413"          --data-binary @"$UP_TMP/big" "$UP/big"
if [ ! -e "$UP_TMP/store/big" ]; then ok "nothing stored on 413"; else ko "nothing stored on 413"; fi
echo "-- DELETE: remove what was uploaded"
cgi_expect "curl -X DELETE: 204"         "HTTP/1.1 204"             -X DELETE "$UP/photo.bin"
if [ ! -e "$UP_TMP/store/photo.bin" ]; then ok "uploaded file removed"; else ko "uploaded file removed"; fi
cgi_expect "GET after DELETE: 404"       "HTTP/1.1 404"             "$UP/photo.bin"
cgi_expect "DELETE again: 404"           "HTTP/1.1 404"             -X DELETE "$UP/photo.bin"
cgi_expect "DELETE the store folder: 403" "HTTP/1.1 403"            -X DELETE "$UP/"
cgi_expect "DELETE not allowed: 405"     "Allow: GET"               -X DELETE "http://127.0.0.1:8941/readonly/raw.bin"
if [ -e "$UP_TMP/store/raw.bin" ]; then ok "file kept on 405"; else ko "file kept on 405"; fi
if kill -0 $SOCK_PID 2>/dev/null; then ok "server keeps running"; else ko "server keeps running"; fi
kill -INT $SOCK_PID 2>/dev/null
wait $SOCK_PID 2>/dev/null
kill $WATCHDOG 2>/dev/null; wait $WATCHDOG 2>/dev/null
rm -rf "$UP_TMP"

echo "-- unit tests: config, loop, http"
UNIT_SRC="src/config/Config.cpp src/config/ConfigParser.cpp \
	src/config/ConfigTokenizer.cpp src/config/Listener.cpp \
	src/config/LocationConfig.cpp src/config/ServerConfig.cpp \
	src/net/CgiProcess.cpp src/net/Connection.cpp src/net/EventLoop.cpp \
	src/net/Socket.cpp \
	src/http/Cgi.cpp src/http/HttpRequest.cpp src/http/RequestHandler.cpp \
	src/http/FileUtils.cpp src/http/HttpStatus.cpp src/http/HttpUtils.cpp \
	src/http/HttpResponse.cpp src/http/ErrorPage.cpp src/http/Uri.cpp \
	src/http/StaticFile.cpp src/http/Upload.cpp src/http/Delete.cpp"
UNIT_CXXFLAGS="${UNIT_CXXFLAGS:--Wall -Wextra -Werror -std=c++98}"
for UNIT_TEST in tests/unit/*.cpp; do
	UNIT_BIN="$(mktemp -u /tmp/webserv_unit.XXXXXX)"
	if c++ $UNIT_CXXFLAGS -Iinclude \
		"$UNIT_TEST" $UNIT_SRC -o "$UNIT_BIN" 2>/dev/null; then
		UNIT_OUT=$("$UNIT_BIN")
		echo "$UNIT_OUT" | grep -v "^unit passed:"
		PASSED=$((PASSED + $(echo "$UNIT_OUT" | grep -c "^OK")))
		FAILED=$((FAILED + $(echo "$UNIT_OUT" | grep -c "^KO")))
		rm -f "$UNIT_BIN"
	else
		ko "$(basename "$UNIT_TEST") failed to compile"
	fi
done

echo
echo "passed: $PASSED   failed: $FAILED"
[ $FAILED -eq 0 ]
