# Net module — sockets, connections, the event loop

How the server listens, accepts clients, and moves bytes without ever blocking.
Companion to [CONFIG_MODULE.md](CONFIG_MODULE.md); module boundaries are in
[ARCHITECTURE.md](ARCHITECTURE.md).

---

## The three classes

```
  Socket        one listening door        owns the fd from socket()+bind()+listen()
  Connection    one connected client      owns the fd from accept(), two buffers, a parser
  EventLoop     the only place that waits owns every Socket and Connection, calls poll()
```

```
  EventLoop
  |
  +-- _handler      : RequestHandler           one per process, built from the Config (http)
  |
  +-- _sockets      : vector<Socket*>          one per Config::listeners() (wildcard-collapsed)
  |                                             127.0.0.1:8080  0.0.0.0:8081  0.0.0.0:8082
  |
  +-- _connections  : map<fd, Connection*>     grows on accept(), shrinks on close
                         |
                         +-- _client  : Client       local: address the client reached (getsockname)
                         |                           peer:  address it came from (accept)
                         +-- _request : HttpRequest  the parser of the request in progress
                         +-- _in      : string       bytes received, not yet given to the parser
                         +-- _out     : string       bytes to send, not yet sent
                         +-- _close   : bool         the last response asked to close
                         +-- _readClosed : bool      the client half-closed
                         +-- _lastActivity           idle timer: reset on every byte
                         +-- _requestStart           request deadline: 0 when no request is open
```

`Config` is read-only input. `Listener` comes from the config module; the net module
never includes anything else from it. From the http module it uses exactly the B/C
contract (ARCHITECTURE.md section 4): `HttpRequest`, `RequestHandler`, `Client`,
`HandlerResult`.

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
  |  1. buildPollSet
  |       listeners     -> POLLIN
  |       connections   -> POLLIN unless the client half-closed,
  |                        and POLLOUT only if _out is not empty
  |
  |  2. poll(fds, count, timeout)           <-- the single poll() in the program
  |
  |  3. dispatch, for every fd that poll marked ready
  |       listener readable   -> accept()  -> new Connection, set O_NONBLOCK;
  |                              peer from accept(), local from getsockname()
  |       connection error    -> close it
  |       connection readable -> recv() once
  |                              bytes   -> append to _in, serveRequest
  |                              0 bytes -> half-close: stop reading
  |                              finished()? -> close it
  |       connection writable -> send() once from _out, erase what went out
  |                              _out empty -> serveRequest (a pipelined request may wait)
  |                              finished()? -> close it
  |
  |  4. checkTimeouts  -> request deadline passed: queue a 408
  |                       idle too long, no request open: close it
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
  every fd is O_NONBLOCK                            fcntl(fd, F_SETFL, O_NONBLOCK), the only form allowed
  poll() has a timeout (1 s)                        so idle connections get swept even when nothing happens
```

---

## Serving a request

`serveRequest` is the seam between the loop and the http module. It moves `_in` into
the parser and, once the request is whole or refused, asks the handler for the answer.

```
  serveRequest(connection)
  |
  |  last response asked to close?        -> drop _in, answer nothing more
  |  _out not empty, or _in empty?         -> return; bytes wait in _in
  |  beginRequest()                       -> the request deadline starts
  |  feed(_in), _in emptied
  |    HeadersDone -> setMaxBodySize(handler.bodyLimit())   location's limit, 413 early
  |                   feed(NULL, 0)                          resume with the body
  |    Incomplete  -> return; wait for more bytes
  |    Complete / Error
  |  queueResult(handler.handle())        -> response appended to _out; close? markClose
  |  endRequest()                         -> the request deadline stops
  |  _in = takeLeftover()                 -> bytes after this request: the next one
  |  reset()                              -> parser ready for it
  v
```

**One request at a time.** The next request is parsed only once the previous response
has left `_out`; `onWritable` calls `serveRequest` again when it drains. Responses to a
pipelining client therefore go out in order, and at most one is buffered per connection.

**Keep-alive is C's decision.** `HandlerResult::close` follows the request: HTTP/1.1
stays open unless `Connection: close`, HTTP/1.0 closes unless `Connection: keep-alive`,
a refused request (400, 413, ...) always closes. The loop only applies it.

**When a connection is done** - `Connection::finished()`:

```
  _out empty  AND  ( the last response asked to close   OR   the client half-closed )
```

A half-closed client still gets every answer it is owed, including pipelined requests
already in `_in`; once nothing is left to send, what remains can never become a
request, so the connection closes.

**`CgiPending`** - CGI pipes are not polled yet (#18). Until then, a script the handler
started is killed and reaped, both pipe fds are closed, and the client gets
`finishCgi()`'s answer: nothing leaks, no zombie. With #18 the script stays pending and
`finished()` must also wait for it.

---

## Two clocks

```
  idle timer         _lastActivity   reset by every recv and send
                     > CLIENT_TIMEOUT_SEC (60 s)    -> close, no answer
  request deadline   _requestStart   first byte of a request reaching the parser
                                     until handle() answers it
                     > REQUEST_TIMEOUT_SEC (30 s)   -> 408, close once sent
```

The idle timer alone cannot catch a client that trickles a byte every few seconds: each
byte resets it. The deadline is not reset by new bytes, so a request that is not
received in full within 30 s gets 408 however slowly it arrives. The 408 is built by
`RequestHandler::timeout()`: the loop never writes HTTP.

The idle timer catches everything else - a connection silent between keep-alive
requests, or a client that stops reading its answer. Nothing is in progress there, so
it closes without a word, as nginx does after `keepalive_timeout`.

Bytes waiting in `_in` behind a response do not start the deadline: the request has
not reached the parser yet.

---

## Lifetime of a connection

```
  client                          EventLoop                          state
  ------                          ---------                          -----
  connect  ------------------->   listener POLLIN -> accept()        _connections += fd
  "GET /a HT" ---------------->   POLLIN -> recv -> feed             Incomplete, deadline on
  "TP/1.1\r\nHost: x\r\n\r\n" ->   POLLIN -> recv -> feed             Complete -> handle()
                                                                      _out = response, deadline off
           <-------------------   POLLOUT -> send -> _out drained     keep-alive: stay open
  "GET /b ...\r\n\r\n"          ->   POLLIN -> recv -> feed -> handle   _out = response
  "GET /c ...close\r\n\r\n"     ->   POLLIN -> recv -> waits in _in     _out not empty yet
           <-------------------   POLLOUT -> send -> _out drained     serveRequest: /c
           <-------------------   POLLOUT -> send -> _out drained     close asked -> fd removed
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
  dispatch, per event      the client whose event failed is closed; the others carry on
  checkTimeouts, per conn  same: a 408 that cannot be queued closes that client only
  run, per iteration       a failed buildPollSet is logged and the loop tries again
  main, last resort        report and exit 1 — never abort(), never a core dump
```

`acceptFrom` also guards the gap between `accept()` and the map insert: if allocation
fails there, the new fd is closed instead of leaked.

Proven by `run_tests.sh`: the server under `ulimit -v 64M` with `oom.conf`
(`client_max_body_size` 1 GB), one client sending a 300 MB body → that client is dropped
with `fd N: std::bad_alloc` logged, the server stays up and keeps answering. A body is
the one thing the parser buffers without a small fixed cap; a 300 MB request line or
header is refused with 414 / 431 after 8 KB. (Skipped under sanitizer builds, which
cannot start under a memory cap.)

---

## Not yet

- CGI pipe fds in the poll set (#18): a `CgiPending` answer is stopped and answered
  with `finishCgi()` for now (see *Serving a request*).
- Bounded buffers and back-pressure (#16): `_in` still grows while a response is
  pending, and a request body is limited only by `client_max_body_size`.
- Partial-send coverage (#16): needs a response larger than the socket buffer.

The handler behind the loop still answers with stub responses until #8 and #10 land;
nothing in the loop changes when they do.

---

## Testing

`tests/unit/loop.cpp` drives `runOnce()` directly with a real client socket: accept,
hang-up, a request split into three fragments, six concurrent clients, idle timeout,
stop; keep-alive, three pipelined requests answered in order, HTTP/1.0 with and without
keep-alive, 400 and 413 closing the connection, 408 for a client trickling one byte
every 100 ms, an idle keep-alive connection closed without an answer, half-close after
pipelined and after unfinished requests. `setRequestTimeout()` and `setIdleTimeout()`
shorten the clocks so these run in seconds. The tests check the transport (status,
`Content-Length` framing, `Connection`, open or closed), not the stub's body.

`tests/run_tests.sh` runs the real binary: HTTP over `/dev/tcp`, curl reusing a
keep-alive connection, 400 without `Host`, `SIGINT` -> 0, ports released, port
conflict -> 1, out of memory.
