# Net module — sockets, connections, the event loop

Owns every file descriptor and child process. Moves bytes; never reads a header.

---

## The classes

```
  Socket        one listening socket      owns the fd from socket() + bind() + listen()
  Connection    one connected client      owns the fd from accept(), its buffers and parser
  CgiProcess    one running CGI script    owns its pid and the server's ends of its two pipes
  EventLoop     the only place that waits owns every Socket and Connection, calls poll()
```

```
  EventLoop
  +-- _handler      : const RequestHandler &   answers requests (http module)
  +-- _sockets      : vector<Socket*>          one per Config::listeners()
  +-- _connections  : map<fd, Connection*>     grows on accept(), shrinks on close
  |                      +-- _client   local and peer address
  |                      +-- _request  the HTTP parser of the current request
  |                      +-- _in, _out bytes received / to send (_sent: how many went)
  |                      +-- _close, _readClosed, _drain    when and how to hang up
  |                      +-- _lastActivity, _requestStart   the clocks
  |                      +-- _cgi      the running script, if any
  +-- _orphans      : vector<CgiProcess*>      answered scripts still to be reaped
  +-- _owners       : vector<PollOwner>        what each poll entry belongs to
```

The http module is reached only through the contract in ARCHITECTURE.md, *Contracts*:
feed bytes to the parser, ask the handler for an answer.

---

## Startup

For each listener: `getaddrinfo` -> `socket` -> `SO_REUSEADDR` -> `bind` ->
`O_NONBLOCK` -> `listen`. `getaddrinfo` handles IPv4, IPv6 and names in one call. A
bind failure is fatal: the error names the listener, the sockets already open are
closed, `main` exits 1.

---

## One iteration of the loop

```
  runOnce()
  |  1. build the poll set   listeners: read (not while out of fds)
  |                          clients: write while _out has bytes, otherwise read
  |                          CGI pipes: the script's stdin for write, its stdout for read
  |  2. poll()               the only call in the program, 1 s timeout
  |  3. for each ready fd    new client  accept(), remember both addresses
  |                          readable    recv() once -> feed the parser, maybe answer
  |                          writable    send() once -> all sent: serve the next request
  |                          error       close
  |                          CGI pipe    write() or read() once; stdout at EOF -> answer
  |  4. check the clocks     408, idle close, CGI 504, end of lingering, reap scripts
  v
  run() repeats until SIGINT / SIGTERM
```

## The rules it keeps (grade 0)

```
  poll() is called in exactly one place          grep "poll(" src/  -> 1 hit
  every read or write follows a poll() report    one call per report, then back to the loop
  errno is never read after recv/send/read/write the return value decides: < 0 close,
                                                 0 the client stopped sending (half-close)
  every fd is O_NONBLOCK                         fcntl(fd, F_SETFL, O_NONBLOCK), the only form allowed
  POLLOUT only when there is output              otherwise poll() would return at once, forever
  fork() only for CGI
```

`errno` is read after `accept()`, which is not a read or a write, to tell "out of fds"
apart (*Limits*).

---

## Serving a request

```
  bytes arrive -> _in -> parser -> complete? -> handler -> answer in _out -> sent
```

- **One request at a time.** While an answer is pending, the loop does not read from
  that client: new bytes wait in the kernel (back-pressure). Answers come back in the
  order of the requests.
- **Pipelining.** What follows a request in `_in` is served next.
- **The body limit is applied at `HeadersDone`**: a body too large gets 413 before it
  is read.
- **The handler decides keep-alive, the loop obeys.** A connection closes when nothing
  is left to send and the answer said close, or the client stopped sending; a client
  that half-closes still gets every answer it is owed.

### Lingering close

A request refused before its body was read (413 by `Content-Length`, a bad chunk, a 408
during an upload) cannot just be answered and closed: the body still arriving stays
unread, the kernel answers it with a reset, and the client often loses the error page.

```
  refused, and the request announced a body
        -> send the answer -> shutdown(SHUT_WR): the client sees all of it
        -> keep reading and dropping -> close on EOF, after 5 s of silence, or 30 s in all
```

Similar to nginx's `lingering_close`. Every other close stays immediate.

---

## Running a CGI script

The handler returns a `CgiJob` (argv, env, working directory); the loop runs it.

```
  startCgi   CgiProcess, owned by the Connection: two pipes, O_NONBLOCK on the server's ends
             fork -> child: dup2 the pipes onto 0 and 1, close every fd the loop knows,
                    SIGPIPE back to default, chdir, execve; on failure exit(1), no output
             pipe or fork failed -> finishCgi(CgiNotStarted): 500
  poll       stdin  writable -> writeSome(): the next part of the body; closed after the
                                last byte, or when write() fails (the script stopped reading)
             stdout readable -> readSome(): append to the output
  endCgi     stdout at EOF, or the CGI clock ran out -> waitpid(WNOHANG)
             -> finishCgi(output, outcome) -> _out; only now the next request is read
```

- **Which script an event is for.** Each pipe entry carries the client's fd and the
  script's id (`PollOwner`). Without the id, a pipe closed earlier in the same pass could
  have its number reused by a new script, and the old event would hit the new pipe.
- **Pipes are not sockets.** stdout reports `POLLHUP` when the script exits, maybe with
  data still unread; stdin reports `POLLERR` when the script stops reading. So any event
  on a pipe means "try once": the return of `read()` or `write()` says what happened.
- **The child closes every fd the loop knows**: listeners, clients, other scripts'
  pipes. A script keeping them would keep clients connected and ports bound.
  Close-on-exec cannot do it: it is set with `F_SETFD`, which the subject's `fcntl` rule
  does not allow, and without `sysconf` / `getrlimit` the child cannot close "all fds up
  to the limit".
- **The output decides, not the exit code**, as in nginx. A death by a signal
  (`CgiCrashed`, 502) is reported only when `waitpid` already sees it at EOF; otherwise
  a script that died mid-answer leaves output the handler rejects (502).
- **Scripts that outlive their answer** (still exiting at EOF, or stdout closed early)
  move to `_orphans` and are reaped by the clock check, or killed at the CGI timeout.
- **Busy, not idle.** While a script runs the connection reads nothing, and the CGI
  clock replaces the idle timer.
- **The client leaves.** Closing the connection deletes its `CgiProcess`: the
  destructor kills the script, reaps it and closes both pipes. The same path covers an
  exception and shutdown.

---

## Clocks

| clock | starts | restarted by | runs out |
|---|---|---|---|
| **idle** (60 s) | every byte sent or received | every byte | close, no answer |
| **request** (30 s) | the first byte of a request | headers: nothing; body: each new part | **408**, close |
| **CGI** (30 s) | the script starts | a byte to its stdin or from its stdout | kill it, **504** |

The request clock exists because the idle timer alone would keep a client sending one
header byte every few seconds forever (slowloris).

---

## Shutdown and failures

```
  SIGINT / SIGTERM  a flag; run() stops after the current poll(), closes every
                    connection (and kills and reaps its script), every socket -> exit 0
  SIGPIPE           ignored: a client vanishing mid-send must not kill the process
```

**When something throws.** Only allocations throw (`bad_alloc`): growing a buffer or a
body, building the poll set, creating a `Connection`. Three catches, narrow to wide:

```
  per client       that client is closed, the others carry on
  per iteration    a failed poll set is logged, the loop tries again
  main             report and exit 1: never abort(), never a core dump
```

Between `accept()` and the map insert, a failed allocation closes the new fd instead
of leaking it. The CGI child allocates nothing: `argv` and `envp` are built before
`fork`.

---

## Limits

```
  request line   8 KB -> 414          headers   8 KB in all -> 431
  body           client_max_body_size of the location -> 413
  _in            one recv() (8 KB) at a time
  _out           one answer at a time
```

- **A client that never reads** fills its own socket buffers and blocks; the server's
  memory stays flat. The idle timer closes it.
- **Large answers.** `send()` takes what fits and an offset moves on; the sent part is
  not erased each time, which would copy the rest again.
- **Out of fds.** When `accept()` fails with `EMFILE` / `ENFILE`, the client stays in the
  backlog and the listener stays readable, so polling it would spin. The listeners leave
  the poll set until a connection closes, or for one poll timeout (1 s). Connected
  clients are served meanwhile.

---

## Testing

| file | checks |
|---|---|
| `tests/unit/loop.cpp`, connections | real client sockets, clocks shortened to seconds: keep-alive, pipelining, HTTP/1.0, half-close, 408 for slow headers and stalled bodies, the lingering close, a 12 MB upload, clients that never read, out of fds, 200 clients leaving mid-request |
| `tests/unit/loop.cpp`, CGI | a stand-in handler turns `/cgi/<name>` into a hand-made job (`/bin/cat`, `sleep`, `sh -c`): bodies both ways, environment, timeouts, crashes, no server fd in the child, no child left after resets or shutdown |
| `tests/unit/connection.cpp` | a 12 MB answer through a 16 KB socket buffer |

The stand-in handler works because `RequestHandler`'s methods are virtual. The same
through the real binary: `tests/py/test_server.py` (start, stop, keep-alive,
`default.conf`) and `test_resources.py` (memory cap, 16 fds), see
[TESTING.md](TESTING.md).
