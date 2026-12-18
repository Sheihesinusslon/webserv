#!/usr/bin/env python3
# Demo CGI script: a form that posts to itself, and what the server passed in.
import html
import os
import sys
import urllib.parse

method = os.environ.get("REQUEST_METHOD", "")
query = os.environ.get("QUERY_STRING", "")
body = sys.stdin.read() if method == "POST" else ""
fields = urllib.parse.parse_qs(body if method == "POST" else query)
name = html.escape(fields.get("name", ["stranger"])[0])

print("Content-Type: text/html; charset=utf-8")
print("")
print("<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>hello.py</title>"
	"<link rel=\"stylesheet\" href=\"/style.css\"></head><body>")
print("<h1>Hello, %s, from Python</h1>" % name)
print("<form method=\"post\"><input name=\"name\" placeholder=\"your name\">"
	" <button>POST</button></form>")
print("<p><a href=\"?name=query\">GET with a query</a> &middot;"
	" <a href=\"/cgi-bin/hello.php\">the same in PHP</a></p>")
print("<pre>REQUEST_METHOD=%s\nQUERY_STRING=%s\nCONTENT_LENGTH=%s</pre>"
	% (html.escape(method), html.escape(query),
		html.escape(os.environ.get("CONTENT_LENGTH", ""))))
print("</body></html>")
