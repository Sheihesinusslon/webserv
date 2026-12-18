#!/usr/bin/env python3
# Shows what the server passed to the script, then echoes the body.
import os
import sys

body = sys.stdin.buffer.read()
out = sys.stdout.buffer
out.write(b"Content-Type: text/plain\r\n\r\n")
for name in ("REQUEST_METHOD", "QUERY_STRING", "SCRIPT_NAME", "PATH_INFO",
		"CONTENT_LENGTH", "HTTP_X_TEST"):
	out.write(("%s=%s\n" % (name, os.environ.get(name, ""))).encode())
out.write(("cwd=%s\n" % os.path.basename(os.getcwd())).encode())
out.write(b"body=" + body)
