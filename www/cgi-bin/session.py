#!/usr/bin/env python3
# Demo of the server's sessions (./webserv_bonus): a visit counter and a login.
# The cookie holds only the session id. The server keeps the values and passes
# them in as SESSION_<KEY>; X-Session-Set / X-Session-Destroy lines change them.
import html
import os
import sys
import urllib.parse

SELF = "/cgi-bin/session.py"


def redirect(*session_lines):
	"""Post/Redirect/Get: a reload after a form does not post it again."""
	for line in session_lines:
		print(line)
	print("Status: 303 See Other")
	print("Location: " + SELF)
	print("")


def clean(name):
	"""Printable only: a CR or LF in a header line would start a new one."""
	return "".join(c for c in name if c.isprintable()).strip()[:40]


def post():
	fields = urllib.parse.parse_qs(sys.stdin.read())
	action = fields.get("action", [""])[0]
	name = clean(fields.get("name", [""])[0])
	if action == "logout":
		redirect("X-Session-Destroy: 1")
	elif action == "login" and name:
		redirect("X-Session-Set: user=" + name)
	else:
		redirect()


def account(user):
	if user:
		return ("<p>Logged in as <b>%s</b>.</p>"
			"<form method=\"post\"><input type=\"hidden\" name=\"action\" value=\"logout\">"
			"<button>Log out</button></form>" % html.escape(user))
	return ("<form method=\"post\"><input type=\"hidden\" name=\"action\" value=\"login\">"
		"<input name=\"name\" placeholder=\"your name\"> <button>Log in</button></form>")


def get():
	sid = os.environ.get("SESSION_ID", "")
	visits = int(os.environ.get("SESSION_VISITS", "0")) + 1
	print("X-Session-Set: visits=%d" % visits)
	print("Content-Type: text/html; charset=utf-8")
	print("")
	print("<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>session.py</title>"
		"<link rel=\"stylesheet\" href=\"/style.css\"></head><body>")
	print("<h1>Sessions</h1>")
	print("<p>Visit <b>%d</b> of this session.</p>" % visits)
	print(account(os.environ.get("SESSION_USER", "")))
	if sid:
		print("<p>Session id <code>%s</code>, from the <code>sid</code> cookie.</p>" % sid)
	else:
		print("<p>New session: this answer sets the <code>sid</code> cookie.</p>")
	print("<p>The cookie holds only the id; the values stay in the server's memory."
		" A private window gets a session of its own; restarting the server"
		" forgets them all.</p>")
	print("</body></html>")


def unsupported():
	print("Content-Type: text/html; charset=utf-8")
	print("")
	print("<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>session.py</title>"
		"<link rel=\"stylesheet\" href=\"/style.css\"></head><body>"
		"<h1>Sessions</h1><p>This server keeps no sessions: run"
		" <code>make bonus</code> and <code>./webserv_bonus</code>.</p></body></html>")


if "SESSION_ID" not in os.environ:
	unsupported()
elif os.environ.get("REQUEST_METHOD") == "POST":
	post()
else:
	get()
