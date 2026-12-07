# Net module — sockets, connections, the event loop

How the server listens, accepts clients, and moves bytes without ever blocking.
Companion to [CONFIG_MODULE.md](CONFIG_MODULE.md); module boundaries are in
[ARCHITECTURE.md](ARCHITECTURE.md).

---

## The three classes

```
  Socket        one listening door        owns the fd from socket()+bind()+listen()
  Connection    one connected client      owns the fd from accept(), its buffers and parser
  EventLoop     the only place that waits owns every Socket and Connection, calls poll()
```

```
  EventLoop
  |
  +-- _handler      : RequestHandler           answers requests (http module), one for all
  +-- _sockets      : vector<Socket*>          one per Config::listeners() (wildcard-collapsed)
  |                                             127.0.0.1:8080  0.0.0.0:8081  0.0.0.0:8082
  +-- _connections  : map<fd, Connection*>     grows on accept(), shrinks on close
                         |
                         +-- _client   who: local and peer address
                         +-- _request  the HTTP parser for the current request
                         +-- _in       bytes received, not parsed yet
                         +-- _out      bytes to send; _sent: how many already went
                         +-- _close, _readClosed     when to hang up
                         +-- _lastActivity, _requestStart   the two clocks
```

`Config` is read-only input. `Listener` comes from the config module; the net module
never includes anything else from it. The http module is reached through a small
contract (ARCHITECTURE.md section 4): the loop feeds bytes to the parser and asks the
handler for an answer. It never reads a header itself.

---

## Startup

```
  Config::listeners()
        |
        v            for each host:port
  Socket::open()     getaddrinfo -> socket -> SO_REUSEADDR -> bind -> O_NONBLOCK -> listen
        |
        v
  EventLoop::run()
```

`getaddrinfo` handles IPv4, IPv6 and hostnames in one call. IPv6 hosts arrive from the
config with brackets (`[::1]`); `Socket` strips them before resolving.

A bind failure is fatal at startup: `open()` returns `false`, `error()` names the
listener and the reason, main exits 1. Sockets already opened are released.

---

## One iteration of the loop

```
  runOnce(timeout)
  |
  |  1. buildPollSet       listeners: read (not while out of fds)
  |                        clients: write while _out has bytes, otherwise read
  |
  |  2. poll()             <-- the single poll() in the program
  |
  |  3. for every fd poll marked ready
  |       new client       accept() it, remember both addresses
  |       readable         recv() once -> serve the request
  |       writable         send() once -> when _out is empty, serve the next request
  |       error / done     close it
  |
  |  4. checkTimeouts      too slow to send a request -> 408; silent too long -> close
  |
  v
  run() repeats this until a stop is requested
```

Every read and write happens *only* because `poll()` said that fd was ready. Each call
does one `recv` or one `send`, then returns to the loop. Nothing ever waits on a client.

---

## Rules the loop keeps (the grade-0 ones)

```
  poll() is called in exactly one place            grep "poll(" src/  -> 1 hit
  recv/send/accept exist only in net/               nothing else touches a socket
  errno is never read after recv or send            < 0 means "close"; 0 is a half-close:
                                                    answer what is owed, then close
  POLLOUT is requested only when there is output    otherwise poll() returns instantly forever
  POLLIN is not requested while output is pending   back-pressure, see Limits
  every fd is O_NONBLOCK                            fcntl(fd, F_SETFL, O_NONBLOCK), the only form allowed
  poll() has a timeout (1 s)                        so idle connections get swept even when nothing happens
```

---

## Serving a request

```
  bytes arrive -> _in -> parser -> request complete? -> handler -> response in _out -> sent
```

The key points:

- **One request at a time.** While a response is still being sent, the loop does not
  read from that client at all; new bytes wait in the kernel. The next request is
  parsed only after the current answer is gone. Answers therefore always come back in
  the order the requests were sent.
- **Pipelining works.** If a client sends several requests at once, whatever follows
  the first request goes back into `_in` and is served next.
- **The body limit is applied early.** As soon as the headers are in, the loop asks the
  handler for the location's `client_max_body_size`. A body that is too large gets 413
  before it is read.
- **The handler decides keep-alive, the loop obeys.** HTTP/1.1 stays open unless the
  client says `Connection: close`; HTTP/1.0 closes unless it says `keep-alive`; an
  invalid request always closes.

**When does a connection close?** When nothing is left to send, and either the last
answer asked to close or the client has stopped sending (half-close). A client that
half-closes still gets every answer it is owed first.

**CGI scripts.** The handler never starts a script: it returns a `CgiJob` (argv, env,
working directory - plain data) and the loop runs it, so every pipe and pid is owned by
the loop alone (ARCHITECTURE.md section 4). For now the loop does not run jobs yet: it
answers at once with `finishCgi(.., CgiNotStarted)`, a 500.

---

## Two clocks

| clock | starts | reset by new bytes? | when it runs out |
|---|---|---|---|
| **idle timer** (60 s) | at every byte sent or received | yes | close quietly |
| **request deadline** (30 s) | at the first byte of a request | **no** | answer **408**, then close |

Why two: a client can send one byte every few seconds. Each byte resets the idle timer,
so on its own that timer would keep the connection open forever. The deadline does not
care about new bytes: a request that is not complete after 30 s gets 408.

The idle timer handles everything else: a keep-alive connection that goes quiet, or a
client that stops reading. No request is in progress there, so there is nobody to
answer and the connection just closes, as nginx does.

The 408 answer itself is written by the http module; the loop never writes HTTP.

---

## Lifetime of a connection

```
  client                         server
  ------                         ------
  connect                  ->    accept
  "GET /a HT"              ->    parser: not complete yet
  "TP/1.1 ... \r\n\r\n"    ->    complete -> answer /a
                           <-    response /a              (stays open: keep-alive)
  "GET /b ..." "GET /c ... Connection: close"
                           ->    answer /b; /c waits in _in
                           <-    response /b
                                 /b sent -> answer /c
                           <-    response /c              (asked to close -> closed)
```

---

## Shutdown

```
  SIGINT / SIGTERM  ->  handler sets a flag  ->  run() notices after the current poll()
                    ->  closeAll(): every Connection, then every Socket  ->  exit 0
  SIGPIPE           ->  ignored: a client vanishing mid-send must not kill the process
```

---

## When something throws

The only things that throw in the loop are allocations (`bad_alloc`): growing a buffer
or a request body, building the poll set, creating a `Connection`. Three catches,
narrow to wide:

```
  per client               the client that failed is closed; the others carry on
                           (both when handling its event and when checking its timers)
  run, per iteration       a failed buildPollSet is logged and the loop tries again
  main, last resort        report and exit 1 — never abort(), never a core dump
```

`acceptFrom` also guards the gap between `accept()` and the map insert: if allocation
fails there, the new fd is closed instead of leaked.

Proven by `run_tests.sh`: the server runs with a 64 MB memory cap and a client sends a
300 MB body (`oom.conf` allows bodies that large). That client is dropped with
`std::bad_alloc` logged; the server stays up and keeps answering others. (Skipped under
sanitizer builds, which cannot start under a memory cap.)

---

## Limits

What one client can make the server hold, and what happens when the process runs out
of fds.

```
  request line, headers    parser: 8 KB each -> 414 / 431, then close
  body                     parser: client_max_body_size of the location -> 413
  _in                      at most one recv() (8 KB): see back-pressure below
                           MAX_INPUT_BUFFER is a backstop -> close
  _out                     one answer at a time
```

**Back-pressure.** `Connection::wantsRead()` is false while `_out` holds an answer. A
client that pipelines requests without reading the answers fills its own socket
buffers and then blocks; the server's memory stays flat. When the answer is gone the
loop reads again. A client that never reads at all is closed by the idle timer.

**Large answers.** `sendSome()` sends what fits and moves an offset (`_sent`). The sent
part is not erased after every write, which would copy the rest of a large answer
each time.

**Out of fds.** When `accept()` fails with `EMFILE` / `ENFILE`, the client stays in the
kernel's backlog and the listener stays readable: polling it would return at once,
forever. So the listeners are left out of the poll set until a connection closes, or
for one quiet poll timeout (1 s), then `accept()` is tried again. Clients already
connected are served normally meanwhile. (`errno` is read after `accept()`, which the
subject allows; never after `recv` / `send`.)

---

## Still to do

- **CGI (#18):** run a `CgiJob` - `pipe`, `fork`, child setup, `execve` - and move its
  stdin and stdout through the same `poll()`; kill on timeout or client loss, always
  `waitpid`. A pending script must count as "busy" for back-pressure, as pending output
  does now, and the request must live until `finishCgi()`.

The handler behind the loop still returns placeholder answers; the loop does not change
when the real ones arrive.

---

## Testing

`tests/unit/loop.cpp` drives the loop directly with real client sockets:

- connect, disconnect, a request in pieces, six clients at once, stop
- keep-alive, three pipelined requests answered in order, HTTP/1.0 with and without
  keep-alive
- 400 and 413 close the connection
- a client sending one byte every 100 ms gets 408
- a quiet keep-alive connection is closed without an answer
- half-close after several requests, and after an unfinished one
- a 12 MB upload; pipelining without reading (the client blocks, memory stays flat);
  an endless header line (dropped, memory flat); out of fds under a lowered
  `RLIMIT_NOFILE` (no busy loop, served once fds free up); a burst of 200 clients
  leaving mid-request and mid-response (fd count back to where it was)

`tests/unit/connection.cpp` sends a 12 MB answer through a socket with a 16 KB buffer:
every byte arrives in order, over hundreds of writes.

The clocks are shortened in tests so they run in seconds. The checks look at the
transport (status line, `Content-Length`, open or closed), not at the page content.

`tests/run_tests.sh` runs the real binary: HTTP over `/dev/tcp`, curl reusing a
keep-alive connection, 400 without `Host`, `SIGINT` -> 0, ports released, port
conflict -> 1, out of memory, out of fds (`ulimit -n 16`, twenty clients: no busy loop,
answers again afterwards).
