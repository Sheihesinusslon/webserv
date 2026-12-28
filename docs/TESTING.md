# Testing

```sh
make test                                   # build webserv and webserv_bonus, then run everything
python3 tests/run_tests.py                  # the same, without the build
python3 tests/run_tests.py -k test_http     # one module, class or test (substring)
python3 tests/run_tests.py -f               # stop at the first failure
```

Python 3 and its standard library only (`unittest`, `socket`, `subprocess`); Linux only
(`/proc`, `ss`). The runner exits 1 if anything fails.

Two layers:

- **C++ unit tests** (`tests/unit/*.cpp`): one module at a time, no binary: parser,
  routing, config, the loop with a stand-in handler. Each module's document lists its
  own.
- **The Python suite** (`tests/py/*.py`): the real binary on a real config, through raw
  sockets. It checks that the right status line and body reach the client, that the
  connection closes when it should, and that the server is still alive afterwards.

---

## The Python modules

| file | checks |
|---|---|
| `test_config.py` | arguments, `-t` / `-T`, every config in `tests/configs/` (valid, invalid, warn) and its messages |
| `test_server.py` | bind, `SIGINT` -> exit 0, port taken -> exit 1, wildcard + specific address, and `config/default.conf`, the evaluation's config: its three ports, files, autoindex, 301, redirect, custom 404 and 405, an upload fetched back and deleted, 413, the Python and PHP demos |
| `test_http.py` | bad requests (each its code, connection closed, server alive), error pages, `Allow`, virtual hosts by `Host`, body limits, pipelining, a request byte by byte, HTTP/1.0, forty clients at once with the fd count back afterwards |
| `test_upload.py` | multipart and raw bodies stored intact, chunked, a taken name renamed, `../` dropped, 413 stores nothing; DELETE 204, 404, a folder 403 |
| `test_cgi.py` | `tests/cgi/` scripts and `tests/cgi_tester`: environment, plain and chunked bodies, 300 KB both ways, error codes, no child left; PHP when `/usr/bin/php-cgi` exists |
| `test_session.py` | `./webserv_bonus`: no session until a value is stored, values back with the cookie, one session per client, unknown id not adopted, destroy, no cookie on files |
| `test_resources.py` | a 64 MB memory cap (skipped under sanitizers), 16 fds |
| `test_unit.py` | compiles `src/{config,net,http,bonus}/*.cpp` once, links each `tests/unit/*.cpp` against it and runs it: a `KO` line or a non-zero exit fails |

`common.py` holds the helpers: `Server` (start, stop with SIGINT, its children and fds),
`Client`, `fetch`, `exchange`, `build`, `chunked`, `multipart`, and `ServerCase`. A
`ServerCase` runs one server per test class and checks after every test that it is still
running, so a crash fails the test that caused it. `assertAnswer` checks the status, the
reason phrase, `Date`, `Server` and that `Content-Length` matches the body.

`UNIT_CXXFLAGS` overrides the unit tests' compiler flags; CI adds the sanitizers.

**Adding a test**: a `test_...` method in the class that already runs the right config,
or a new `ServerCase` subclass with `config` and `port`. Each config has its own ports:
check `grep -rh listen tests/configs config` before picking one. Checks of what the
evaluator will see go in `test_server.py`'s `DefaultConf`.

**Not covered here**: 408, 504 and the lingering close (the clocks are 30 s; `loop.cpp`
checks them with shortened clocks), and the long runs below.

---

## The 42 tester

```sh
make && python3 tests/run_tester.py     # about 6 minutes; exit 0 when the tester passes
```

`run_tester.py` starts `./webserv` on `tests/configs/tester.conf`, adds the
`cgi_ext .bla <repo>/tests/cgi_tester` line (an interpreter must be an absolute path),
answers the tester's prompts and prints its output. `tests/YoupiBanane/` is the tree the
tester asks for. Use a normal build: the tester sends 100 MB bodies, very slow under the
sanitizers.

---

## CI

`.github/workflows/ci.yml`, on every pull request to `main`: both binaries built with ASan and
UBSan, `run_tests.py`, any sanitizer report fails the job; cppcheck; `make fclean`
leaves nothing behind.

`.github/workflows/heavy.yml`, by hand from the Actions tab (*Run workflow*):

| job | what | takes |
|---|---|---|
| 42 tester | `tests/run_tester.py` | 7 min |
| siege | `.github/scripts/stress.py siege`: 25 and 255 clients, keep-alive, CGI, uploads and a refused 2 MB body; availability >= 99.5 %, fds back, no child left, memory flat | 2 min |
| valgrind | `.github/scripts/stress.py valgrind`: memcheck with `--track-fds` under load, then SIGINT: exit 0, no error, no leak, no fd left | 1 min |

The stress script runs locally too, with siege and valgrind installed:
`python3 .github/scripts/stress.py siege`. It removes the files its uploads add.
