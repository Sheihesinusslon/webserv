# Net module — sockets, connections, the event loop

---

## The classes

```
  Socket        one listening door        owns the fd from socket()+bind()+listen()
  Connection    one connected client      owns the fd from accept(), its buffers and parser
  CgiProcess    one running CGI script    owns its pid and the server's ends of its two pipes
  EventLoop     the only place that waits owns every Socket and Connection, calls poll()
```

```
  EventLoop
  |
  +-- _handler      : RequestHandler           answers requests (http module), one for all
  +-- _sockets      : vector<Socket*>          one per Config::listeners() (wildcard-collapsed)
  |                                             127.0.0.1:8080  0.0.0.0:8081  0.0.0.0:8082
  +-- _connections  : map<fd, Connection*>     grows on accept(), shrinks on close
  |                      |
  |                      +-- _client   who: local and peer address
  |                      +-- _request  the HTTP parser for the current request
  |                      +-- _in       bytes received, not parsed yet
  |                      +-- _out      bytes to send; _sent: how many already went
  |                      +-- _close, _readClosed     when to hang up
  |                      +-- _drain, _lingerStart    lingering close after a refused body
  |                      +-- _lastActivity, _requestStart, _inBody   the clocks
  |                      +-- _cgi      the running script, if any (CgiProcess*)
  +-- _orphans      : vector<CgiProcess*>      answered scripts still to be reaped
  +-- _owners       : vector<PollOwner>        what each poll entry belongs to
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
  |                        CGI pipes: script's stdin for write, its stdout for read
  |
  |  2. poll()             <-- the single poll() in the program
  |
  |  3. for every fd poll marked ready
  |       new client       accept() it, remember both addresses
  |       readable         recv() once -> serve the request
  |       writable         send() once -> when _out is empty, serve the next request
  |       error / done     close it
  |       CGI pipe         write() or read() once; stdout at EOF -> answer
  |
  |  4. checkTimeouts      headers too slow or body stalled -> 408; silent too long ->
  |                        close; script silent too long -> killed, 504; lingering
  |                        too long -> close; reap answered scripts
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
  ... nor after read or write on a CGI pipe         <= 0 means that pipe is done: close it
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
half-closes still gets every answer it is owed first. After a refused body the close
lingers, see below.

### Lingering close

A request refused before its body was read (413 from `Content-Length`, a bad chunk, a
408 during an upload) cannot simply be answered and closed: the body still arriving
sits unread, the kernel answers it with a reset, and the client often loses the error
page with it. Before this, 198 of 200 raw 2 MB POSTs over the limit got
`Connection reset by peer` instead of the 413.

```
  refused, and the request announced a body (Content-Length or Transfer-Encoding)
        |   drainBeforeClose()
        v
  answer sent  ->  shutdown(SHUT_WR): FIN, the client sees the whole answer
        |
        v
  keep reading, drop what arrives  ->  close on EOF, after 5 s of silence
                                       (LINGER_TIMEOUT_SEC), or 30 s in all (LINGER_TIME_SEC)
```

This is nginx's `lingering_close`. Every other close stays immediate, so a client
sending endless headers is still dropped at once.

**CGI scripts.** The handler never starts a script: it returns a `CgiJob` (argv, env,
working directory - plain data) and the loop runs it, so every pipe and pid is owned by
the loop alone (ARCHITECTURE.md section 4). Next section.

---

## Running a CGI script

```
  handler: CgiPending{job}
        |
  startCgi       new CgiProcess (owned by the Connection) -> start():
                 pipe x2, O_NONBLOCK on the server's ends, fork
                   child: dup2 onto 0/1, close every fd of knownFds(), SIGPIPE default,
                          chdir, execve - or std::exit(1) with no output
                 failed -> finishCgi(CgiNotStarted); no body -> stdin closed at once
        |
  poll           script's stdin  POLLOUT -> writeSome(): next part of the body; closed
                                            after the last byte, or when write() fails
                                            (the script stopped reading)
                 script's stdout POLLIN  -> readSome(): append to the output
        |
  endCgi         stdout read() <= 0, or the CGI clock ran out
                 -> waitpid(WNOHANG) -> finishCgi(output, outcome) -> _out
                 -> the request is reset only now; a pipelined next request follows
```

**Which script an event is for.** Each pipe entry in the poll set carries the client's
fd and the script's id (`PollOwner`). An event is applied only if that client still
runs that very script. Without the id, a pipe closed earlier in the same pass could
have its number reused by a new script's `pipe()`, and the stale event would hit the
new pipe.

**Pipes are not sockets.** When the script exits, its stdout reports `POLLHUP`, maybe
with data still unread; its stdin reports `POLLERR` once the script stops reading. So
any event on a pipe means "try once": `read()` or `write()` says what happened.

**Scripts that outlive their answer.** stdout reaches EOF while the script is still
exiting, or a script may close stdout and keep running. Either way the client is
answered at EOF and the script moves to `_orphans`; `checkTimeouts` reaps it, or kills
it at the CGI timeout. No zombie lives longer than one loop pass after exiting.

**What the child keeps.** Only stdin, stdout (the pipes) and stderr (the server's
log). Close-on-exec is not possible under the subject's `fcntl` rule, so the child
closes every fd the loop knows: listeners, clients, other scripts' pipes.

**Busy, not idle.** While a script runs, the connection reads nothing (back-pressure),
a half-close keeps it, and the idle timer does not apply: the CGI clock does.

**The client leaves.** Closing the connection deletes its `CgiProcess`, whose
destructor kills the script, reaps it and closes both pipes - the same path covers an
exception and shutdown. `poll()` reports a reset or hang-up even on a socket polled for
nothing, so a client that resets is noticed at once. A client that only half-closes
(FIN) cannot be told from one waiting for its answer; it is noticed when the answer is
sent, at the latest at the CGI timeout.

---

## Clocks

| clock | starts | reset by new bytes? | when it runs out |
|---|---|---|---|
| **idle timer** (60 s) | at every byte sent or received | yes | close quietly |
| **request deadline** (30 s) | at the first byte of a request | **no** for the headers; **yes** once the body starts | answer **408**, then close |
| **CGI clock** (30 s) | when a script starts | yes: any byte to its stdin or from its stdout | kill it, answer **504** |

Why a request deadline next to the idle timer: a client can send one byte every few seconds. Each byte resets the idle timer,
so on its own that timer would keep the connection open forever. The deadline does not
care about new header bytes: headers not complete after 30 s get 408.

**Bodies and scripts are timed by silence, not by length**, as nginx does
(`client_body_timeout`, `fastcgi_read_timeout`: the time between two reads). A fixed
deadline for the whole request cut off honest large uploads under load: the 42
tester's last test (20 clients x 5 POSTs of 100 MB through `cgi_tester`) got 408 for
every body that took more than 30 s to arrive, then 504 for every script that needed
more than 30 s to move 100 MB in and out. Now a body or a script that keeps moving is
never cut off; one that stalls for 30 s still is. The price, as in nginx: a client
trickling a body one byte at a time keeps its connection. The headers' fixed deadline
still drops header slowloris clients, and fd exhaustion is handled (section
*Limits*).

A bigger `RECV_CHUNK_SIZE` (64 KB instead of 8 KB) was tried and did not help: the 20
uploads finished no faster, and pipelined requests cost more copies per read.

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
                    ->  closeAll(): every Connection (and its script: killed, reaped),
                        every answered script still running, then every Socket  ->  exit 0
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
fails there, the new fd is closed instead of leaked. A script is owned by its
`Connection` from the moment it exists, so closing a failed client also kills and
reaps its script. In the CGI child nothing allocates: `argv` / `envp` are built before
`fork`.

Proven by `tests/py/test_resources.py`: the server runs with a 64 MB memory cap and a client sends a
300 MB body (`oom.conf` allows bodies that large). That client is dropped with
`std::bad_alloc` logged; the server stays up and keeps answering others. (Skipped under
sanitizer builds, which cannot start under a memory cap.)

---

## Limits

What one client can make the server hold, and what happens when the process runs out
of fds.

```
  request line             parser: 8 KB -> 414, then close
  headers                  parser: 8 KB for all lines together -> 431, then close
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

## Testing

`tests/unit/loop.cpp` drives the loop directly with real client sockets:

- connect, disconnect, a request in pieces, six clients at once, stop
- keep-alive, three pipelined requests answered in order, HTTP/1.0 with and without
  keep-alive
- 400 and 413 close the connection; a 2 MB body refused with 413 still goes through
  and the 413 arrives after it (lingering close)
- a client sending one byte every 100 ms gets 408; a body that keeps moving past the
  deadline is answered, one that stops gets 408
- a quiet keep-alive connection is closed without an answer
- half-close after several requests, and after an unfinished one
- a 12 MB upload; pipelining without reading (the client blocks, memory stays flat);
  an endless header line (dropped, memory flat); out of fds under a lowered
  `RLIMIT_NOFILE` (no busy loop, served once fds free up); a burst of 200 clients
  leaving mid-request and mid-response (fd count back to where it was)
- CGI, through a stand-in handler that turns `/cgi/<name>` into a hand-made job
  (`/bin/cat`, `sleep`, `sh -c ...`) and echoes the outcome and the output: body in and
  out, no body, working directory, environment, missing interpreter, no argv, killed by
  a signal, no server socket in the child (`/proc/$$/fd`), a script that never reads
  its body, pipelined requests after scripts, 2 MB echoed in order, an endless script
  -> timed out while another client is served, a script that keeps writing past the
  timeout -> not killed, a script that closes stdout and keeps
  running (answered at once, reaped at the timeout), 20 clients resetting mid-script
  (no child left, fd count back), shutdown with a script running (no child left)

The test's own client sockets are close-on-exec: client and server share one process
there, and a script would otherwise inherit the client ends, which no server could
close.

`tests/unit/connection.cpp` sends a 12 MB answer through a socket with a 16 KB buffer:
every byte arrives in order, over hundreds of writes.

The clocks are shortened in tests so they run in seconds. The checks look at the
transport (status line, `Content-Length`, open or closed), not at the page content.

`tests/py/` runs the same behaviour through the real binary: see
[TESTING.md](TESTING.md).
