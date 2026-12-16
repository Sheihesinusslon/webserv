# Testing

```sh
make test                                   # build, then run everything
python3 tests/run_tests.py                  # the same, without the build
python3 tests/run_tests.py -k test_http     # one module, class or test (substring)
python3 tests/run_tests.py -f               # stop at the first failure
```

Python 3 and its standard library only (`unittest`, `socket`, `subprocess`): nothing to
install. Linux only (`/proc`, `ss`). The runner exits 1 if anything fails, which is
what CI checks. The whole suite takes about 30 s; most of it is the C++ unit tests.

---

## Two layers

| layer | what it sees | where |
|---|---|---|
| C++ unit tests | one module, no binary: parser, routing, config, the loop with a stand-in handler | `tests/unit/*.cpp` |
| Python suite | the real `./webserv` on a real config, through real sockets | `tests/py/*.py` |

The Python suite does not repeat what the unit tests already prove. It checks what
only the whole binary can show: the right status line and page reach the client, the
connection closes when it should, and the server is still alive afterwards.

`curl` was dropped on purpose: it cleans up requests, so it cannot send a broken one.
The suite writes raw bytes (`common.build`, `common.chunked`) and reads the answer
itself (`common.Client`).

---

## Modules

| file | checks |
|---|---|
| `test_config.py` | arguments, `-t` / `-T`, every config in `tests/configs/` (valid, invalid, warn), error and warning messages |
| `test_server.py` | bind, `SIGINT` -> 0, port conflict -> 1, wildcard + specific address on one port, keep-alive, `config/default.conf` (what the evaluator starts) |
| `test_http.py` | bad input (each gets its code, connection closed, server alive), error pages custom and default, `Allow`, redirect, virtual hosts by `Host`, body limits (413 before the body is sent), pipelining, byte-by-byte request, HTTP/1.0, forty clients at once with the fd count back afterwards |
| `test_cgi.py` | scripts in `tests/cgi/` and `tests/cgi_tester`: environment, bodies plain and chunked, 300 KB both ways, error codes, no child left; PHP when `/usr/bin/php-cgi` exists |
| `test_resources.py` | 64 MB memory cap (skipped under sanitizers), 16 fds |
| `test_unit.py` | compiles `src/{config,net,http}/*.cpp` once, in parallel, links each `tests/unit/*.cpp` against it and runs it: a `KO` line or a non-zero exit fails |
| `common.py` | `Server` (start, stop with SIGINT, children, fds), `Client`, `fetch`, `exchange`, `ServerCase` |

`test_http.py` runs on `tests/configs/valid/http.conf`, made for it: two sites on port
8950, told apart by `Host`.

`ServerCase` starts one server per test class, and after every test checks it is still
running: a crash fails the test that caused it. `assertAnswer` checks the status,
the reason phrase against our own table, `Date`, `Server`, and that `Content-Length`
matches the body.

`UNIT_CXXFLAGS` overrides the unit tests' compiler flags; CI sets it to add the
sanitizers.

---

## Adding a test

Add a method `test_...` to the class that already runs the right config, or a new
`ServerCase` subclass with `config` and `port`. The name says what is checked; for
many similar cases, a table and `self.subTest`. Each config uses its own ports, so
check `grep -rh listen tests/configs config` before picking one.

As GET, POST, DELETE and autoindex land (#11 to #14), add their checks to
`test_server.py`'s `DefaultConf`: that is the config the evaluator will start.

---

## Not covered here

- **408**: the request deadline is 30 s in the binary; `tests/unit/loop.cpp` checks it
  with shortened clocks.
- **Siege** and long stress runs: #22.
- **The 42 tester** (`tests/tester`): #20.
