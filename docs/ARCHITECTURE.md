# webserv — architecture

An HTTP/1.1 server in C++98: one process, one `poll()`, a config in the style of
nginx's `server` blocks. This page is the overview; each module has its own document.

| module | owns | document |
|---|---|---|
| A - config | reads and checks the config; picks the server and location; maps a URL to a file | [CONFIG_MODULE.md](CONFIG_MODULE.md) |
| B - net | every socket, pipe and child process; the event loop and its clocks | [NET_MODULE.md](NET_MODULE.md) |
| C - http | parses requests, routes them, builds the answers: GET, POST, DELETE, CGI, sessions | [HTTP_MODULE.md](HTTP_MODULE.md) |
| tests | C++ unit tests, the Python suite, the 42 tester, stress runs | [TESTING.md](TESTING.md) |

---

## The rules that shape everything

The subject (IV.1) allows **one `poll()`** for all client I/O, listening sockets
included; no read or write without it; no `errno` after a read or write. Breaking any
of these is a grade of 0, so the design follows from them:

> **Only B touches a socket or pipe fd.** A and C are pure: bytes in, bytes out.

A and C are therefore tested without any network, and every grade-0 rule lives in
`src/net/`. Regular disk files are exempt from `poll()` by the subject: C reads pages and
writes uploads directly, and refuses anything that is not a regular file, since a FIFO
would block.

The second grade-0 rule (II): never crash, even out of memory. The loop catches per
client, per iteration, and `main` catches last (NET_MODULE.md, *Shutdown and failures*).

---

## Module map

```
                       config/default.conf
                                |
                                v
                    +-----------------------+
                    |   A. CONFIG           |  parse, validate,
                    |                       |  match server and location
                    +-----------------------+
                       |                 ^
        listeners()    |                 |  matchServer() / matchLocation()
        (host:port)    v                 |
   network       +----------------------------+
   <----------->  |  B. NET                   |  sockets, the single poll(),
   sockets        |                           |  connections, timeouts, CGI processes
                  +----------------------------+
                       |                 ^
        request bytes  v                 |  response bytes, or a CGI job
                    +-----------------------+
                    |   C. HTTP             |  parse, route, answer:
                    |                       |  GET / POST / DELETE / CGI
                    +-----------------------+
                                |
                                v
                         disk files
```

A never sees a socket. C never sees a socket. B never reads a header.

---

## Contracts

### What A answers

Declared in `include/config/`. The model is built once by `load()` and read-only after.

```cpp
bool                  Config::load(const std::string &path);
const std::vector<Listener> &Config::listeners() const;       // sockets to open
const ServerConfig   *Config::matchServer(const Listener &local, const std::string &host) const;
const LocationConfig *ServerConfig::matchLocation(const std::string &path) const;
std::string           ServerConfig::errorPage(int code) const;
std::string           LocationConfig::resolvePath(const std::string &uri) const;
```

- Several `server` blocks may share a `host:port`, so a listener leads to a list of
  candidates; C picks one per request by the `Host` header.
- `resolvePath()` does no disk I/O: whether the file exists is C's business.
- A path missing on disk is a warning, not an error (CONFIG_MODULE.md, *Paths on disk*).

### Between B and C

Declared in `include/http/HttpRequest.hpp` and `include/http/RequestHandler.hpp`.

```cpp
// the parser: one per connection, owned by B
HttpRequest::State HttpRequest::feed(const char *data, size_t n);  // Incomplete | HeadersDone | Complete | Error
void               HttpRequest::setMaxBodySize(size_t limit);

// the handler: one for the process, built from the Config
size_t        RequestHandler::bodyLimit(const HttpRequest &, const Client &) const;
HandlerResult RequestHandler::handle(const HttpRequest &, const Client &) const;
HandlerResult RequestHandler::timeout(const HttpRequest &, const Client &) const;
HandlerResult RequestHandler::finishCgi(const HttpRequest &, const Client &,
                                        const std::string &output, CgiOutcome) const;
```

`Client` holds both addresses of the socket: `local` (the one reached: picks the server)
and `peer` (the client's: CGI `REMOTE_ADDR`). The answer is a `HandlerResult`:

| kind | carries | B does |
|---|---|---|
| `Respond` | the serialized response; `close` | sends it; closes afterwards if `close` |
| `CgiPending` | a `CgiJob`: `argv`, `env`, `dir`, plain data | runs the script in the same `poll()`, then calls `finishCgi()`, which returns `Respond` |

**The body limit is known only after the headers.** `client_max_body_size` depends on
the location, which depends on `Host` and the path. So `feed()` stops at `HeadersDone`;
B asks `bodyLimit()`, sets it, and resumes. A body over the limit is refused with 413
before it is read.

```cpp
State s = request.feed(data, n);
if (s == HttpRequest::HeadersDone)
{
    request.setMaxBodySize(handler.bodyLimit(request, client));
    s = request.feed(NULL, 0);
}
if (s == HttpRequest::Complete || s == HttpRequest::Error)
    result = handler.handle(request, client);
```

**Keep-alive is C's decision** (it depends on headers), B obeys. A request that never
completes gets `timeout()`: a 408 (NET_MODULE.md, *Clocks*).

**CGI never blocks `handle()`.** C only describes the script (`CgiJob`); B forks it,
moves the bytes through its pipes in the same `poll()`, and hands the output back to
`finishCgi()`, which builds the answer. Every fd and pid has one owner, B, from creation
to close. How B runs it: NET_MODULE.md, *Running a CGI script*; which script and what
environment: HTTP_MODULE.md, *CGI*.

**Sessions** `webserv_bonus` gives the loop a `SessionHandler`, a subclass of
`RequestHandler`, chosen by a typedef in `main.cpp` (`-DBONUS`). The loop only sees a
`const RequestHandler &`, so nothing changes on B's side (HTTP_MODULE.md, *Sessions*).

---

## Life of a request

1. **B** — `poll()`: a listener is readable, `accept()`; later the client is readable,
   `recv()` once.
2. **C** — `feed()` the bytes; at `HeadersDone` the body limit is set.
3. **C** — clean the path: query split off, `%xx` decoded, `.` and `..` resolved
   (bad: 400).
4. **A** — pick the server (address + `Host`), then the location (longest prefix;
   none: 404).
5. **C** — the location's rules: redirect, allowed method (405), path inside `root`
   (403).
6. **C** — the handler: CGI by extension, else GET, POST or DELETE.
7. **B** — `poll()`: the client is writable, `send()` part of the answer; repeat.
8. **B** — keep the connection or close it, as C decided; serve a pipelined request.

Steps 2 to 6 in detail: [HTTP_MODULE.md](HTTP_MODULE.md).

---

## Where we differ from nginx

nginx is the reference for headers, status codes and keep-alive. These choices are
deliberate:

| choice | why | details |
|---|---|---|
| `root` strips the location prefix (nginx's `alias`) | the subject's `/kapouet` example | CONFIG_MODULE.md |
| a location prefix must end on `/`: `/assets` does not match `/assetsfoo` | no surprise matches | CONFIG_MODULE.md |
| the default server is the block without `server_name` | order-independent | CONFIG_MODULE.md |
| `return` only redirects (301-308); sizes are plain bytes | what the subject asks | CONFIG_MODULE.md |
| a location without `allow_methods` accepts GET only | a forgotten line never makes a location writable | HTTP_MODULE.md |
| a folder without an index file is 404, not 403 | the 42 tester | HTTP_MODULE.md |
| a CGI URL with no file behind it still runs the interpreter | the 42 tester (`cgi_tester`) | HTTP_MODULE.md |
| an empty `PATH_INFO` is set to the script's path | the 42 `cgi_tester` | HTTP_MODULE.md |

---

## Files

```
Makefile          make, make bonus (webserv_bonus), make test
config/           default.conf: what the evaluation starts
include/, src/    the same tree:
  main.cpp        arguments, load the config, run the loop
  webserv.hpp     shared constants: limits, timeouts, defaults
  config/  (A)    Config  ServerConfig  LocationConfig  Listener
                  ConfigTokenizer  ConfigParser  ConfigDump
  net/     (B)    EventLoop  Socket  Connection  CgiProcess
  http/    (C)    HttpRequest  RequestHandler  Route  Uri
                  HttpResponse  HttpStatus  ErrorPage
                  StaticFile  Autoindex  Upload  Delete  Cgi
                  FileUtils  HttpUtils
  bonus/          Session  SessionHandler  webserv_bonus.hpp
www/              the demo site for default.conf, see www/README.md
tests/            unit/ (C++), py/ (Python suite), configs/, cgi/, the 42 testers
docs/             these documents, the subject, the slides
```

`Listener` lives in `config/`: A produces it, B only uses it, so B depends on A and
never the reverse.

```
./webserv [file]        serve; default file: config/default.conf
./webserv -t [file]     check the config: warnings and verdict on stderr, exit 0 / 1  (nginx -t)
./webserv -T [file]     check and print the parsed config                          (nginx -T)
```
