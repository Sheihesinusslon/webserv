# webserv — architecture & work split

Reference document for the team. Describes the module boundaries, who owns what,
the contracts between modules, and how each subject requirement maps to an owner.

**Status**

| part | state |
|---|---|
| A - config & routing | **done** - parse, validate, inherit, matchServer, matchLocation, resolvePath; paths on disk checked at load, as warnings |
| B - transport & event loop | **serves HTTP** - requests go through the parser and handler; keep-alive, pipelining, 408 for slow clients, back-pressure, large answers, fd exhaustion, CGI scripts run through the same `poll()`. See [NET_MODULE.md](NET_MODULE.md) |
| C - http & handlers | **in progress** - request parser, response builder and error pages, routing, CGI and GET on files done: every request is routed and refused, sent to a CGI script, or dispatched; GET serves files and lists folders (autoindex), POST stores uploads (section 4, *Uploads*), DELETE removes files (section 6) |
| CGI | **done**, with the bonus *multiple CGI* - C describes the script as a `CgiJob`, B runs it (section 4); Python and PHP side by side, checked with `www/cgi-bin`, `tests/cgi_tester` and chunked bodies |
| bonus: cookies & sessions | **done** - `make bonus` builds `webserv_bonus`: server-side sessions for CGI scripts, demo `www/cgi-bin/session.py` (section 4, *Sessions*) |
| `www/` content | **done** - a demo tree for `config/default.conf`, see [www/README.md](../www/README.md) |
| test suite | **done** - `make test` runs `tests/run_tests.py`: config checks, the real binary over raw sockets, CGI, limits, and the C++ unit tests. See [TESTING.md](TESTING.md) |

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
not require readiness notifications". So C reads error pages (and later static files)
directly, through `readFile()`, which refuses anything that is not a regular file.
Sockets and pipes still go through the single `poll()`.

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

The subject says *"Do not test with only one program. Write your tests in a more
suitable language, such as Python or Golang."* Someone owns the `www/` tree, the extra
`.conf` files, and a Python test suite. A's parser work finishes first, so this
naturally lands there.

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
large body that keeps moving is never cut off (NET_MODULE.md, *Two clocks*).

Note for C: the request may be only half received, possibly without headers, so
`timeout()` cannot count on `Host` to choose an error page.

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
except reading the disk, so `handle()` can be unit-tested by checking the job it returns,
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

**From request to job, from output to response** (module C, `include/http/Cgi.hpp`),
three pure functions:

```cpp
bool   findCgiTarget(const LocationConfig &, const std::string &path,   // normalised, no query
                     const std::string &query, CgiTarget &);            // false: not CGI
CgiJob makeCgiJob(const CgiTarget &, const HttpRequest &, const Client &);
bool   parseCgiOutput(const std::string &output, HttpResponse &);       // false: 502
```

`CgiTarget` holds what routing works out: the interpreter (`cgi_ext`), the
script's path on disk (`resolvePath()`, empty when it escapes `root`: 403), `SCRIPT_NAME`
and `PATH_INFO`, and the query string, still encoded. The script is the first path
segment whose extension has a `cgi_ext`; the rest of the path is `PATH_INFO`
(`/cgi-bin/x.py/a/b` -> `/cgi-bin/x.py` + `/a/b`).

**One deviation from RFC 3875:** with nothing after the script, `PATH_INFO` should be
empty; we set it to the script's URL path instead (`/cgi-bin/x.py`). The 42
`cgi_tester` (Go's CGI library) rebuilds the URL from `REQUEST_URI` and answers
`500 PATH_INFO not found` / `PATH_INFO incorrect` unless `PATH_INFO` equals its decoded
path. With an extra path (`/x.py/a/b`) `PATH_INFO` stays RFC-correct (`/a/b`).

- **The job.** `argv = { interpreter, script }`, `dir` = the script's directory. The
  child runs in `dir`, so a relative script is passed by its file name (`hello.py`),
  also as `SCRIPT_FILENAME`; an absolute one is kept. There is no `getcwd` in the
  subject's list to make it absolute.
- **The environment.** `GATEWAY_INTERFACE`, `SERVER_SOFTWARE`, `SERVER_PROTOCOL`,
  `SERVER_NAME` (the `Host` without its port, else the address reached), `SERVER_PORT`,
  `REQUEST_METHOD`, `REQUEST_URI`, `SCRIPT_NAME`, `SCRIPT_FILENAME`, `PATH_INFO`,
  `QUERY_STRING` (set even when empty), `REMOTE_ADDR`, `REMOTE_PORT`,
  `REDIRECT_STATUS=200` (php-cgi refuses to run without it), `CONTENT_LENGTH` (the
  de-chunked size) when there is a body, `CONTENT_TYPE`, and every other header as
  `HTTP_*` - except `Transfer-Encoding` (the body is no longer chunked) and `Proxy`
  (`HTTP_PROXY` would set the script's proxy: "httpoxy").
- **The output.** Headers end at the first empty line, `\n` or `\r\n`. At least one of
  `Status`, `Content-Type`, `Location` is required (RFC 3875). `Status` sets the code,
  with our reason phrase; `Location` without `Status` gives 302; a `Content-Length`
  cuts the body, and one longer than the output is a 502; without it the body runs to
  EOF. Other headers pass through, except those `HttpResponse` writes itself.
- **`finishCgi()`**: `CgiExited` -> the parsed answer, or 502 (404 when the script file
  does not exist: that is why the answer is missing); `CgiCrashed` -> 502 even
  with output; `CgiTimedOut` -> 504; `CgiNotStarted` -> 500. Errors use the server's
  `error_page`; keep-alive and `HEAD` follow the request.

**In `handle()`:** once routing has passed (location, redirect, method, `root`),
`findCgiTarget()` decides whether the request is CGI. If it is, the script must be a
regular file the server may read (`checkFile()`, `FileUtils.hpp`): a directory or
unreadable file -> 403, a location without `root` -> 404 (no files there, as for GET).
Then `handle()` returns `CgiPending{makeCgiJob(...)}`. The script needs no execute bit:
the interpreter runs it.

**A missing script still runs**, as nginx hands any matching URL to FastCGI without
looking at the disk. The 42 tester requires it: `POST /directory/youpla.bla` must reach
`cgi_tester`, which answers without reading the file. Where the interpreter needs the
file, it writes no valid answer (`python3 missing.py` prints nothing), and
`finishCgi()` answers 404 instead of 502 because the file is not there.

**Tests:** `tests/unit/cgi.cpp` checks the three functions and the job `handle()`
returns (`tests/configs/valid/cgi.conf`); the loop's tests run hand-made jobs through a
stand-in handler (`RequestHandler`'s methods are virtual for that);
`tests/py/test_cgi.py` runs the scripts in `tests/cgi/` and `tests/cgi_tester` through
the real server: query, `PATH_INFO`, `HTTP_*`, POST and chunked bodies, 300 KB both
ways, 502 / 302 / 404 / 403, no zombie left. The PHP checks run when
`/usr/bin/php-cgi` is installed and are skipped otherwise.

**Several interpreters (bonus).** A location may list several `cgi_ext` lines; the
extension of the script picks the interpreter, so nothing else changes per language.
`config/default.conf` maps `.py` to `python3` and `.php` to `php-cgi`. PHP needs no
special case in the server, but `php-cgi` is strict about its environment:

- `REDIRECT_STATUS` must be set, or `php-cgi` refuses to run the script
  (`cgi.force_redirect`, its protection against being called directly).
- It opens the script from `SCRIPT_FILENAME`, not from `argv`. The relative name
  (`hello.php`) works because the child is already in the script's directory.
- It parses the query and a form body itself (`$_GET`, `$_POST`), from
  `QUERY_STRING`, `CONTENT_TYPE` and `CONTENT_LENGTH`; a chunked upload reaches it as
  a plain body with its de-chunked length.
- `http_response_code()` and `header("Location: ...")` become `Status` and `Location`
  lines; a fatal error becomes `Status: 500`. Its error messages go to stderr, which the
  script shares with the server, so they end up in the server's log.

Where `php-cgi` is not installed, `webserv -t` warns about the interpreter, and a
`.php` request gets 502: the child cannot `execve` and writes nothing. The demo scripts
`www/cgi-bin/hello.py` and `hello.php` show a form that posts to itself, so both run
from a browser, GET and POST.

### Uploads (POST)

Every POST that is not CGI goes to `storeUpload()` (`include/http/Upload.hpp`). The
location needs `upload_store` (403 without it) and that directory must be writable (500
otherwise; `webserv -t` already warns at load).

| body | stored as |
|---|---|
| `multipart/form-data` | one file per part with a `filename`; plain fields are ignored; no file at all: 400 |
| anything else | one file named by the URL: `POST /uploads/a.txt` -> `a.txt`, `POST /uploads` -> `upload-<unix time>` |

- **Names stay in the store.** A multipart `filename` keeps only its last segment
  (`../../a.txt`, `C:\x\a.txt` -> `a.txt`). A hidden name (leading `.`, so `..` too), a
  control byte or more than 255 bytes: 400. A folder in the URL (`/uploads/sub/a.txt`):
  403, the store is flat.
- **Nothing is overwritten.** Files are opened with `O_CREAT | O_EXCL`; a taken name
  becomes `a-1.txt`, `a-2.txt`, ... (409 after 1000).
- **All or nothing.** The whole body is checked before the first write (bad multipart:
  400). If a write fails, the files already written by that request are removed: 500.
- **201 Created**, a `text/plain` list of what was stored, and `Location` for the first
  file when a GET can reach it: when the location's `root` is the upload store, as in
  `config/default.conf`.
- `client_max_body_size` is enforced before, by the parser (413 at `HeadersDone`). The
  body arrives de-chunked; disk files need no `poll()` (subject).

**Tests:** `tests/unit/upload.cpp` (`tests/configs/valid/upload.conf`), and
`tests/py/test_upload.py` on the real binary: multipart, raw body, chunked, renaming,
413.

### Sessions (bonus)

`make bonus` builds `webserv_bonus`: the same server, with `SessionHandler`
(`include/bonus/`) in place of `RequestHandler`. A typedef at the top of `main.cpp`
picks the class (`ServerHandler`, by `-DBONUS`); `main` builds it and hands it to
the loop (`EventLoop(config, handler)`), which only sees a `const RequestHandler &`
and calls its virtual methods. A, B and the mandatory C do not change.

The browser holds only an id, in the `sid` cookie. The values stay in the server's
memory (`SessionStore`) and are gone when it stops. CGI scripts are the only users, as
with PHP's `$_SESSION`: files, uploads and error pages never get a cookie.

```
 browser                      webserv_bonus                         script
 GET /cgi-bin/session.py ---> handle(): no sid cookie
                              env SESSION_ID=                  ---> visits = 0 + 1
                              finishCgi()  <--- X-Session-Set: visits=1
                              new session 4f1c..., line removed
 <--- 200, Set-Cookie: sid=4f1c...; Path=/; HttpOnly; SameSite=Lax

 GET, Cookie: sid=4f1c... --> handle(): session found
                              env SESSION_ID=4f1c...
                                  SESSION_VISITS=1             ---> visits = 1 + 1 ...
```

| the script writes | the server |
|---|---|
| `X-Session-Set: user=ana` | stores `user`; later runs get `SESSION_USER=ana` |
| `X-Session-Set: user=` | removes `user` |
| `X-Session-Destroy: 1` | forgets the session, answers `Set-Cookie: sid=; ...; Max-Age=0` |

- **In** (`handle()`): when the result is `CgiPending`, `SESSION_ID` and one
  `SESSION_<KEY>` per value join the job's `env`. `SESSION_ID` is there even without a
  session (empty), so a script can tell it runs under `webserv_bonus`.
- **Out** (`finishCgi()`): the two header lines are taken out of the script's output
  before `parseCgiOutput()` reads it, so they never reach the browser. They apply only
  to a valid answer from a script that exited: a 502 or 504 changes nothing. A new
  session puts its `Set-Cookie` line in front of the script's headers, so it goes out
  like any header a script writes.
- **A session starts with the first value stored**, not with the first request. curl,
  the 42 tester and siege send no cookies, so a session per request would fill the
  store with sessions nobody comes back to.
- **Ids**: 16 bytes from `/dev/urandom` as 32 hex digits, read with `std::ifstream`
  like the config file (neither socket nor pipe, so no `poll()`). A guessable id gives
  someone else's session away, so without random bytes no session is created. An id the
  server does not know is ignored, never adopted.
- **Limits** (`webserv_bonus.hpp`), so memory stays bounded: 30 min idle
  (`SESSION_TIMEOUT_SEC`), then forgotten; 1024 sessions, when full the least recently
  used goes; 16 keys per session, of letters, digits and `_` (case folded, at most 32);
  values up to 256 bytes. Anything else is ignored.
- **The cookie has no `Max-Age`**: it lasts until the browser closes, as PHP's
  `PHPSESSID`, and the server's timeout ends the session. `HttpOnly` hides it from page
  scripts, `SameSite=Lax` keeps other sites' forms from sending it.
- **No locking**: two scripts of one session running at once both read the old values,
  and the last to answer wins.
- `RequestHandler` keeps no state between requests; `SessionHandler` keeps one, the
  store. Its methods stay `const` for the loop, so the store is `mutable`.

**Demo:** `www/cgi-bin/session.py`, a visit counter with log in / log out; with the
mandatory `webserv` it says sessions need `webserv_bonus`. **Tests:**
`tests/unit/session.cpp` (store, cookie parsing, the handler on
`tests/configs/valid/cgi.conf`) and `tests/py/test_session.py` (the bonus binary on
`tests/configs/valid/session.conf`).

---

## 5. Request lifecycle

1. **B** — `poll()` reports a listening socket is readable; `accept()` a client.
2. **B** — `poll()` reports the client is readable; `recv()` into its input buffer.
3. **C** — `feed()` the new bytes. At `HeadersDone`, `bodyLimit()` sets the location's
   body limit before the body is read. Not complete yet? Return to the loop. Lines may
   end with CRLF or a bare LF (RFC 9112 section 2.2, as nginx does; `nc` sends bare LF).
4. **C** — normalise the target (`normalizeTarget()`, `Uri.hpp`): split off the query,
   percent-decode, resolve `.` / `..`. Bad input is 400. An absolute-form target
   (`GET http://host:8080/a HTTP/1.1`, RFC 9112 section 3.2.2) was already reduced to
   `/a` by the parser, and its `host:8080` replaces the `Host` header.
5. **A** — resolve `host:port` + `Host` to a `ServerConfig`, then the normalised path to
   a `LocationConfig` (none: 404).
6. **C** — enforce the location's rules, in this order: redirect (its `return` code,
   with `Location`), allowed method (405, with `Allow`), then `resolvePath()` (empty: 403).
   The body limit (413) was already applied at `HeadersDone`.
7. **C** — dispatch with a `Route` (`Route.hpp`) to the handler: a `cgi_ext` match starts
   a CGI, otherwise GET reads a file or lists a folder, POST stores an upload, DELETE
   deletes a file.
8. **C** — serialize status line, headers, and body into one buffer.
9. **B** — `poll()` reports the client is writable; `send()` part of the buffer.
   Repeat until drained.
10. **B** — keep the connection open or close it, as C decided; if the client already
    sent the next request, serve it.

At no point does C call `recv`, `send`, or `poll`. At no point does B inspect a header.

---

## 6. Resolution rules

Both are **code**, not config; nginx works the same way. The config only supplies inputs.

### Which server block

1. Narrow to blocks listening on the connection's local `host:port`; if none, to the
   blocks on the wildcard (`0.0.0.0` / `[::]`) of that port, as in nginx.
2. Exact `server_name` match against the request's `Host` header.
3. No match: the block **without a `server_name`** on that `host:port` is the default.
4. No nameless block either: the **first block declared** for that `host:port`.

Validation guarantees at most one nameless block per listener, so step 3 is never
ambiguous. This differs from nginx (first declared, or `default_server`) but is
order-independent and matches how people read a config: the unnamed block is the
catch-all.

The `Host` header is normalised first - `:port` stripped, then lowercased - and
`server_name` values are lowercased at load, so the comparison is a plain `==`.
Host names are case-insensitive (RFC 9110); paths are not.

Wildcards, regex and nginx's `default_server` flag are out of scope.

### Which location

Longest matching prefix wins. Order in the file is irrelevant. The subject states no
regex is required, which removes nginx's `=`, `^~`, `~` and `~*` modifiers entirely.

Two rules that matter more than the algorithm:

- **Normalise before matching — C's job, step 4 above:** strip the query string,
  percent-decode, then resolve `.` and `..`, in that order. Matching first and
  normalising later lets `/uploads/../../etc/passwd` inherit `/uploads`' permissions
  and then escape the root. `resolvePath()` re-checks containment afterwards regardless,
  so a caller that forgets cannot open a hole.
- **Location paths are normalised at load:** `location /trailing/` is stored as
  `/trailing`, so both spellings behave identically.
- **Prefix boundary:** nginx's prefix match is a pure string prefix, so `location /assets`
  also matches `/assetsfoo`. Requiring the match to end at a `/` or end-of-string avoids
  that surprise. It deviates from nginx; nothing in the evaluation tests it.

### Routing rules

Decisions checked by `tests/unit/routing.cpp`:

- **`..` above `/` is 400**, as in nginx: `/uploads/../../etc/passwd` is refused while
  cleaning, before any location is matched. So are bad `%` escapes and escaped control
  bytes (`%00`-`%1F`, `%7F`).
- **A location without `allow_methods` accepts GET only.** Forgetting the line makes a
  location read-only, never writable. nginx allows every method there, but has no
  DELETE handler; this server has one.
- **HEAD is allowed only where it is listed.** `allow_methods` does not accept `HEAD`
  today, so HEAD always gets 405, as the 42 tester expects for `/`.
- **A location without `root` is not refused with 403.** `route.file` is then empty and
  the method handler decides (GET and DELETE: 404; POST uses `upload_store`). The 403 check runs
  whenever a root is set.
- **`bodyLimit()` uses the same cleaned path**, so `/upload/../x` cannot borrow
  `/upload`'s larger limit.
- **CGI comes after these checks**: a script in a location that refuses the method
  gets 405, never runs. Not a readable regular file 403; a missing one runs, and 404 if
  it gives no valid answer (section 4).

### GET on files

`serveStatic()` (`StaticFile.hpp`) answers a GET that is not CGI, from `route.file`.
Checked by `tests/unit/static_file.cpp`, the listing by `tests/unit/autoindex.cpp`; the
status codes are nginx's.

| Request | Answer |
|---|---|
| a regular file | 200, `Content-Type` from the extension (`mimeType()`), unknown: `application/octet-stream` |
| a folder, URL without `/` at the end | 301, `Location:` the same URL with `/` (encoded, query kept) |
| a folder, URL with `/` | its `index` file, 200 |
| no index file | the listing (`Autoindex.hpp`) if `autoindex on`, otherwise 404 |
| index there but not readable | 403 |
| a file with `/` at the end (`/style.css/`) | 404 |
| missing / not readable / location without `root` | 404 / 403 / 404 |
| the file cannot be opened (e.g. out of fds) | 500 |

A folder without an index file is 404, not nginx's 403: the 42 tester requires it
(`GET /directory/Yeah`). An index that exists but cannot be read stays 403.

The 301 matters for relative links: on `/gallery` a link to `one.txt` resolves to
`/one.txt`, on `/gallery/` to `/gallery/one.txt`. The whole file is read into memory
(`readFile()`), which suits the sizes this server serves.

### DELETE on files

`deleteFile()` (`Delete.hpp`) answers a DELETE that is not CGI, from `route.file`.
Checked by `tests/unit/delete.cpp` and `tests/py/test_upload.py`.

| Request | Answer |
|---|---|
| a regular file | removed, 204, no body |
| missing, or a path through a file (`/a.txt/x`) | 404 |
| a folder, with or without `/` at the end | 403, nothing removed |
| a file with `/` at the end (`/a.txt/`) | 404, as for GET |
| the folder holding the file is not writable | 403 |
| location without `root` | 404 |
| the removal fails anyway | 500 |

- **The folder decides, not the file.** Removing a name changes the folder that holds
  it, so the check is `access(folder, W_OK | X_OK)`; an unreadable file in a writable
  folder is removed, as `rm` and nginx do.
- **Any file under the location's `root`**, not only uploads: `allow_methods` is the
  authorisation, and `resolvePath()` keeps the file inside the root.
- **Folders are never removed.** nginx's dav module would delete one sent with a `/`;
  this server answers 403, so a folder can never be emptied by mistake.
- **`std::remove()`**, from `<cstdio>`: `unlink` is not in the subject's list, and
  nothing on it removes a file. `std::remove` is C++98, like `std::time` for timeouts.

### `root` semantics

The subject's example is **alias** semantics, not nginx's `root`:

> if URL `/kapouet` is rooted to `/tmp/www`, URL `/kapouet/pouic/toto/pouet` will search
> for `/tmp/www/pouic/toto/pouet`.

The location prefix is **stripped**. Real nginx `root` would yield
`/tmp/www/kapouet/pouic/toto/pouet`. Follow the subject.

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
  webserv.hpp                                            shared constants
  config/   Config.hpp  ServerConfig.hpp  LocationConfig.hpp  Listener.hpp
            ConfigParser.hpp  ConfigTokenizer.hpp  ConfigDump.hpp     (A)   exists
  net/      Socket.hpp  EventLoop.hpp  Connection.hpp                  (B)   exists
  http/     HttpRequest.hpp  RequestHandler.hpp  HttpResponse.hpp    (C)   exists
            HttpStatus.hpp  ErrorPage.hpp  HttpUtils.hpp  FileUtils.hpp
            Uri.hpp  Route.hpp
            StaticFile.hpp  Upload.hpp  Delete.hpp  GET, POST, DELETE (C)   exists
            Cgi.hpp        CgiTarget, environment, output parsing    (C)   exists
  net/      CgiProcess.hpp running a CgiJob: pipes, fork, kill, reap (B)   exists
  bonus/    Session.hpp  SessionHandler.hpp  webserv_bonus.hpp       sessions, make bonus
src/
  config/  net/  http/  bonus/  main.cpp
tests/
  run_tests.py  runs everything below (python3, standard library only)
  run_tester.py the 42 tester on configs/tester.conf and YoupiBanane/
  py/       the Python suite, see TESTING.md
  configs/  valid/, invalid/ and warn/ fixtures
  cgi/      scripts for the CGI checks; cgi_tester, tester: the 42 binaries
  unit/     config.cpp  matching.cpp  paths.cpp  listener.cpp  loop.cpp
            connection.cpp  http_request.cpp  handler.cpp
            http_response.cpp  uri.cpp  routing.cpp  cgi.cpp
            static_file.cpp  autoindex.cpp  upload.cpp  delete.cpp
            session.cpp  - run by tests/py/test_unit.py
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

## 9. Subject requirement → owner

| Requirement (subject §) | Owner |
|---|---|
| Config file as argument or default path (IV.1) | A |
| Interface:port pairs, multiple ports, different content (IV.3) | A + B |
| Error page configuration (IV.3) | A |
| Default error pages when none provided (IV.1) | C |
| `client_max_body_size` (IV.3) | A defines, C enforces |
| Accepted methods per route (IV.3) | A defines, C enforces |
| HTTP redirection (IV.3) | A defines, C emits |
| Route → directory mapping (IV.3) | A |
| Directory listing on/off (IV.3) | A defines, C generates |
| Default file for a directory (IV.3) | A defines, C resolves |
| Upload authorisation and storage location (IV.3) | A defines, C stores |
| CGI by file extension (IV.3) | A defines, C describes the job, B runs it |
| Single `poll()`, non-blocking, no `errno` after I/O (IV.1) | **B alone** |
| Never hang indefinitely (IV.1) | B |
| Handle client disconnections (IV.1) | B |
| Browser compatibility (IV.1) | C |
| Accurate status codes (IV.1) | C |
| GET, POST, DELETE (IV.1) | C |
| Fully static website (IV.1) | C |
| File upload (IV.1) | C |
| Resilience under stress (IV.1) | B |
| Never crash, even on OOM (II) | all |
| Makefile, C++98, `-Wall -Wextra -Werror` (II) | all |
| README (V) | all |
| Cookies and sessions, bonus (VI) | C, bonus build |
| Multiple CGI types, bonus (VI) | A maps extensions, C picks the interpreter |

