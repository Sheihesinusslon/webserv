import os
import resource
import socket
import time
import unittest

from common import Server, build, fetch, webserv

MEMORY_CAP = {resource.RLIMIT_AS: 64 * 1024 * 1024}
FD_CAP = {resource.RLIMIT_NOFILE: 16}


def starts_under_memory_cap():
	"""A sanitizer build cannot: ASan reserves far more than the cap."""
	env = dict(os.environ, ASAN_OPTIONS="")
	return webserv("-t", "tests/configs/valid/oom.conf", env=env,
		limits=MEMORY_CAP).returncode == 0


def send_300_mb(port):
	sock = socket.create_connection(("127.0.0.1", port), timeout=20)
	try:
		sock.sendall(build("POST", headers=["Content-Length: 314572800"]))
		zeros = bytes(1024 * 1024)
		for _ in range(300):
			sock.sendall(zeros)
	except OSError:
		pass
	finally:
		sock.close()


class OutOfMemory(unittest.TestCase):
	def test_bad_alloc_drops_the_client_and_keeps_serving(self):
		if not starts_under_memory_cap():
			self.skipTest("the binary cannot start under a memory cap (sanitizer build)")
		server = Server("tests/configs/valid/oom.conf", 8720, limits=MEMORY_CAP).start()
		try:
			send_300_mb(8720)
			self.assertEqual(fetch(8720).status, 200)
			self.assertTrue(server.alive())
		finally:
			self.assertEqual(server.stop(), 0)
		self.assertIn("bad_alloc", server.output())


class OutOfFds(unittest.TestCase):
	"""16 fds: about ten clients fit, the other ten wait in the backlog."""

	def test_no_busy_loop_and_serves_again_once_fds_free(self):
		with Server("tests/configs/valid/bind.conf", 8700, limits=FD_CAP) as server:
			clients = [socket.create_connection(("127.0.0.1", 8700)) for _ in range(20)]
			time.sleep(0.5)
			before = server.cpu_ticks()
			time.sleep(1)
			self.assertLess(server.cpu_ticks() - before, 20)
			for client in clients:
				client.close()
			self.assertEqual(fetch(8700).status, 200)
			self.assertTrue(server.alive())
