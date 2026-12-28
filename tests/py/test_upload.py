import os
import shutil
import tempfile

from common import Client, Server, ServerCase, build, chunked, fetch, multipart

PORT = 8941
LIMIT = 300000

CONFIG = """
server {
	listen %(port)d;
	location /uploads {
		root %(store)s;
		allow_methods GET POST DELETE;
		upload_store %(store)s;
		client_max_body_size %(limit)d;
	}
	location /readonly {
		root %(store)s;
		allow_methods GET;
	}
}
"""


class Uploads(ServerCase):
	"""POST stores, GET serves back, DELETE removes: through the real binary."""

	port = PORT

	@classmethod
	def setUpClass(cls):
		cls.tmp = tempfile.mkdtemp(prefix="webserv_up.")
		cls.store = os.path.join(cls.tmp, "store")
		os.mkdir(cls.store)
		cls.config = os.path.join(cls.tmp, "up.conf")
		with open(cls.config, "w") as f:
			f.write(CONFIG % {"port": PORT, "store": cls.store, "limit": LIMIT})
		cls.server = Server(cls.config, PORT).start()

	@classmethod
	def tearDownClass(cls):
		cls.server.stop()
		shutil.rmtree(cls.tmp)

	def setUp(self):
		for name in os.listdir(self.store):
			os.remove(os.path.join(self.store, name))

	def stored(self, name):
		with open(os.path.join(self.store, name), "rb") as f:
			return f.read()

	def exists(self, name):
		return os.path.exists(os.path.join(self.store, name))

	def post_form(self, filename, content, target="/uploads"):
		headers, body = multipart([("f", filename, content)])
		return fetch(PORT, "POST", target, headers=headers, body=body)

	def test_multipart_file_stored_intact_with_location(self):
		data = os.urandom(200000)
		response = self.post_form("photo.bin", data)
		self.assertAnswer(response, 201)
		self.assertEqual(response.header("location"), "/uploads/photo.bin")
		self.assertEqual(self.stored("photo.bin"), data)

	def test_same_name_again_is_renamed_not_overwritten(self):
		self.post_form("photo.bin", b"first")
		response = self.post_form("photo.bin", b"second")
		self.assertAnswer(response, 201)
		self.assertEqual(response.header("location"), "/uploads/photo-1.bin")
		self.assertEqual(self.stored("photo.bin"), b"first")

	def test_raw_body_named_by_the_url(self):
		data = os.urandom(200000)
		response = fetch(PORT, "POST", "/uploads/raw.bin", body=data)
		self.assertAnswer(response, 201)
		self.assertEqual(response.header("location"), "/uploads/raw.bin")
		self.assertEqual(self.stored("raw.bin"), data)

	def test_chunked_body_is_dechunked(self):
		response = fetch(PORT, "POST", "/uploads/chunked.txt",
			headers=["Transfer-Encoding: chunked"], body=chunked(b"sent in chunks"))
		self.assertAnswer(response, 201)
		self.assertEqual(self.stored("chunked.txt"), b"sent in chunks")

	def test_path_in_filename_is_dropped(self):
		response = self.post_form("../../evil.txt", b"x")
		self.assertAnswer(response, 201)
		self.assertEqual(response.header("location"), "/uploads/evil.txt")
		self.assertFalse(os.path.exists(os.path.join(self.tmp, "evil.txt")))

	def test_over_the_limit_is_413_and_nothing_stored(self):
		with Client(PORT) as client:
			client.send(build("POST", "/uploads/big",
				headers=["Content-Length: %d" % (LIMIT + 1)]))
			self.assertAnswer(client.read_response(), 413)
		self.assertFalse(self.exists("big"))

	def test_delete_removes_an_uploaded_file(self):
		self.post_form("photo.bin", b"data")
		self.assertAnswer(fetch(PORT, "DELETE", "/uploads/photo.bin"), 204)
		self.assertFalse(self.exists("photo.bin"))
		self.assertAnswer(fetch(PORT, target="/uploads/photo.bin"), 404)
		self.assertAnswer(fetch(PORT, "DELETE", "/uploads/photo.bin"), 404)

	def test_delete_refuses_the_store_folder(self):
		self.assertAnswer(fetch(PORT, "DELETE", "/uploads/"), 403)
		self.assertTrue(os.path.isdir(self.store))

	def test_delete_not_allowed_is_405_and_file_kept(self):
		fetch(PORT, "POST", "/uploads/raw.bin", body=b"keep me")
		response = fetch(PORT, "DELETE", "/readonly/raw.bin")
		self.assertAnswer(response, 405)
		self.assertEqual(response.header("allow"), "GET")
		self.assertEqual(self.stored("raw.bin"), b"keep me")
