import functools
import glob
import unittest

from common import webserv

VALID = sorted(glob.glob("tests/configs/valid/*.conf"))
INVALID = sorted(glob.glob("tests/configs/invalid/*.conf"))
WARN = sorted(glob.glob("tests/configs/warn/*.conf"))

ERRORS = [
	("listen_unresolvable", "host not found in listen 'my_host.local:8500'"),
	("listen_alias_collision", "two server blocks without 'server_name' on listener 127.0.0.1:8310"),
	("unknown_server_directive", "line 3:"),
	("unknown_server_directive", "autoindeks"),
	("missing_semicolon", "line 2:"),
	("missing_semicolon", "'listen' expects 1"),
	("bad_method", "PATCH"),
	("no_listen", "no 'listen'"),
	("duplicate_location", "duplicate location '/a'"),
	("cgi_relative_interpreter", "cgi interpreter must be an absolute path, got 'python3'"),
	("return_not_redirect", "invalid redirect code '200'"),
	("duplicate_server_name", "duplicate server_name 'shop.test' on listener 0.0.0.0:8300"),
	("two_default_servers", "two server blocks without 'server_name' on listener 0.0.0.0:8301"),
	("bad_listen_host", "invalid listen value"),
	("bad_listen_host_port", "invalid listen value"),
]

WARNINGS = [
	("root_missing", "server 0.0.0.0:8601: root 'tests/configs/no_such_dir' not found"),
	("root_not_dir", "root 'tests/configs/valid/minimal.conf' is not a directory"),
	("location_root_missing", "location /kapouet: root 'tests/configs/no_such_dir' not found"),
	("error_page_missing", "error_page 404 'tests/configs/no_such_page.html' not found"),
	("error_page_dir", "error_page 500 'tests/configs' is not a regular file"),
	("upload_store_missing", "location /uploads: upload_store 'tests/configs/no_such_dir' not found"),
	("cgi_missing", "cgi_ext .py '/no/such/python3' not found"),
	("cgi_not_executable", "cgi_ext .py '/etc/hosts' is not executable"),
]


@functools.lru_cache(maxsize=None)
def check(config):
	return webserv("-t", config)


class Arguments(unittest.TestCase):
	def test_exit_codes(self):
		cases = [
			(["-t"], 0),
			(["-t", "config/default.conf"], 0),
			(["a", "b"], 1),
			(["-x"], 1),
			(["-t", "-t"], 1),
			(["-t", "config/does_not_exist.conf"], 1),
			(["-t", "config"], 1),
			(["-t", "-T"], 1),
			(["-T", "tests/configs/invalid/bad_port.conf"], 1),
		]
		for args, code in cases:
			with self.subTest(args=args):
				self.assertEqual(webserv(*args).returncode, code)

	def test_t_reports_success_on_stderr_only(self):
		result = check("config/default.conf")
		self.assertIn("test is successful", result.stderr)
		self.assertEqual(result.stdout, "")

	def test_T_dumps_the_config_and_reports_success(self):
		result = webserv("-T", "config/default.conf")
		self.assertIn("server[0] listen", result.stdout + result.stderr)
		self.assertIn("test is successful", result.stdout + result.stderr)


class ConfigFiles(unittest.TestCase):
	def test_valid_configs_are_accepted(self):
		for config in VALID:
			with self.subTest(config):
				result = check(config)
				self.assertEqual(result.returncode, 0, result.stderr)

	def test_invalid_configs_are_rejected(self):
		for config in INVALID:
			with self.subTest(config):
				self.assertEqual(check(config).returncode, 1)

	def test_errors_name_the_line_and_the_cause(self):
		for name, message in ERRORS:
			with self.subTest(name, message=message):
				self.assertIn(message, check("tests/configs/invalid/%s.conf" % name).stderr)


class PathWarnings(unittest.TestCase):
	def test_bad_paths_warn_on_stderr_but_load(self):
		for config in WARN:
			with self.subTest(config):
				result = check(config)
				self.assertEqual(result.returncode, 0)
				self.assertIn("warning:", result.stderr)
				self.assertEqual(result.stdout, "")

	def test_warnings_name_the_path(self):
		for name, message in WARNINGS:
			with self.subTest(name):
				self.assertIn(message, check("tests/configs/warn/%s.conf" % name).stderr)

	def test_existing_paths_give_no_warning(self):
		self.assertNotIn("warning:", check("tests/configs/valid/paths_exist.conf").stderr)
