import os
import re
import unittest

from common import ServerCase, fetch

PORT = 8940
BONUS = "./webserv_bonus"
COOKIE = re.compile(r"sid=([0-9a-f]{32}); Path=/; HttpOnly; SameSite=Lax")


def run(query="", sid=None):
	headers = ["Cookie: sid=" + sid] if sid else []
	return fetch(PORT, target="/cgi-bin/session.py" + query, headers=headers)


@unittest.skipUnless(os.access(BONUS, os.X_OK), "no ./webserv_bonus: make bonus")
class Sessions(ServerCase):
	"""tests/cgi/session.py through the bonus binary: ?set=k=v, ?destroy=1."""

	config = "tests/configs/valid/session.conf"
	port = PORT
	binary = BONUS

	def new_session(self, query):
		response = run(query)
		self.assertAnswer(response, 200)
		match = COOKIE.fullmatch(response.header("set-cookie") or "")
		self.assertIsNotNone(match, response.header("set-cookie"))
		return match.group(1)

	def test_no_session_until_a_value_is_stored(self):
		response = run()
		self.assertAnswer(response, 200)
		self.assertIsNone(response.header("set-cookie"))
		self.assertIn(b"SESSION_ID=\n", response.body)

	def test_values_come_back_with_the_cookie(self):
		sid = self.new_session("?set=user=ana&set=visits=1")
		later = run(sid=sid)
		self.assertIn(b"SESSION_ID=%s\n" % sid.encode(), later.body)
		self.assertIn(b"SESSION_USER=ana\n", later.body)
		self.assertIn(b"SESSION_VISITS=1\n", later.body)
		self.assertIsNone(later.header("set-cookie"))

	def test_session_lines_never_reach_the_browser(self):
		response = run("?set=user=ana&destroy=1")
		self.assertIsNone(response.header("x-session-set"))
		self.assertIsNone(response.header("x-session-destroy"))

	def test_each_client_has_its_own_session(self):
		one = self.new_session("?set=user=one")
		two = self.new_session("?set=user=two")
		self.assertNotEqual(one, two)
		self.assertIn(b"SESSION_USER=one\n", run(sid=one).body)
		self.assertIn(b"SESSION_USER=two\n", run(sid=two).body)

	def test_unknown_id_is_never_adopted(self):
		forged = "0" * 32
		self.assertIn(b"SESSION_ID=\n", run(sid=forged).body)
		self.assertNotEqual(self.new_session("?set=user=x"), forged)

	def test_destroy_forgets_and_clears_the_cookie(self):
		sid = self.new_session("?set=user=ana")
		gone = run("?destroy=1", sid)
		self.assertAnswer(gone, 200)
		self.assertIn("Max-Age=0", gone.header("set-cookie"))
		self.assertIn(b"SESSION_ID=\n", run(sid=sid).body)

	def test_files_never_get_a_cookie(self):
		response = fetch(PORT, target="/index.html", headers=["Cookie: sid=" + "0" * 32])
		self.assertAnswer(response, 200)
		self.assertIsNone(response.header("set-cookie"))
