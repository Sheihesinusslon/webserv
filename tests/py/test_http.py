import os
import shutil
import threading

from common import Client, ServerCase, build, chunked, exchange, fetch, wait_for

PORT = 8950
STORE = "/tmp/webserv_http_store"	# upload_store in http.conf


def setUpModule():
	shutil.rmtree(STORE, ignore_errors=True)
	os.mkdir(STORE)


def tearDownModule():
	shutil.rmtree(STORE, ignore_errors=True)


def stored(name):
	with open(os.path.join(STORE, name), "rb") as f:
		return f.read()

BAD_REQUESTS = [
	("unknown method", b"FOO / HTTP/1.1\r\nHost: x\r\n\r\n", 501),
	("HTTP/2.0", b"GET / HTTP/2.0\r\nHost: x\r\n\r\n", 505),
	("not HTTP", b"hello\r\n\r\n", 400),
	("HTTP/1.1 without Host", b"GET / HTTP/1.1\r\n\r\n", 400),
	("two Host headers", b"GET / HTTP/1.1\r\nHost: x\r\nHost: y\r\n\r\n", 400),
	("header without colon", b"GET / HTTP/1.1\r\nHost: x\r\nbroken\r\n\r\n", 400),
	("space before colon", b"GET / HTTP/1.1\r\nHost : x\r\n\r\n", 400),
	("request line over 8 KB", build(target="/" + "a" * 9000), 414),
	("headers over 8 KB", build(headers=["X-Pad: " + "a" * 9000]), 431),
	("negative Content-Length", b"POST / HTTP/1.1\r\nHost: x\r\nContent-Length: -1\r\n\r\n", 400),
	("two Content-Length", build("POST", headers=["Content-Length: 3", "Content-Length: 4"]), 400),
	("Content-Length and chunked", build("POST", headers=["Content-Length: 3",
		"Transfer-Encoding: chunked"], body=b"3\r\nabc\r\n0\r\n\r\n"), 400),
	("chunk size not hex", build("POST", headers=["Transfer-Encoding: chunked"],
		body=b"zz\r\nabc\r\n0\r\n\r\n"), 400),
	("unknown Transfer-Encoding", build("POST", headers=["Transfer-Encoding: gzip"]), 501),
]

BAD_TARGETS = [
	("climbs above the root", "/../etc/passwd"),
	("bad percent-encoding", "/%zz"),
	("encoded NUL byte", "/a%00b"),
]


class BadInput(ServerCase):
	"""The evaluator's 'UNKNOWN requests should not crash': right code, server lives."""

	config = "tests/configs/valid/http.conf"
	port = PORT

	def test_broken_requests_get_their_code_and_close(self):
		for name, data, status in BAD_REQUESTS:
			with self.subTest(name), Client(PORT) as client:
				client.send(data)
				self.assertAnswer(client.read_response(), status)
				self.assertTrue(client.closed_by_server())

	def test_bad_targets_get_400_and_keep_the_connection(self):
		for name, target in BAD_TARGETS:
			with self.subTest(name), Client(PORT) as client:
				self.assertAnswer(client.request(target=target), 400)
				self.assertAnswer(client.request(), 200)

	def test_client_leaving_mid_request_does_not_hurt(self):
		for data in (b"GET / HTT", build("POST", body=b"x" * 50)[:-20]):
			with Client(PORT) as client:
				client.send(data)
		self.assertAnswer(fetch(PORT), 200)


class Routing(ServerCase):
	config = "tests/configs/valid/http.conf"
	port = PORT

	def test_method_not_allowed_uses_custom_page_and_allow(self):
		response = fetch(PORT, "DELETE")
		self.assertAnswer(response, 405)
		self.assertEqual(response.header("allow"), "GET, POST")
		with open("www/errors/405.html", "rb") as page:
			self.assertEqual(response.body, page.read())

	def test_default_error_page_when_none_configured(self):
		response = fetch(PORT, "DELETE", "/api", host="second.test")
		self.assertAnswer(response, 405)
		self.assertEqual(response.header("allow"), "GET")
		self.assertIn(b"<h1>405 Method Not Allowed</h1>", response.body)
		self.assertEqual(response.header("content-type"), "text/html")

	def test_redirect_carries_location(self):
		response = fetch(PORT, target="/old")
		self.assertAnswer(response, 301)
		self.assertEqual(response.header("location"), "/new")

	def test_unmatched_location_is_404(self):
		self.assertAnswer(fetch(PORT, target="/nothing", host="second.test"), 404)

	def test_host_header_picks_the_server(self):
		self.assertAnswer(fetch(PORT, host="site.test"), 200)
		self.assertAnswer(fetch(PORT, host="second.test"), 404)
		self.assertAnswer(fetch(PORT, host="SECOND.TEST:8950"), 404)
		self.assertAnswer(fetch(PORT, host="nobody.test"), 200)

	def test_body_limit_comes_from_the_location(self):
		self.assertAnswer(fetch(PORT, "POST", "/upload/limit.txt", body=b"a" * 1000), 201)
		self.assertAnswer(fetch(PORT, "POST", "/upload/limit.txt", body=b"a" * 1001), 413)
		self.assertAnswer(fetch(PORT, "POST", "/root.txt", body=b"a" * 100), 201)
		self.assertAnswer(fetch(PORT, "POST", "/root.txt", body=b"a" * 101), 413)
		self.assertEqual(stored("limit.txt"), b"a" * 1000)
		self.assertEqual(stored("root.txt"), b"a" * 100)

	def test_413_comes_before_the_body_is_sent(self):
		with Client(PORT) as client:
			client.send(build("POST", headers=["Content-Length: 1000000"]))
			self.assertAnswer(client.read_response(), 413)
			self.assertTrue(client.closed_by_server())

	def test_chunked_body_over_the_limit_is_413(self):
		data = build("POST", headers=["Transfer-Encoding: chunked"],
			body=chunked(b"a" * 150, 50))
		self.assertAnswer(exchange(PORT, data), 413)


class Connections(ServerCase):
	config = "tests/configs/valid/http.conf"
	port = PORT

	def test_pipelined_requests_answered_in_order(self):
		with Client(PORT) as client:
			client.send(build() + build(target="/old") + build("DELETE"))
			statuses = [client.read_response().status for _ in range(3)]
			self.assertEqual(statuses, [200, 301, 405])
			self.assertAnswer(client.request(), 200)

	def test_request_sent_one_byte_at_a_time(self):
		with Client(PORT) as client:
			for byte in build("POST", "/upload/bytes.txt", body=b"hello"):
				client.send(bytes([byte]))
			self.assertAnswer(client.read_response(), 201)
		self.assertEqual(stored("bytes.txt"), b"hello")

	def test_bare_lf_line_endings_as_nc_sends_them(self):
		with Client(PORT) as client:
			client.send(b"GET / HTTP/1.1\nHost: x\n\n")
			self.assertAnswer(client.read_response(), 200)
			client.send(b"POST /upload/lf.txt HTTP/1.1\nHost: x\nContent-Length: 2\n\nhi")
			self.assertAnswer(client.read_response(), 201)
		self.assertEqual(stored("lf.txt"), b"hi")

	def test_head_gets_405_without_a_body(self):
		with Client(PORT) as client:
			head = client.request("HEAD")
			self.assertEqual(head.status, 405)
			self.assertGreater(int(head.header("content-length")), 0)
			self.assertAnswer(client.request(), 200)

	def test_http10_closes_unless_keep_alive(self):
		with Client(PORT) as client:
			response = client.request(version="HTTP/1.0", host=None)
			self.assertEqual(response.header("connection"), "close")
			self.assertTrue(client.closed_by_server())
		with Client(PORT) as client:
			response = client.request(version="HTTP/1.0", headers=["Connection: keep-alive"])
			self.assertEqual(response.header("connection"), "keep-alive")
			self.assertAnswer(client.request(version="HTTP/1.0", headers=["Connection: keep-alive"]), 200)

	def test_connection_close_is_honoured(self):
		with Client(PORT) as client:
			response = client.request(headers=["Connection: close"])
			self.assertEqual(response.header("connection"), "close")
			self.assertTrue(client.closed_by_server())

	def test_many_clients_at_once_all_served_none_left_open(self):
		fds_before = self.server.fd_count()
		statuses = []

		def client_session():
			with Client(PORT) as client:
				for _ in range(25):
					statuses.append(client.request().status)

		threads = [threading.Thread(target=client_session) for _ in range(40)]
		for thread in threads:
			thread.start()
		for thread in threads:
			thread.join()
		self.assertEqual(statuses, [200] * 1000)
		self.assertTrue(wait_for(lambda: self.server.fd_count() == fds_before))

