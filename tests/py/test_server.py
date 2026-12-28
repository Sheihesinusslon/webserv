import os
import unittest

from common import (Client, Server, ServerCase, fetch, listening, multipart,
	wait_for, webserv)

PHP = os.access("/usr/bin/php-cgi", os.X_OK)


class StartAndStop(unittest.TestCase):
	def test_binds_answers_and_exits_0_on_sigint(self):
		server = Server("tests/configs/valid/bind.conf", 8700).start()
		try:
			self.assertIn("0.0.0.0:8700", listening())
			self.assertIn("127.0.0.1:8701", listening())
			self.assertNotIn("0.0.0.0:8701", listening())
			self.assertEqual(fetch(8700).status, 200)
			self.assertEqual(fetch(8701).status, 200)
		finally:
			self.assertEqual(server.stop(), 0)
		self.assertNotIn("0.0.0.0:8700", listening())
		self.assertIn("listening on 0.0.0.0:8700", server.output())

	def test_second_instance_on_the_same_ports_exits_1(self):
		with Server("tests/configs/valid/bind.conf", 8700):
			result = webserv("tests/configs/valid/bind.conf")
		self.assertEqual(result.returncode, 1)
		self.assertIn("cannot bind: Address already in use", result.stdout + result.stderr)

	def test_wildcard_and_specific_address_share_one_socket(self):
		with Server("tests/configs/valid/listen_overlap.conf", 8710):
			self.assertIn("0.0.0.0:8710", listening())
			self.assertNotIn("127.0.0.1:8710", listening())
			self.assertEqual(fetch(8710, host="b.test").status, 200)


class KeepAlive(ServerCase):
	config = "tests/configs/valid/bind.conf"
	port = 8700

	def test_two_requests_on_one_connection(self):
		with Client(8700) as client:
			self.assertAnswer(client.request(), 200)
			self.assertAnswer(client.request(), 200)
			self.assertFalse(client.closed_by_server())


class DefaultConf(ServerCase):
	"""config/default.conf is what the evaluator starts: it must keep working."""

	config = "config/default.conf"
	port = 8081

	def test_three_ports_answer_8080_on_loopback_only(self):
		self.assertIn("127.0.0.1:8080", listening())
		for port in (8080, 8081, 8082):
			with self.subTest(port=port):
				self.assertAnswer(fetch(port), 200)

	def test_old_site_redirects_home(self):
		response = fetch(8081, target="/old-site")
		self.assertAnswer(response, 301)
		self.assertEqual(response.header("location"), "/")

	def test_delete_on_root_is_405_with_custom_page(self):
		response = fetch(8081, "DELETE")
		self.assertAnswer(response, 405)
		self.assertIn(b"webserv custom error page", response.body)

	def test_get_serves_the_site(self):
		response = fetch(8081)
		self.assertAnswer(response, 200)
		self.assertEqual(response.header("content-type"), "text/html")
		with open("www/site/index.html", "rb") as page:
			self.assertEqual(response.body, page.read())
		response = fetch(8081, target="/style.css")
		self.assertAnswer(response, 200)
		self.assertEqual(response.header("content-type"), "text/css")

	def test_get_folder_without_slash_redirects(self):
		response = fetch(8081, target="/gallery")
		self.assertAnswer(response, 301)
		self.assertEqual(response.header("location"), "/gallery/")

	def test_autoindex_lists_a_folder_and_its_links_work(self):
		response = fetch(8081, target="/assets/gallery/")
		self.assertAnswer(response, 200)
		self.assertEqual(response.header("content-type"), "text/html")
		self.assertIn(b"<title>Index of /assets/gallery/</title>", response.body)
		self.assertIn(b'<a href="../">../</a>', response.body)
		self.assertIn(b'<a href="one.txt">one.txt</a>', response.body)
		self.assertAnswer(fetch(8081, target="/assets/gallery/one.txt"), 200)

	def test_folder_without_autoindex_is_404(self):
		self.assertAnswer(fetch(8081, target="/gallery/"), 404)

	def test_get_missing_file_is_404_with_custom_page(self):
		response = fetch(8081, target="/missing")
		self.assertAnswer(response, 404)
		with open("www/errors/404.html", "rb") as page:
			self.assertEqual(response.body, page.read())

	def test_upload_get_delete_round_trip(self):
		data = os.urandom(5000)
		headers, body = multipart([("file", "py-roundtrip.bin", data)])
		created = fetch(8081, "POST", "/uploads", headers=headers, body=body)
		self.assertAnswer(created, 201)
		url = created.header("location")		# a suffix if the name is taken
		self.assertTrue(url.startswith("/uploads/py-roundtrip"), url)
		try:
			served = fetch(8081, target=url)
			self.assertAnswer(served, 200)
			self.assertEqual(served.body, data)
		finally:
			self.assertAnswer(fetch(8081, "DELETE", url), 204)
		self.assertAnswer(fetch(8081, target=url), 404)

	def test_upload_over_10_mb_is_413(self):
		with Client(8081) as client:
			client.send(b"POST /uploads HTTP/1.1\r\nHost: x\r\n"
				b"Content-Length: 10485761\r\n\r\n")
			self.assertAnswer(client.read_response(), 413)

	def test_python_cgi_demo(self):
		response = fetch(8081, target="/cgi-bin/hello.py?name=eval")
		self.assertAnswer(response, 200)
		self.assertIn(b"Hello, eval, from Python", response.body)

	@unittest.skipUnless(PHP, "/usr/bin/php-cgi not installed")
	def test_php_cgi_demo(self):
		self.assertAnswer(fetch(8081, target="/cgi-bin/hello.php"), 200)
