import os
import tempfile
import unittest

from common import Client, Server, ServerCase, build, chunked, fetch, wait_for

PORT = 8930
PHP = os.access("/usr/bin/php-cgi", os.X_OK)


def config_with_cgi_tester():
	"""cgi.conf plus the 42 cgi_tester, which needs an absolute path."""
	with open("tests/configs/valid/cgi.conf") as f:
		text = f.read()
	line = "cgi_ext .py /usr/bin/python3;"
	text = text.replace(line, line + "\n\t\tcgi_ext .bla %s/tests/cgi_tester;" % os.getcwd())
	conf = tempfile.NamedTemporaryFile("w", suffix=".conf", delete=False)
	conf.write(text)
	conf.close()
	return conf.name


def cgi(target, **kwargs):
	return fetch(PORT, target="/cgi-bin/" + target, **kwargs)


def post(target, body, headers=()):
	return fetch(PORT, "POST", "/cgi-bin/" + target, body=body, headers=list(headers))


def post_chunked(target, body):
	return post(target, chunked(body), ["Transfer-Encoding: chunked"])


class Cgi(ServerCase):
	port = PORT

	@classmethod
	def setUpClass(cls):
		cls.config = config_with_cgi_tester()
		cls.server = Server(cls.config, PORT).start()

	@classmethod
	def tearDownClass(cls):
		cls.server.stop()
		os.unlink(cls.config)

	def test_get_passes_query_path_info_and_headers(self):
		self.assertAnswer(cgi("echo.py"), 200)
		self.assertIn(b"QUERY_STRING=a=1&b=%20", cgi("echo.py?a=1&b=%20").body)
		self.assertIn(b"PATH_INFO=/x/y", cgi("echo.py/x/y").body)
		self.assertIn(b"HTTP_X_TEST=yes", cgi("echo.py", headers=["X-Test: yes"]).body)

	def test_runs_in_the_script_directory(self):
		self.assertIn(b"cwd=cgi", cgi("echo.py").body)

	def test_post_body_on_stdin(self):
		body = post("echo.py", b"name=ana").body
		self.assertIn(b"body=name=ana", body)
		self.assertIn(b"CONTENT_LENGTH=8", body)

	def test_chunked_body_is_dechunked(self):
		body = post_chunked("echo.py", b"sent in chunks").body
		self.assertIn(b"body=sent in chunks", body)
		self.assertIn(b"CONTENT_LENGTH=14", body)

	def test_script_errors_get_their_code(self):
		self.assertAnswer(cgi("bad.py"), 502)
		self.assertAnswer(cgi("redirect.py"), 302)
		self.assertAnswer(cgi("missing.py"), 404)
		self.assertAnswer(cgi("dir.py"), 403)

	def test_42_cgi_tester(self):
		self.assertAnswer(cgi("youpi.bla"), 200)
		self.assertIn(b"HELLO TESTER", post("youpi.bla", b"hello tester").body)
		# no such file: cgi_tester answers anyway, as the 42 tester expects
		self.assertIn(b"HELLO TESTER", post("youpla.bla", b"hello tester").body)

	def test_300_kb_through_both_pipes(self):
		data = os.urandom(300000)
		self.assertEqual(post("cat.py", data).body, data)

	def test_no_script_left_running_or_zombie(self):
		cgi("echo.py")
		self.assertTrue(wait_for(lambda: self.server.children() == []),
			self.server.children())


@unittest.skipUnless(PHP, "/usr/bin/php-cgi not installed")
class Php(ServerCase):
	"""Bonus: a second CGI next to Python."""

	config = "tests/configs/valid/cgi.conf"
	port = PORT

	def test_get_query_and_path_info(self):
		self.assertIn(b"get.name=ana b", cgi("info.php?name=ana%20b").body)
		self.assertIn(b"path_info=/x/y", cgi("info.php/x/y").body)

	def test_form_post_plain_and_chunked(self):
		self.assertIn(b"post.name=bob", post("info.php", b"name=bob",
			["Content-Type: application/x-www-form-urlencoded"]).body)
		self.assertIn(b"post.name=chunky", post("info.php", chunked(b"name=chunky"),
			["Transfer-Encoding: chunked",
			"Content-Type: application/x-www-form-urlencoded"]).body)

	def test_status_and_location_from_the_script(self):
		self.assertEqual(cgi("info.php?status=404").status, 404)
		response = cgi("info.php?go=/elsewhere")
		self.assertEqual(response.status, 302)
		self.assertEqual(response.header("location"), "/elsewhere")

	def test_fatal_error_is_500(self):
		self.assertAnswer(cgi("fatal.php"), 500)

	def test_python_then_php_on_one_connection(self):
		with Client(PORT) as client:
			self.assertEqual(client.request(target="/cgi-bin/echo.py").status, 200)
			self.assertEqual(client.request(target="/cgi-bin/info.php").status, 200)
