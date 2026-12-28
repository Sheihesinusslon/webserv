#!/usr/bin/env python3
"""Stress checks for the manual "Heavy" workflow (.github/workflows/heavy.yml).
Not part of make test: slow, and needs siege / valgrind installed.

usage (from the repo root, after make):
  python3 .github/scripts/stress.py siege      # short siege set on config/default.conf
  python3 .github/scripts/stress.py valgrind   # the server under valgrind, under load

Both exit 1 when a check fails. SIEGE and VALGRIND override the binaries' paths.

siege:    five short runs (the evaluation sheet's, 255 clients, keep-alive, CGI, a URL
          mix with uploads and a refused 2 MB body). Each run must keep availability
          >= 99.5 %; after each, the server must be alive with its fds back to where
          they started and no child left; memory must not grow across the runs.
valgrind: memcheck with --track-fds, siege plus raw-socket traffic (broken requests,
          413, CGI, upload + delete, clients leaving mid-request), then SIGINT: exit 0,
          no error, nothing lost, no fd left open but the inherited ones."""
import os
import random
import re
import shutil
import signal
import socket
import subprocess
import sys
import tempfile
import threading
import time

CONFIG = "config/default.conf"
PORT = 8081
URL = "http://127.0.0.1:%d" % PORT
UPLOADS = "www/uploads"
SIEGE = os.environ.get("SIEGE", "siege")
VALGRIND = os.environ.get("VALGRIND", "valgrind")
MIN_AVAILABILITY = 99.5		# the evaluation sheet asks for more than 99.5 %
MAX_RSS_GROWTH_KB = 4096	# between the first run and the last


# ---- the server under test --------------------------------------------------

def can_connect(port):
	try:
		socket.create_connection(("127.0.0.1", port), timeout=1).close()
		return True
	except OSError:
		return False


def wait_for(condition, seconds):
	end = time.monotonic() + seconds
	while time.monotonic() < end:
		if condition():
			return True
		time.sleep(0.1)
	return condition()


class Server:
	"""./webserv on CONFIG, optionally behind a wrapper (valgrind)."""

	def __init__(self, wrapper=()):
		self.log = tempfile.TemporaryFile("w+", errors="replace")
		self.proc = subprocess.Popen([*wrapper, "./webserv", CONFIG],
			stdout=self.log, stderr=subprocess.STDOUT)
		if not wait_for(lambda: not self.alive() or can_connect(PORT), 60) \
				or not self.alive():
			self.stop()
			sys.exit("webserv did not start:\n" + self.output())
		self.pid = self.server_pid()

	def server_pid(self):
		"""The webserv process: the wrapper's pid, as valgrind runs it in place."""
		return self.proc.pid

	def alive(self):
		return self.proc.poll() is None

	def stop(self, seconds=60):
		if self.alive():
			self.proc.send_signal(signal.SIGINT)
		try:
			return self.proc.wait(seconds)
		except subprocess.TimeoutExpired:
			self.proc.kill()
			self.proc.wait()
			return "killed: no exit %d s after SIGINT" % seconds

	def output(self):
		self.log.seek(0)
		return self.log.read()

	def rss_kb(self):
		with open("/proc/%d/status" % self.pid) as f:
			return int([l.split()[1] for l in f if l.startswith("VmRSS")][0])

	def fds(self):
		return len(os.listdir("/proc/%d/fd" % self.pid))

	def children(self):
		found = []
		for pid in filter(str.isdigit, os.listdir("/proc")):
			try:
				with open("/proc/%s/stat" % pid) as f:
					fields = f.read().rsplit(")", 1)[1].split()
			except OSError:
				continue
			if int(fields[1]) == self.pid:
				found.append(pid + (" (zombie)" if fields[0] == "Z" else ""))
		return found


class Uploads:
	"""POSTs really store files in www/uploads: remove what a run added."""

	def __init__(self):
		self.before = set(os.listdir(UPLOADS))

	def clean(self):
		added = set(os.listdir(UPLOADS)) - self.before
		for name in added:
			os.remove(os.path.join(UPLOADS, name))
		return len(added)


class Checks:
	def __init__(self):
		self.failed = []

	def expect(self, condition, message):
		print("  %s  %s" % ("ok  " if condition else "FAIL", message), flush=True)
		if not condition:
			self.failed.append(message)

	def verdict(self):
		if self.failed:
			print("\nFAILED: %d check(s)" % len(self.failed))
			for message in self.failed:
				print("  - " + message)
			return 1
		print("\nall checks passed")
		return 0


# ---- siege --------------------------------------------------------------------

def siege_rc(tmp, keep_alive):
	path = os.path.join(tmp, "keepalive.rc" if keep_alive else "close.rc")
	with open(path, "w") as f:
		f.write("verbose = false\nlogging = false\nshow-logfile = false\n"
			"protocol = HTTP/1.1\nconnection = %s\ntimeout = 30\n"
			"failures = 1000000\n" % ("keep-alive" if keep_alive else "close"))
	return path


def url_mix(tmp):
	big = os.path.join(tmp, "2mb.bin")
	with open(big, "wb") as f:
		f.write(b"x" * 2 * 1024 * 1024)
	path = os.path.join(tmp, "urls.txt")
	with open(path, "w") as f:
		f.write("\n".join([
			URL + "/",
			URL + "/style.css",
			URL + "/logo.svg",
			URL + "/gallery",					# 301, followed
			URL + "/missing",					# 404 page
			URL + "/old-site",					# configured 301
			URL + "/cgi-bin/hello.py?name=siege",
			URL + "/uploads POST name=siege",	# stored: upload-<time>
			URL + "/ POST <" + big,				# over 1 MB: 413, lingering close
		]) + "\n")
	return path


SIEGE_STATS = {
	"transactions": r"Transactions:\s+(\d+)",
	"availability": r"Availability:\s+([\d.]+)",
	"rate": r"Transaction rate:\s+([\d.]+)",
	"failed": r"Failed transactions:\s+(\d+)",
}


def run_siege(rc, args, tmp):
	"""siege prints its summary on stderr; HOME keeps it off ~/.siege.
	siege 4.0 can hang after its time is up: SIGINT makes it stop and print
	its summary, a kill comes 10 s later."""
	env = dict(os.environ, HOME=tmp)
	seconds = int(args[args.index("-t") + 1].rstrip("S"))
	with tempfile.TemporaryFile("w+", errors="replace") as out:
		proc = subprocess.Popen([SIEGE, "-R", rc, "-b", *args], stdin=subprocess.DEVNULL,
			stdout=out, stderr=subprocess.STDOUT, env=env)
		try:
			proc.wait(seconds + 30)
		except subprocess.TimeoutExpired:
			print("  siege still running %d s after its end: SIGINT" % 30, flush=True)
			proc.send_signal(signal.SIGINT)
			try:
				proc.wait(10)
			except subprocess.TimeoutExpired:
				proc.kill()
				proc.wait()
		out.seek(0)
		text = out.read()
	stats = {}
	for key, pattern in SIEGE_STATS.items():
		match = re.search(pattern, text)
		stats[key] = float(match.group(1)) if match else None
	return stats, text


def siege_mode():
	tmp = tempfile.mkdtemp(prefix="webserv_siege.")
	close_rc, keep_rc = siege_rc(tmp, False), siege_rc(tmp, True)
	runs = [
		("evaluation sheet: 25 clients, GET /", close_rc, ["-c", "25", "-t", "20S", URL + "/"]),
		("255 clients, GET /", close_rc, ["-c", "255", "-t", "20S", URL + "/"]),
		("keep-alive, 50 clients", keep_rc, ["-c", "50", "-t", "20S", URL + "/"]),
		("CGI, 20 clients", close_rc, ["-c", "20", "-t", "15S",
			URL + "/cgi-bin/hello.py?name=siege"]),
		("URL mix, 50 clients", close_rc, ["-c", "50", "-t", "15S", "-i", "-f",
			url_mix(tmp)]),
	]
	checks = Checks()
	uploads = Uploads()
	server = Server()
	baseline = server.fds()
	rss = []
	print("webserv pid %d, %d fds at start, %d KB\n" % (server.pid, baseline,
		server.rss_kb()), flush=True)
	try:
		for name, rc, args in runs:
			print("== %s: siege %s" % (name, " ".join(args)), flush=True)
			stats, text = run_siege(rc, args, tmp)
			if stats["availability"] is None:
				print(text)
			print("  %s transactions, %s %% available, %s trans/s, %s failed" % (
				stats["transactions"], stats["availability"], stats["rate"],
				stats["failed"]), flush=True)
			checks.expect(stats["availability"] is not None
				and stats["availability"] >= MIN_AVAILABILITY,
				"%s: availability %s %% >= %s %%" % (name, stats["availability"],
				MIN_AVAILABILITY))
			checks.expect(server.alive(), "%s: server alive" % name)
			if not server.alive():
				break
			fds_back = wait_for(lambda: server.fds() == baseline, 15)
			checks.expect(fds_back, "%s: fds back to %d (now %d)" % (name, baseline,
				server.fds()))
			no_child = wait_for(lambda: not server.children(), 15)
			checks.expect(no_child, "%s: no child process left %s" % (name,
				server.children() or ""))
			rss.append(server.rss_kb())
			print("  rss %d KB" % rss[-1], flush=True)
		if len(rss) > 1:
			checks.expect(rss[-1] - rss[0] <= MAX_RSS_GROWTH_KB,
				"memory flat across runs: %d -> %d KB (max +%d)" % (rss[0], rss[-1],
				MAX_RSS_GROWTH_KB))
	finally:
		code = server.stop()
		print("\n%d uploaded files removed" % uploads.clean())
		shutil.rmtree(tmp, ignore_errors=True)
	checks.expect(code == 0, "SIGINT: exit 0 (got %s)" % code)
	return checks.verdict()


# ---- valgrind -----------------------------------------------------------------

def request(data, read=True):
	with socket.create_connection(("127.0.0.1", PORT), timeout=30) as sock:
		sock.sendall(data)
		if read:
			while sock.recv(65536):
				pass


def http(method, target, body=b"", headers=()):
	lines = ["%s %s HTTP/1.1" % (method, target), "Host: x", "Connection: close",
		*headers]
	if body:
		lines.append("Content-Length: %d" % len(body))
	return ("\r\n".join(lines) + "\r\n\r\n").encode() + body


def form(name, content):
	boundary = "stressBoundary"
	body = (b"--%s\r\nContent-Disposition: form-data; name=\"f\"; filename=\"%s\"\r\n\r\n"
		% (boundary.encode(), name.encode())) + content + b"\r\n--%s--\r\n" % boundary.encode()
	return body, ["Content-Type: multipart/form-data; boundary=" + boundary]


def upload_then_delete():
	body, headers = form("valgrind-%d.bin" % random.randint(0, 10 ** 9), b"v" * 3000)
	with socket.create_connection(("127.0.0.1", PORT), timeout=30) as sock:
		sock.sendall(http("POST", "/uploads", body, headers))
		answer = b""
		while b"\r\n\r\n" not in answer:
			chunk = sock.recv(65536)
			if not chunk:
				break
			answer += chunk
	match = re.search(rb"\r\nLocation: (\S+)", answer)
	if match:
		request(http("DELETE", match.group(1).decode()))


ACTIONS = [
	lambda: request(http("GET", "/")),
	lambda: request(http("GET", "/style.css")),
	lambda: request(http("GET", "/gallery")),
	lambda: request(http("GET", "/missing")),
	lambda: request(http("DELETE", "/")),							# 405
	lambda: request(http("GET", "/cgi-bin/hello.py?name=valgrind")),
	lambda: request(http("POST", "/cgi-bin/hello.py", b"name=post")),
	upload_then_delete,
	lambda: request(b"FOO / HTTP/1.1\r\nHost: x\r\n\r\n"),			# 501
	lambda: request(b"hello\r\n\r\n"),								# 400
	lambda: request(http("GET", "/" + "a" * 9000)),				# 414
	lambda: request(http("POST", "/uploads", headers=["Content-Length: 20000000"])),
	lambda: request(http("POST", "/uploads", b"z" * 5000)[:200], read=False),
]


def raw_load(seconds, workers):
	end = time.monotonic() + seconds
	errors = []

	def worker():
		while time.monotonic() < end:
			try:
				random.choice(ACTIONS)()
			except OSError as error:
				errors.append(error)

	threads = [threading.Thread(target=worker) for _ in range(workers)]
	for thread in threads:
		thread.start()
	for thread in threads:
		thread.join()
	return errors


def leaked_fds(log):
	"""Entries of the FILE DESCRIPTORS report not inherited from the parent."""
	report = log.split("FILE DESCRIPTORS:", 1)
	if len(report) < 2:
		return None
	lines = [re.sub(r"^==\d+==\s?", "", l) for l in report[1].splitlines()]
	leaked = []
	for i, line in enumerate(lines):
		if line.startswith("Open "):
			following = next((l for l in lines[i + 1:] if l.strip()), "")
			if "inherited from parent" not in following:
				leaked.append(line)
	return leaked


def valgrind_mode():
	tmp = tempfile.mkdtemp(prefix="webserv_valgrind.")
	log_path = os.environ.get("VALGRIND_LOG", os.path.join(tmp, "valgrind.log"))
	wrapper = [VALGRIND, "--leak-check=full", "--show-leak-kinds=all",
		"--errors-for-leak-kinds=definite,indirect,possible", "--track-fds=yes",
		"--child-silent-after-fork=yes", "--error-exitcode=99",
		"--log-file=" + log_path]
	checks = Checks()
	uploads = Uploads()
	server = Server(wrapper)
	print("webserv under valgrind, pid %d\n" % server.pid, flush=True)
	try:
		if shutil.which(SIEGE):
			print("== siege, 10 clients, URL mix, 15 s", flush=True)
			stats, text = run_siege(siege_rc(tmp, False),
				["-c", "10", "-t", "15S", "-i", "-f", url_mix(tmp)], tmp)
			print("  %s transactions, %s %% available" % (stats["transactions"],
				stats["availability"]), flush=True)
		print("== raw sockets: 10 workers, 20 s", flush=True)
		errors = raw_load(20, 10)
		print("  %d client errors" % len(errors), flush=True)
		checks.expect(server.alive(), "server alive under load")
		checks.expect(wait_for(lambda: not server.children(), 30),
			"no child process left %s" % (server.children() or ""))
	finally:
		code = server.stop(120)
		print("\n%d uploaded files removed" % uploads.clean())
	with open(log_path, errors="replace") as f:
		log = f.read()
	summary = re.search(r"ERROR SUMMARY: (\d+) errors", log)
	in_use = re.search(r"in use at exit: ([\d,]+) bytes", log)
	leaked = leaked_fds(log)
	print("\n" + "\n".join(l for l in log.splitlines()
		if re.search(r"in use at exit|lost:|reachable:|ERROR SUMMARY|FILE DESCRIPTORS", l)))
	checks.expect(code == 0, "SIGINT: exit 0 (got %s; 99: valgrind found errors)" % code)
	checks.expect(summary is not None and summary.group(1) == "0",
		"valgrind: 0 errors (%s)" % (summary.group(1) if summary else "no summary"))
	checks.expect(in_use is not None and in_use.group(1) == "0",
		"valgrind: 0 bytes in use at exit (%s)" % (in_use.group(1) if in_use else "?"))
	checks.expect(leaked == [], "valgrind: no fd left open but the inherited ones %s"
		% (leaked if leaked else ""))
	if checks.failed:
		print("\nfull valgrind log: " + log_path)
	else:
		shutil.rmtree(tmp, ignore_errors=True)
	return checks.verdict()


if __name__ == "__main__":
	modes = {"siege": siege_mode, "valgrind": valgrind_mode}
	if len(sys.argv) != 2 or sys.argv[1] not in modes:
		sys.exit(__doc__)
	os.chdir(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
	if not os.access("webserv", os.X_OK):
		sys.exit("./webserv not found, run make first")
	sys.exit(modes[sys.argv[1]]())
