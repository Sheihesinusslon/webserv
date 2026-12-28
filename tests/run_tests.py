#!/usr/bin/env python3
"""Runs every webserv test: python3 tests/run_tests.py [-k name] [-f]"""
import os
import sys
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

if __name__ == "__main__":
	os.chdir(ROOT)
	if not os.access("webserv", os.X_OK):
		sys.exit("./webserv not found, run make first")
	unittest.main(module=None, argv=[sys.argv[0], "discover",
		"-s", "tests/py", "-t", "tests/py", "-v", *sys.argv[1:]])
