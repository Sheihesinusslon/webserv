# webserv — architecture & work split

Reference document for the team. Describes the module boundaries, who owns what,
the contracts between modules, and how each subject requirement maps to an owner.
Each module's internals have their own document:

| module | document |
|---|---|
| A - config & routing | [CONFIG_MODULE.md](CONFIG_MODULE.md) |
| B - transport & event loop | [NET_MODULE.md](NET_MODULE.md) |
| C - HTTP & handlers | [HTTP_MODULE.md](HTTP_MODULE.md) |
| tests | [TESTING.md](TESTING.md) |

**Status**

| part | state |
|---|---|
| A - config & routing | **done** - parse, validate, inherit, matchServer, matchLocation, resolvePath; paths on disk checked at load, as warnings |
| B - transport & event loop | **done** - single `poll()`, keep-alive, pipelining, back-pressure, 408 for slow clients, lingering close, fd exhaustion, out of memory, CGI scripts in the same `poll()` |
| C - HTTP & handlers | **done** - parser, routing, error pages, GET with autoindex, POST uploads, DELETE, CGI |
| CGI | **done**, with the bonus *multiple CGI* - Python and PHP side by side |
| bonus: cookies & sessions | **done** - `make bonus` builds `webserv_bonus`: server-side sessions for CGI scripts, demo `www/cgi-bin/session.py`. See [HTTP_MODULE.md](HTTP_MODULE.md), *Sessions* |
| `www/` content | **done** - a demo tree for `config/default.conf`, see [www/README.md](../www/README.md) |
| test suite | **done** - `make test`: config checks, the real binary over raw sockets, CGI, limits, the C++ unit tests; the 42 tester, siege and valgrind in a manual workflow |

---

## 1. The rule that shapes everything

From the subject (§IV.1):

> It must be non-blocking and use only **1 poll()** for all the I/O operations between
> the clients and the server (listen included). You must never do a read or a write
> operation without going through poll(). Checking the value of errno to adjust the
> server behaviour is strictly forbidden after performing a read or write operation.

Breaking this is a **grade of 0**, not a lost point. The design goal follows directly:

> **Exactly one module is allowed to touch a socket or pipe file descriptor.**
> Every other module is pure: bytes in, bytes out, no syscalls.

This is also what makes a three-way split safe. Two of the three people can work,
build and test with no networking involved at all.

A second grade-0 rule (§II): the program must never crash, even on out-of-memory.
Every module owns its failure paths; the event loop catches per client, per iteration,
and `main` as a last resort (see NET_MODULE.md, *When something throws*).

Regular disk files are the exception. The subject says: "You are not required to use
poll() (or an equivalent function) for regular disk files; read() and write() on them do
not require readiness notifications". So C reads pages and writes uploads directly; it
refuses anything that is not a regular file (a FIFO would block). Sockets and pipes
still go through the single `poll()`.

---

## 2. Module map

```
                       config/default.conf
                                |
                                v
                    +-----------------------+
                    |   A. CONFIG & ROUTING |
                    |                       |
                    |  parse, validate,     |
                    |  match server,        |
                    |  match location       |
                    +-----------------------+
                       |                 ^
        listeners()    |                 |  matchServer() / matchLocation()
        (host:port)    |                 |
                       v                 |
   network       +-----------------------+-----+
   <----------->  |  B. TRANSPORT & EVENT LOOP |
   sockets        |                            |
                  |  sockets, single poll(),   |
                  |  connection state machine, |
                  |  buffers, timeouts         |
                  +----------------------------+
                       |                 ^
        raw request    |                 |  response bytes
        bytes          v                 |
                    +-----------------------+
                    |   C. HTTP & HANDLERS  |
                    |                       |
                    |  parse request,       |
                    |  build response,      |
                    |  GET / POST / DELETE  |
                    +-----------------------+
                                |
                                v
                       disk files, CGI
```

A never sees a socket. C never sees a socket. B never interprets HTTP.

---

## 3. Responsibilities

### Part A — Configuration & Routing

Turns the config file into an immutable in-memory model and answers routing questions.

| In scope | Out of scope |
|---|---|
| Tokenizer and recursive block parser | Anything touching a file descriptor |
| `Config` / `ServerConfig` / `LocationConfig` model | Opening files to serve them |
| Validation, clear error message, clean exit | HTTP parsing or response building |
| Directive inheritance (location inherits from server) | |
| Deduplicating `listen` into unique `host:port` listeners | |
| `matchServer()` and `matchLocation()` resolution | |
| `resolvePath()` - URL to filesystem path, plus containment check | |
| Checking at load that configured paths exist | |

- **Input:** a file path.
- **Output:** an object graph that B and C query, read-only, for the process lifetime.
- **Done when:** every directive in `config/default.conf` round-trips into the model,
  a malformed config exits cleanly with a useful message, and the match functions are
  unit-tested without a running server.

### Part B — Transport & Event Loop

> Internals of the loop, with diagrams: [NET_MODULE.md](NET_MODULE.md)

Owns every file descriptor in the process.

| In scope | Out of scope |
|---|---|
| Socket creation, bind, listen — one per unique `host:port` | What the bytes mean |
| The single `poll()` loop, watching read and write at once | Status codes, headers, disk lookup |
| `Connection` state machine: read, dispatch, write, close | Config parsing |
| Per-connection input and output buffers | |
| Partial reads and partial writes | |
| Client disconnects, idle timeouts, fd exhaustion | |
| Signals: clean exit on `SIGINT`/`SIGTERM`, `SIGPIPE` ignored | |
| Running a CGI job: `pipe`, `fork`, `execve`, its pipes in the *same* poll set, kill, `waitpid` | Which script runs, its environment, its output |

- **Input:** the listener list from A.
- **Output:** complete request byte buffers to C; drains C's response buffers back out.
- **Done when:** the server survives the provided testers and sustained stress without
  leaking descriptors, hanging, or dying — and `poll()` appears exactly once in the tree.

### Part C — HTTP & Handlers

> Parser, routing, method handlers, CGI: [HTTP_MODULE.md](HTTP_MODULE.md)

Owns the protocol and the decision of what to do with a request.

| In scope | Out of scope |
|---|---|
| Incremental request parser: request line, headers, body | Sockets, `poll()`, timeouts |
| Chunked transfer decoding | Which server/location applies (asks A) |
| `client_max_body_size` enforcement (413) | |
| Response building and accurate status codes | |
| Built-in default error pages | |
| GET, static files, MIME types, autoindex listing | |
| POST uploads (`multipart/form-data`), DELETE, redirects | |
| URI normalisation *before* matching (see section 6) | |
| CGI: which script, its environment (`CgiJob`), parsing its output | Pipes, processes (B runs the job) |

- **Input:** a byte buffer plus the resolved `ServerConfig` / `LocationConfig`.
- **Output:** a fully serialized response buffer.
- **Done when:** a real browser renders the static site and response headers match
  nginx's for the same request.


### Shared — testing and content

The `www/` demo tree, the test configs
and the Python suite are shared: each module adds its own checks
([TESTING.md](TESTING.md)).

---

## 4. Contracts

Two interfaces. Pin these down before splitting; everything else is private.

### A exposes

Declared in `include/config/`. See `Config.hpp`, `ServerConfig.hpp`,
`LocationConfig.hpp` and `Listener.hpp` for the full model.

```cpp
bool                   Config::load(const std::string &path);
const std::vector<Listener>    &Config::listeners() const;
const ServerConfig     *Config::matchServer(const Listener &local,
                                            const std::string &hostHeader) const;

const LocationConfig   *ServerConfig::matchLocation(const std::string &path) const;
std::string             ServerConfig::errorPage(int code) const;

std::string             LocationConfig::resolvePath(const std::string &uri) const;
bool                    LocationConfig::isMethodAllowed(const std::string &m) const;
std::string             LocationConfig::cgiInterpreter(const std::string &ext) const;
```

`resolvePath()` returns an empty string when the mapped path escapes `root` - the
caller answers 403. It does no disk I/O: no `stat`, no existence check, no `index`
handling. Those belong to C's static-file handler.

`load()` returns `false` and fills `Config::error()` rather than throwing, so a bad
config can never take the process down.

A path that is missing on disk (`root`, `upload_store`, `error_page`, a CGI interpreter)
is not an error: `load()` succeeds and lists it in `Config::warnings()`, which `main`
prints on stderr. See CONFIG_MODULE.md, *Paths on disk*.

A listener maps to a **list** of candidate server blocks, not one: several `server`
blocks may share a `host:port`. B binds the keys; C resolves the value list per request
once the `Host` header is parsed. `local` is `Connection::client().local`, the address the
client actually reached (`getsockname`), not the socket's config address.

### B to C

Declared in `include/http/HttpRequest.hpp` and `include/http/RequestHandler.hpp`.

```cpp
// parser: one per Connection, owned by B
HttpRequest::State  HttpRequest::feed(const char *data, size_t n);  // Incomplete | HeadersDone | Complete | Error
void                HttpRequest::setMaxBodySize(size_t limit);

// handler: one per process, built from the Config, keeps no per-request state
size_t         RequestHandler::bodyLimit(const HttpRequest &, const Client &) const;
HandlerResult  RequestHandler::handle(const HttpRequest &, const Client &) const;
HandlerResult  RequestHandler::timeout(const HttpRequest &, const Client &) const;
HandlerResult  RequestHandler::finishCgi(const HttpRequest &, const Client &,
                                         const std::string &output, CgiOutcome) const;
```

**What B passes in**

| input | what it is |
|---|---|
| `HttpRequest` | the connection's parser, fed with the bytes B received |
| `Client::local` | the address the client reached (`getsockname`): `matchServer`, CGI `SERVER_*` |
| `Client::peer` | the address the client came from (`accept`): CGI `REMOTE_ADDR` |
| `Config` | given once, to the `RequestHandler` constructor |

**What comes back** — a `HandlerResult`, one of two kinds:

| `kind` | fields | B does |
|---|---|---|
| `Respond` | `response`: status line, headers and body, serialized; `close`: close once sent | append `response` to `_out`; if `close`, `markClose()`; otherwise keep the connection for the next request |
| `CgiPending` | `cgi`: a `CgiJob` - `argv`, `env`, `dir` (plain data, no fd) | run the job, poll its pipes, then call `finishCgi()`, which always returns `Respond` |

`response` is plain bytes, not an `HttpResponse`: C serializes with
`HttpResponse::buffer()` and B never needs the type. `close` is C's decision because it
depends on headers: HTTP/1.1 stays open unless `Connection: close`, HTTP/1.0 closes unless
`Connection: keep-alive`, and a request the parser refused always closes.

#### Feeding a request

`HeadersDone` is the fourth state. `client_max_body_size` is a per-location setting and
only the headers (`Host` + path) say which location applies, but the parser knows nothing
about `Config`. So `feed()` stops once the headers are parsed, without reading any body.
B asks the handler for the limit - B never reads `Host` itself - calls
`setMaxBodySize(limit)` and resumes with `feed(NULL, 0)`. A `Content-Length` over the
limit is refused with 413 at that point, before the body is buffered; a chunked body is
refused as soon as a chunk would pass the limit. Every request reports `HeadersDone` once,
even a GET without a body.

```cpp
State s = request.feed(data, n);
if (s == HttpRequest::HeadersDone)
{
    request.setMaxBodySize(handler.bodyLimit(request, client));
    s = request.feed(NULL, 0);
}
if (s == HttpRequest::Complete || s == HttpRequest::Error)
    result = handler.handle(request, client);   // Error: answered with errorStatus()
```

After `Complete`, `feed()` ignores new bytes. Take what followed the request with
`takeLeftover()` (pipelining), then `reset()` and feed it back for the next request.
While a response is still pending B does not read from that client, so new bytes wait
in the kernel (back-pressure); a running CGI counts the same way.

#### A request that never finishes

If the headers are not complete within 30 s (`REQUEST_TIMEOUT_SEC`), or the body stops
arriving for 30 s, B calls `timeout()` and sends what it returns: a **408**, then the
connection closes. This also catches a client that sends header bytes one at a time; a
large body that keeps moving is never cut off (NET_MODULE.md, *Clocks*).

Note for C: the request may be only half received, possibly without headers, so
`timeout()` cannot count on `Host` to choose an error page.

When a 408 or a parser error interrupts a request that announced a body, the client may
still be sending it. B then closes gently, as nginx does, so the client reads the error
instead of a reset (NET_MODULE.md, *Lingering close*). C does not need to know.

#### CGI: the pending answer

For a static file, `handle()` builds the whole response and returns it. For CGI it
cannot: the script runs as a separate process and its output arrives later, through a
pipe. Waiting for it inside `handle()` would block the server, which is forbidden. So
`handle()` only *describes* the script and returns `CgiPending`; B runs it and moves the
bytes; `finishCgi()` turns the script's output into the response.

```cpp
struct CgiJob                   // plain data: no fd, no pid
{
    std::vector<std::string> argv;  // { interpreter, script path }
    std::vector<std::string> env;   // "NAME=value", RFC 3875
    std::string              dir;   // the child chdirs here before execve
};                                  // stdin is request.body(), already de-chunked

enum CgiOutcome { CgiExited, CgiCrashed, CgiTimedOut, CgiNotStarted };
```

```
  C  handle()       checks the script: a directory or unreadable file is 403; a
                    missing one still runs (the interpreter decides),
                    builds argv + env                      -> CgiPending{job}
  B  start          pipe + fork; the parent's two ends O_NONBLOCK (the child's stay
                    blocking, as scripts expect)
                    pipe or fork failed                    -> finishCgi(.., "", CgiNotStarted)  500
  B  child          dup2 the pipes onto 0 and 1, close every fd the loop knows
                    (below), SIGPIPE back to SIG_DFL, chdir(dir), execve; on
                    failure std::exit(1) with no output, which C answers 502
  B  same poll()    input  POLLOUT -> write request.body(), close input after the last byte;
                                      POLLERR: the script stopped reading, close input
                    output POLLIN  -> read into a buffer on the Connection until read() <= 0;
                                      POLLHUP may come with data still unread: keep reading
  B  EOF            close output, waitpid(WNOHANG)         -> finishCgi(.., output, CgiExited)
                    already dead from a signal B did not send -> finishCgi(.., output, CgiCrashed) 502
                    still running: answer now, reap it later (killed at CGI_TIMEOUT_SEC)
  B  timeout        no byte in or out for CGI_TIMEOUT_SEC: kill + waitpid
                                                           -> finishCgi(.., output, CgiTimedOut) 504
  B  client gone    kill + waitpid, close both fds         -> finishCgi is not called
                    (seen when poll() reports an error or hang-up on the socket;
                    a client that only sends FIN is noticed when the answer is sent)
  C  finishCgi()    CgiExited: parse the CGI headers and body (502 if they are invalid,
                    404 if they are and the script does not exist)
```

Each fd and the pid have **one owner from creation to close: B**. C makes no syscall
except on disk files, so `handle()` can be unit-tested by checking the job it returns,
and every grade-0 rule (`poll`, `fcntl`, no `errno` after I/O) lives in `src/net/`.
B executes the job without reading it: it never interprets `env`, as it never reads a
header. The exit code does not matter; the output decides, as in nginx.

**Fds in the child.** After `fork` the child holds a copy of every fd of the server:
listeners, clients, other scripts' pipes. A script that keeps them open keeps clients
connected and ports bound. Close-on-exec cannot help: it is set with `F_SETFD`, and the
subject allows `fcntl` only with `F_SETFL`, `O_NONBLOCK` and `FD_CLOEXEC` -
`fcntl(fd, F_SETFL, FD_CLOEXEC)` sets nothing. `sysconf` / `getrlimit` are not allowed
either, so the child cannot close "everything up to the limit". The child is a copy of
the loop, though, so it closes **every fd the loop knows**: its listeners, its
connections and their pipes. The disk files C reads are closed before `handle()`
returns, so that list is complete.

**`CgiCrashed` is best effort.** A script's stdout reaches EOF while the script is still
exiting, so at that moment `waitpid(WNOHANG)` often still says "running". A death by
signal is reported only when it is already visible; otherwise the outcome is
`CgiExited` and the output decides - a script that dies mid-answer leaves output C
rejects (502), one that dies after a complete answer is served, as nginx does.

How B does it (details in NET_MODULE.md, *Running a CGI script*): a `Connection` owns
the running script (`CgiProcess`: pid, both pipes, the output so far, its clock), and
the request stays alive until `finishCgi()`. While a script runs, `_out` is empty but
the connection is not idle: it counts as busy for back-pressure and a half-close keeps
it, as for pending output.

**C's side** - which script a URL runs, its environment, parsing its output, the
404/403 checks before it runs, PHP: [HTTP_MODULE.md](HTTP_MODULE.md), *CGI*.

**Tests:** `tests/unit/cgi.cpp` checks C's functions and the job `handle()` returns; the
loop's tests run hand-made jobs through a stand-in handler (`RequestHandler`'s methods
are virtual for that); `tests/py/test_cgi.py` runs real scripts and `tests/cgi_tester`
through the real server.

### Sessions (bonus)

`webserv_bonus` hands the loop a `SessionHandler`, a subclass of `RequestHandler`
chosen by a typedef in `main.cpp` (`-DBONUS`). The loop only sees a
`const RequestHandler &`, so its side of the contract does not change. How sessions
work: [HTTP_MODULE.md](HTTP_MODULE.md), *Sessions*.

---

## 5. Request lifecycle

1. **B** — `poll()` reports a listening socket is readable; `accept()` a client.
2. **B** — `poll()` reports the client is readable; `recv()` into its input buffer.
3. **C** — `feed()` the new bytes. At `HeadersDone`, `bodyLimit()` sets the location's
   body limit before the body is read. Not complete yet? Return to the loop.
4. **C** — normalise the target (`normalizeTarget()`, `Uri.hpp`): split off the query,
   percent-decode, resolve `.` / `..`. Bad input is 400.
5. **A** — resolve `host:port` + `Host` to a `ServerConfig`, then the normalised path to
   a `LocationConfig` (none: 404).
6. **C** — enforce the location's rules, in this order: redirect (its `return` code,
   with `Location`), allowed method (405, with `Allow`), then `resolvePath()` (empty: 403).
   The body limit (413) was already applied at `HeadersDone`.
7. **C** — dispatch with a `Route` (`Route.hpp`): a `cgi_ext` match starts a CGI,
   otherwise GET reads a file, POST stores an upload, DELETE deletes a file.
8. **C** — serialize status line, headers, and body into one buffer.
9. **B** — `poll()` reports the client is writable; `send()` part of the buffer.
   Repeat until drained.
10. **B** — keep the connection open or close it, as C decided; if the client already
    sent the next request, serve it.

At no point does C call `recv`, `send`, or `poll`. At no point does B inspect a header.
Steps 3 to 8 in detail: [HTTP_MODULE.md](HTTP_MODULE.md).

---

## 6. Resolution rules

Both are **code**, not config; nginx works the same way. The config only supplies inputs.
Worked examples: [CONFIG_MODULE.md](CONFIG_MODULE.md), *Matching rules*.

### Which server block

1. Narrow to blocks listening on the connection's local `host:port`; if none, to the
   blocks on the wildcard (`0.0.0.0` / `[::]`) of that port, as in nginx.
2. Exact `server_name` match against the request's `Host` header (port stripped,
   lowercased: host names are case-insensitive, paths are not).
3. No match: the block **without a `server_name`** on that `host:port` is the default.
4. No nameless block either: the **first block declared** for that `host:port`.

Validation guarantees at most one nameless block per listener, so step 3 is never
ambiguous. This differs from nginx (first declared, or `default_server`) but is
order-independent and matches how people read a config: the unnamed block is the
catch-all. Wildcards, regex and nginx's `default_server` flag are out of scope.

### Which location

Longest matching prefix wins. Order in the file is irrelevant. The subject states no
regex is required, which removes nginx's `=`, `^~`, `~` and `~*` modifiers entirely.

- **Normalise before matching** (step 4 above). Matching first would let
  `/uploads/../../etc/passwd` inherit `/uploads`' permissions and then escape the root.
  `resolvePath()` re-checks containment regardless, so a caller that forgets cannot
  open a hole.
- **Location paths are normalised at load:** `location /trailing/` is stored as
  `/trailing`.
- **Prefix boundary:** the match must end at a `/` or end-of-string, so
  `location /assets` does not match `/assetsfoo`. nginx uses a pure string prefix; this
  deviation is deliberate and nothing in the evaluation tests it.

### `root` semantics

The subject's example is **alias** semantics, not nginx's `root`:

> if URL `/kapouet` is rooted to `/tmp/www`, URL `/kapouet/pouic/toto/pouet` will search
> for `/tmp/www/pouic/toto/pouet`.

The location prefix is **stripped**. Real nginx `root` would yield
`/tmp/www/kapouet/pouic/toto/pouet`. Follow the subject.

### What C decides

Routing rules (GET-only default, HEAD, a location without `root`), and the status
codes of GET, POST, DELETE and CGI: [HTTP_MODULE.md](HTTP_MODULE.md). Two answers
follow the 42 tester rather than nginx: a folder without an index file is 404, not
403, and a CGI URL with no file behind it still runs the interpreter.

---

## 7. Config grammar

> Class diagrams and dataflow for the tokenizer/parser: [CONFIG_MODULE.md](CONFIG_MODULE.md)

Defined by `config/default.conf`, which is the specification.

**Server level:** `listen` (`host:port`, bare `port`, or bare `host` — port 80),
`server_name`, `root`, `index`, `autoindex`, `client_max_body_size`,
`error_page <code> <path>`

**Location level:** `allow_methods`, `root`, `index`, `autoindex`,
`client_max_body_size`, `return <code> <url>`, `upload_store <dir>`,
`cgi_ext <ext> <interpreter>`

Decisions baked in:

- Locations **inherit** server-level directives unless overridden — so `LocationConfig`
  needs a *"was this set?"* flag per field, not just a value.
- Body sizes are **plain bytes**, no `1m` / `10M` suffixes.
- Presence of `upload_store` means uploads are authorised; there is no separate toggle.
- `error_page` takes **one code per directive**.
- `return` only redirects: the code must be 301, 302, 303, 307 or 308, and the second
  argument is the `Location`. nginx also allows `return 200 text`; the subject asks
  only for redirection.
- A `cgi_ext` interpreter must be an **absolute path**. The script runs in its own
  directory (the child `chdir`s there before `execve`), so a relative interpreter
  would be looked up from the wrong place, and there is no `getcwd` to fix it up.

---

## 8. File layout and Makefile ownership

```
include/
  webserv.hpp   shared constants: limits, timeouts, defaults
  config/   Config  ServerConfig  LocationConfig  Listener                      (A)
            ConfigTokenizer  ConfigParser  ConfigDump
  net/      Socket  EventLoop  Connection  CgiProcess                            (B)
  http/     HttpRequest  RequestHandler  Route  Uri                              (C)
            HttpResponse  HttpStatus  ErrorPage
            StaticFile  Autoindex  Upload  Delete  Cgi   GET, POST, DELETE, CGI
            FileUtils  HttpUtils
  bonus/    Session  SessionHandler  webserv_bonus.hpp       sessions (make bonus)
src/
  main.cpp  config/  net/  http/  bonus/
tests/
  run_tests.py   runs everything below (python3, standard library only)
  run_tester.py  the 42 tester (tester) on configs/tester.conf and YoupiBanane/
  py/            the Python suite
  unit/          one C++ program per topic, run by py/test_unit.py
  configs/       valid/, invalid/ and warn/ fixtures
  cgi/           scripts for the CGI checks; cgi_tester: the 42 CGI binary
  www/           a small tree for the test configs
```

`Listener` lives in `config/`, not `net/`: A produces it, B only consumes it. Keeping it
on A's side means B depends on A's headers and never the reverse.

### Running vs. checking

```
./webserv [file]        run: bind every listener, serve
./webserv -t [file]     test the config: warnings and verdict on stderr, exit 0 / 1  (nginx -t)
./webserv -T [file]     test and dump: config on stdout, verdict on stderr         (nginx -T)
```

Split the Makefile source list per owner so three people adding files never collide on
the same line:

```make
SRC_CONFIG = config/...
SRC_NET    = net/...
SRC_HTTP   = http/...
SRC        = main.cpp $(SRC_CONFIG) $(SRC_NET) $(SRC_HTTP)
```

---

