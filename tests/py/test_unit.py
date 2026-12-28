import glob
import os
import shlex
import subprocess
import tempfile
import unittest
from concurrent.futures import ThreadPoolExecutor

SOURCES = sorted(glob.glob("src/config/*.cpp") + glob.glob("src/net/*.cpp")
	+ glob.glob("src/http/*.cpp") + glob.glob("src/bonus/*.cpp"))
TESTS = sorted(glob.glob("tests/unit/*.cpp"))
FLAGS = shlex.split(os.environ.get("UNIT_CXXFLAGS", "-Wall -Wextra -Werror -std=c++98"))


def compile_object(source, out_dir):
	obj = os.path.join(out_dir, source.replace("/", "_") + ".o")
	result = subprocess.run(["c++", *FLAGS, "-Iinclude", "-c", source, "-o", obj],
		capture_output=True, text=True)
	return obj, result


def link(objects, binary):
	return subprocess.run(["c++", *FLAGS, *objects, "-o", binary],
		capture_output=True, text=True)


def run(binary):
	"""Output goes to a file, not a pipe: an orphaned script holding the
	pipe (loop.cpp's 'detach' job) would block until it exits."""
	with tempfile.TemporaryFile("w+", errors="replace") as out:
		code = subprocess.run([binary], stdout=out, stderr=subprocess.STDOUT,
			timeout=120).returncode
		out.seek(0)
		return code, out.read()


def failures(output):
	return [line for line in output.splitlines() if line.startswith("KO")]


class UnitTests(unittest.TestCase):
	"""tests/unit/*.cpp: each source is compiled once, each test linked against all."""

	@classmethod
	def setUpClass(cls):
		cls.build = tempfile.TemporaryDirectory()
		with ThreadPoolExecutor(os.cpu_count()) as pool:
			built = list(pool.map(lambda s: compile_object(s, cls.build.name),
				SOURCES + TESTS))
		errors = [r.stderr for _, r in built if r.returncode != 0]
		if errors:
			cls.build.cleanup()
			raise RuntimeError("compilation failed:\n" + "\n".join(errors))
		cls.objects = {source: obj for source, (obj, _) in zip(SOURCES + TESTS, built)}

	@classmethod
	def tearDownClass(cls):
		cls.build.cleanup()

	def test_unit_programs_pass(self):
		shared = [self.objects[source] for source in SOURCES]
		for test in TESTS:
			with self.subTest(os.path.basename(test)):
				binary = os.path.join(self.build.name, os.path.basename(test)[:-4])
				linked = link([self.objects[test], *shared], binary)
				self.assertEqual(linked.returncode, 0, linked.stderr)
				code, output = run(binary)
				self.assertEqual(failures(output), [])
				self.assertEqual(code, 0, output[-2000:])
