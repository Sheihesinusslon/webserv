#!/usr/bin/env python3
# For tests/py/test_session.py: ?set=key=value and ?destroy=1 become X-Session
# lines; the body lists the SESSION_* variables the script received.
import os
import urllib.parse

query = urllib.parse.parse_qs(os.environ.get("QUERY_STRING", ""))
for pair in query.get("set", []):
	print("X-Session-Set: " + pair)
if "destroy" in query:
	print("X-Session-Destroy: 1")
print("Content-Type: text/plain")
print("")
for name in sorted(os.environ):
	if name.startswith("SESSION_"):
		print("%s=%s" % (name, os.environ[name]))
