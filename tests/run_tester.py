#!/usr/bin/env python3
"""Runs the 42 tester (tests/tester) on tests/configs/tester.conf.
usage: python3 tests/run_tester.py        (after make; takes a few minutes)

Not part of make test: it is slow and needs no sanitizers. Exits 0 when the
tester reaches its end, 1 otherwise; the tester's output is printed."""
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tests", "py"))
from common import Server  # noqa: E402

PORT = 8070
STORE = "/tmp/webserv_tester_store"	# upload_store in tester.conf


def config():
	"""tester.conf plus the cgi_tester line, which needs an absolute path."""
	with open("tests/configs/tester.conf") as f:
		text = f.read()
	line = "index youpi.bad_extension;"
	text = text.replace(line, line + "\n\t\tcgi_ext .bla %s/tests/cgi_tester;" % ROOT)
	conf = tempfile.NamedTemporaryFile("w", suffix=".conf", delete=False)
	conf.write(text)
	conf.close()
	return conf.name


def main():
	os.chdir(ROOT)
	if not os.access("webserv", os.X_OK):
		sys.exit("./webserv not found, run make first")
	shutil.rmtree(STORE, ignore_errors=True)
	os.mkdir(STORE)
	conf = config()
	server = Server(conf, PORT).start()
	try:
		# the tester waits for Enter between its intro pages
		run = subprocess.run(["./tests/tester", "http://127.0.0.1:%d" % PORT],
			input="\n" * 20, capture_output=True, text=True, timeout=1800)
		output = run.stdout + run.stderr
		print(output)
		alive = server.alive()
	finally:
		code = server.stop()
		os.unlink(conf)
		shutil.rmtree(STORE, ignore_errors=True)
	failed = "FATAL ERROR" in output or run.returncode != 0
	print("tester: %s; server %s, exit %s" % ("FAILED" if failed else "passed",
		"alive at the end" if alive else "DIED", code))
	return 1 if failed or not alive else 0


if __name__ == "__main__":
	sys.exit(main())
