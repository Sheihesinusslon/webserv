# Testing

```sh
make test                                   # build webserv and webserv_bonus, then run everything
python3 tests/run_tests.py                  # the same, without the build
python3 tests/run_tests.py -k test_http     # one module, class or test (substring)
python3 tests/run_tests.py -f               # stop at the first failure
```

Python 3 and its standard library only (`unittest`, `socket`, `subprocess`). Linux only (`/proc`, `ss`). The runner exits 1 if anything fails, for CI checks.

---

## Two layers

| layer | what it sees | where |
|---|---|---|
| C++ unit tests | one module, no binary: parser, routing, config, the loop with a stand-in handler | `tests/unit/*.cpp` |
| Python suite | the real `./webserv` on a real config, through real sockets | `tests/py/*.py` |

The Python suite checks the whole binary: the right status line and page reach the client, the
connection closes when it should, and the server is still alive afterwards.

The suite writes raw bytes (`common.build`, `common.chunked`) and reads the answer
itself (`common.Client`).

---

## Modules

| file | checks |
|---|---|
| `test_config.py` | arguments, `-t` / `-T`, every config in `tests/configs/` (valid, invalid, warn), error and warning messages |
| `test_server.py` | bind, `SIGINT` -> 0, port conflict -> 1, wildcard + specific address on one port, keep-alive, `config/default.conf` (what the evaluator starts): its three ports, GET files, 301 on a folder, redirect, custom 404 and 405, an upload fetched back and deleted, 413 over 10 MB, the Python and PHP demos |
| `test_http.py` | bad input (each gets its code, connection closed, server alive), error pages custom and default, `Allow`, redirect, virtual hosts by `Host`, body limits (413 before the body is sent), pipelining, byte-by-byte request, HTTP/1.0, forty clients at once with the fd count back afterwards |
| `test_upload.py` | POST through a generated config with its own store: multipart and raw bodies stored intact, chunked, a taken name renamed, `../` dropped from a filename, 413 stores nothing; DELETE: 204, then 404, a folder 403, 405 keeps the file |
| `test_cgi.py` | scripts in `tests/cgi/` and `tests/cgi_tester`: environment, bodies plain and chunked, 300 KB both ways, error codes, no child left; PHP when `/usr/bin/php-cgi` exists |
| `test_session.py` | `./webserv_bonus` on `tests/configs/valid/session.conf`, with `tests/cgi/session.py`: no session until a value is stored, values back with the cookie, one session per client, unknown id not adopted, destroy, no cookie on files. Skipped without the bonus binary |
| `test_resources.py` | 64 MB memory cap (skipped under sanitizers), 16 fds |
| `test_unit.py` | compiles `src/{config,net,http,bonus}/*.cpp` once, in parallel, links each `tests/unit/*.cpp` against it and runs it: a `KO` line or a non-zero exit fails |
| `common.py` | `Server` (start, stop with SIGINT, children, fds), `Client`, `fetch`, `exchange`, `ServerCase` |

`test_http.py` runs on `tests/configs/valid/http.conf`, made for it: two sites on port
8950, told apart by `Host`. Its POSTs are stored in `/tmp/webserv_http_store`, which
the module creates and removes.

`ServerCase` starts one server per test class, and after every test checks it is still
running: a crash fails the test that caused it. `assertAnswer` checks the status,
the reason phrase against our own table, `Date`, `Server`, and that `Content-Length`
matches the body; a 204 must have neither a body nor `Content-Length`.

`UNIT_CXXFLAGS` overrides the unit tests' compiler flags; CI sets it to add the
sanitizers.

---

## Adding a test

Add a method `test_...` to the class that already runs the right config, or a new
`ServerCase` subclass with `config` and `port`. The name says what is checked; for
many similar cases, a table and `self.subTest`. Each config uses its own ports, so
check `grep -rh listen tests/configs config` before picking one.

GET (autoindex included), POST and DELETE have their checks in `test_server.py`'s
`DefaultConf`: that is the config the evaluator will start.
`common.multipart()` builds a form upload, as a browser or `curl -F` sends it.

---

## Not covered here

- **408, 504 and the lingering close**: the clocks are 30 s in the binary;
  `tests/unit/loop.cpp` checks them with shortened clocks (header deadline, a moving and
  a stalled body, a script that keeps writing, a refused 2 MB body).
- **Siege**, valgrind and long stress runs: the manual *Heavy* workflow, see below.
- **The 42 tester** (`tests/tester`): run on its own, see below.

---

## The 42 tester

```sh
make && python3 tests/run_tester.py     # about 6 minutes; exit 0 when the tester passes
```

`run_tester.py` starts `./webserv` on `tests/configs/tester.conf`, adds the
`cgi_ext .bla <repo>/tests/cgi_tester` line (an interpreter must be an absolute path),
presses Enter through the tester's intro and prints its output. `tests/YoupiBanane/` is
the tree the tester asks for. Use a normal build: the tester sends 100 MB bodies, and
under the sanitizers that is very slow.

Two answers follow the tester rather than nginx ([HTTP_MODULE.md](HTTP_MODULE.md)): a
folder without an index file is 404, not 403, and a `.bla` URL with no file behind it
still runs `cgi_tester`.

---

## Heavy checks in CI (manual)

`.github/workflows/heavy.yml` runs only from the Actions tab (*Run workflow*, any
branch); no PR waits on it. Three jobs side by side, a normal build each:

| job | what | about |
|---|---|---|
| 42 tester | `tests/run_tester.py` | 7 min |
| siege | `.github/scripts/stress.py siege`: 25 clients (the evaluation sheet), 255 clients, keep-alive, CGI, a URL mix with uploads and a refused 2 MB body; availability >= 99.5 %, fds back, no child left, memory flat | 2 min |
| valgrind | `.github/scripts/stress.py valgrind`: memcheck with `--track-fds` under siege and raw-socket load, then SIGINT: exit 0, 0 errors, 0 bytes in use, no fd left open; the log is kept as an artifact on failure | 1 min |

The stress script runs locally too, with siege / valgrind installed:
`python3 .github/scripts/stress.py siege` (`SIEGE` / `VALGRIND` override the paths). It
removes the files its uploads add to `www/uploads`.
