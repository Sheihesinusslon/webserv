#!/usr/bin/env python3
import os

print("Content-Type: text/plain")
print("")
print("hello from cgi")
print("REQUEST_METHOD=" + os.environ.get("REQUEST_METHOD", ""))
print("QUERY_STRING=" + os.environ.get("QUERY_STRING", ""))
