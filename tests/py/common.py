import os
import re
import resource
import signal
import socket
import subprocess
import tempfile
import time
import unittest

BIN = "./webserv"
TIMEOUT = 5

REASONS = {
	200: "OK", 201: "Created", 204: "No Content",
	301: "Moved Permanently", 302: "Found",
	400: "Bad Request", 403: "Forbidden", 404: "Not Found",
	405: "Method Not Allowed", 409: "Conflict",
	413: "Content Too Large", 414: "URI Too Long",
	431: "Request Header Fields Too Large", 500: "Internal Server Error",
	501: "Not Implemented", 502: "Bad Gateway",
	505: "HTTP Version Not Supported",
}


def webserv(*args, env=None, limits=None):
	"""Runs the binary to the end: CompletedProcess with text stdout/stderr."""
	return subprocess.run([BIN, *args], capture_output=True, text=True,
		timeout=10, env=env, preexec_fn=set_limits(limits))


def set_limits(limits):
	if not limits:
		return None
	def apply():
		for name, value in limits.items():
			resource.setrlimit(name, (value, value))
	return apply


def listening():
	"""Addresses in LISTEN state, as ss prints them: '0.0.0.0:8700'."""
	out = subprocess.run(["ss", "-ltnH"], capture_output=True, text=True).stdout
	return {line.split()[3] for line in out.splitlines() if line.strip()}


def wait_for(condition, seconds=TIMEOUT):
	end = time.monotonic() + seconds
	while time.monotonic() < end:
		if condition():
			return True
		time.sleep(0.05)
	return condition()


def can_connect(port):
	try:
		socket.create_connection(("127.0.0.1", port), timeout=1).close()
		return True
	except OSError:
		return False


class Server:
	"""A webserv process on one config, stopped with SIGINT."""

	def __init__(self, config, port, limits=None, env=None, binary=BIN):
		self.binary = binary
		self.config = config
		self.port = port
		self.limits = limits
		self.env = env
		self.proc = None

	def start(self):
		self.log = tempfile.TemporaryFile(mode="w+", errors="replace")
		self.proc = subprocess.Popen([self.binary, self.config], stdout=self.log,
			stderr=subprocess.STDOUT, env=self.env,
			preexec_fn=set_limits(self.limits))
		if not wait_for(lambda: not self.alive() or can_connect(self.port)) \
				or not self.alive():
			self.stop()
			raise RuntimeError("webserv did not start on %d:\n%s"
				% (self.port, self.output()))
		return self

	def stop(self):
		if self.alive():
			self.proc.send_signal(signal.SIGINT)
		try:
			self.proc.wait(TIMEOUT)
		except subprocess.TimeoutExpired:
			self.proc.kill()
			self.proc.wait()
		if not self.log.closed:
			self.final_output = self.output()
			self.log.close()
		return self.proc.returncode

	def alive(self):
		return self.proc is not None and self.proc.poll() is None

	def output(self):
		if self.log.closed:
			return self.final_output
		self.log.seek(0)
		return self.log.read()

	def fd_count(self):
		return len(os.listdir("/proc/%d/fd" % self.proc.pid))

	def cpu_ticks(self):
		with open("/proc/%d/stat" % self.proc.pid) as f:
			fields = f.read().rsplit(")", 1)[1].split()
		return int(fields[11]) + int(fields[12])

	def children(self):
		"""(pid, state) of every child process, 'Z' for a zombie."""
		found = []
		for pid in filter(str.isdigit, os.listdir("/proc")):
			try:
				with open("/proc/%s/stat" % pid) as f:
					fields = f.read().rsplit(")", 1)[1].split()
			except OSError:
				continue
			if int(fields[1]) == self.proc.pid:
				found.append((int(pid), fields[0]))
		return found

	def __enter__(self):
		return self.start()

	def __exit__(self, *exc):
		self.stop()


class Response:
	def __init__(self, status, reason, headers, body):
		self.status = status
		self.reason = reason
		self.headers = headers
		self.body = body

	def header(self, name):
		return self.headers.get(name.lower())


def build(method="GET", target="/", host="x", headers=(), body=b"",
		version="HTTP/1.1"):
	lines = ["%s %s %s" % (method, target, version)]
	if host is not None:
		lines.append("Host: " + host)
	lines.extend(headers)
	if body and not any(h.lower().startswith("transfer-encoding") for h in headers):
		lines.append("Content-Length: %d" % len(body))
	return ("\r\n".join(lines) + "\r\n\r\n").encode() + body


def multipart(files, boundary="webservBoundary7MA4YWxk"):
	"""A multipart/form-data body, as a browser form or curl -F sends it.
	files: (field, filename, content) tuples. Returns (headers, body)."""
	body = b""
	for field, filename, content in files:
		body += (b"--%s\r\nContent-Disposition: form-data; name=\"%s\"; "
			b"filename=\"%s\"\r\nContent-Type: application/octet-stream\r\n\r\n"
			% (boundary.encode(), field.encode(), filename.encode())) + content + b"\r\n"
	body += b"--%s--\r\n" % boundary.encode()
	return ["Content-Type: multipart/form-data; boundary=" + boundary], body


def chunked(data, size=5):
	parts = [data[i:i + size] for i in range(0, len(data), size)]
	return b"".join(b"%x\r\n%s\r\n" % (len(p), p) for p in parts) + b"0\r\n\r\n"


class Client:
	"""One connection; keeps bytes that arrive past the current response."""

	def __init__(self, port, host="127.0.0.1", timeout=TIMEOUT):
		self.sock = socket.create_connection((host, port), timeout=timeout)
		self.buf = bytearray()

	def send(self, data):
		self.sock.sendall(data)

	def _fill(self):
		chunk = self.sock.recv(65536)
		if not chunk:
			raise EOFError("connection closed")
		self.buf += chunk

	def _take(self, size):
		while len(self.buf) < size:
			self._fill()
		data = bytes(self.buf[:size])
		del self.buf[:size]
		return data

	def read_response(self, head=False):
		while b"\r\n\r\n" not in self.buf:
			self._fill()
		end = self.buf.index(b"\r\n\r\n")
		lines = self.buf[:end].decode("latin-1").split("\r\n")
		del self.buf[:end + 4]
		match = re.fullmatch(r"HTTP/1\.1 (\d{3}) (.*)", lines[0])
		if not match:
			raise ValueError("bad status line: %r" % lines[0])
		headers = {}
		for line in lines[1:]:
			name, value = line.split(":", 1)
			headers[name.strip().lower()] = value.strip()
		length = 0 if head else int(headers.get("content-length", 0))
		return Response(int(match.group(1)), match.group(2), headers,
			self._take(length))

	def request(self, method="GET", target="/", **kwargs):
		self.send(build(method, target, **kwargs))
		return self.read_response(head=method == "HEAD")

	def closed_by_server(self, wait=0.3):
		if self.buf:
			return False
		self.sock.settimeout(wait)
		try:
			return self.sock.recv(1) == b""
		except socket.timeout:
			return False
		except ConnectionResetError:
			return True
		finally:
			self.sock.settimeout(TIMEOUT)

	def close(self):
		self.sock.close()

	def __enter__(self):
		return self

	def __exit__(self, *exc):
		self.close()


def fetch(port, method="GET", target="/", **kwargs):
	"""One request on a fresh connection."""
	with Client(port) as client:
		return client.request(method, target, **kwargs)


def exchange(port, data):
	"""Raw bytes in, one response out."""
	with Client(port) as client:
		client.send(data)
		return client.read_response()


class ServerCase(unittest.TestCase):
	"""One server for the whole class; every test checks it is still alive."""

	config = None
	port = None
	binary = BIN

	@classmethod
	def setUpClass(cls):
		cls.server = Server(cls.config, cls.port, binary=cls.binary).start()

	@classmethod
	def tearDownClass(cls):
		cls.server.stop()

	def tearDown(self):
		self.assertTrue(self.server.alive(), "server died:\n" + self.server.output())

	def assertAnswer(self, response, status):
		self.assertEqual(response.status, status)
		self.assertEqual(response.reason, REASONS[status])
		self.assertIsNotNone(response.header("date"))
		self.assertIsNotNone(response.header("server"))
		if status == 204:		# RFC 9110: no body, so no Content-Length either
			self.assertIsNone(response.header("content-length"))
			self.assertEqual(response.body, b"")
		else:
			self.assertEqual(int(response.header("content-length")), len(response.body))
