// NET (part B): sockets, the single poll(), connections, timeouts, robustness.
QUIZ_BANK.net = [

	/* ---------------- basic ---------------- */

	{ mode: "basic", type: "single",
		q: "How many `poll()` calls are there in the whole program?",
		options: ["Exactly one, in the event loop", "One per client", "One per listening socket", "Two: one for reading, one for writing"],
		answer: 0,
		hint: "Listeners, clients and CGI pipes all share it.",
		explain: "One `poll()` watches everything: listeners, clients (read and write) and CGI pipes." },

	{ mode: "basic", type: "multi",
		q: "What goes into the single poll set?",
		options: [
			"The listening sockets",
			"Every client socket",
			"The pipes of running CGI scripts",
			"The error page files read from disk",
			"The config file"
		], answer: [0, 1, 2],
		hint: "Only things that can make you wait. Regular files never do.",
		explain: "Listeners, clients and CGI pipes. Regular disk files are exempt from `poll()`." },

	{ mode: "basic", type: "single",
		q: "`poll()` is called with a 1 s timeout instead of 'wait forever'. Why?",
		options: [
			"So the loop wakes up to check its timers even when no socket has any activity",
			"Because the subject forbids an infinite timeout",
			"To answer requests at most once per second",
			"To give the CPU to other processes"
		], answer: 0,
		hint: "A silent client never makes `poll()` return.",
		explain: "With no activity at all, `poll()` still returns every second, so idle connections, 408 deadlines and CGI timeouts get swept." },

	{ mode: "basic", type: "single",
		q: "Reading from a client fails (`recv()` returns -1). The subject forbids looking at `errno` to decide what to do. So what does the server do?",
		options: [
			"Closes that connection; the other clients are not affected",
			"Retries the read in a loop until it works",
			"Exits with an error",
			"Waits a second and tries again"
		], answer: 0,
		hint: "We only read after `poll()` said the socket was ready, so a failure is not a 'try again'.",
		explain: "A failed read or write simply ends that connection. Reading `errno` after read/write to adjust behaviour is a grade-0 rule, and we do not need it." },

	{ mode: "basic", type: "match",
		q: "Match each clock to what happens when it runs out.",
		left: "CLOCK", right: "WHEN IT RUNS OUT",
		pairs: [
			["Idle timer (60 s, reset by every byte)", "Close quietly, no answer"],
			["Request deadline (30 s, from the first byte, never reset)", "Answer 408, then close"],
			["CGI clock (30 s, from the script's start)", "Kill the script, answer 504"]
		],
		hint: "Only one of them has nobody to answer.",
		explain: "Idle: nothing in progress, just close (like nginx). Request: 408. CGI: kill + 504." },

	{ mode: "basic", type: "single",
		q: "Why two timers for clients and not just an idle timeout?",
		options: [
			"A client sending one byte every few seconds resets the idle timer forever; the request deadline is not reset by new bytes",
			"One is for IPv4, the other for IPv6",
			"One is for GET, the other for POST",
			"The subject requires exactly two"
		], answer: 0,
		hint: "Think of a 'slowloris' client.",
		explain: "The idle timer alone can be kept alive by trickling bytes. The request deadline (30 s from the first byte) catches that: 408." },

	{ mode: "basic", type: "single",
		q: "A keep-alive connection has served its request and the client says nothing for 60 s. What happens?",
		options: [
			"The server closes it without sending anything",
			"The server sends 408",
			"The connection stays open forever",
			"The server sends an empty response to check it is alive"
		], answer: 0,
		hint: "No request is in progress: who would the answer be for?",
		explain: "The idle timer closes it quietly, as nginx does. 408 is only for a request that started but did not finish." },

	{ mode: "basic", type: "single",
		q: "A client sends `GET / HTTP/1.1` one byte every 100 ms, forever. What does it get?",
		options: ["408 Request Timeout after 30 s, then close", "Nothing, ever", "400 Bad Request at once", "Closed silently after 60 s"],
		answer: 0,
		hint: "Every byte resets the idle timer. Not the other one.",
		explain: "The request deadline starts at the first byte and never resets: 408 at 30 s, then close." },

	{ mode: "basic", type: "single",
		q: "A client sends request after request but never reads the answers. Why doesn't the server's memory grow?",
		options: [
			"While an answer is still waiting to be sent, the server stops reading from that client: the new bytes wait in the kernel",
			"The server drops every second request",
			"The server answers 503 Service Unavailable",
			"It does grow, until the client is closed"
		], answer: 0,
		hint: "One request at a time per client.",
		explain: "Back-pressure: no reading while an answer is pending. The client's socket buffers fill up and the client itself blocks. The server's memory stays flat." },

	{ mode: "basic", type: "single",
		q: "A client sends three requests in one go, without waiting (pipelining). How are they answered?",
		options: [
			"One at a time, in order: the rest is kept aside and served after the first answer is sent",
			"All three in parallel",
			"Only the first; the rest is dropped",
			"400: one request per packet"
		], answer: 0,
		hint: "Answers must come back in the order of the requests.",
		explain: "The parser stops at the end of the first request. The extra bytes are kept and parsed once the first answer is gone." },

	{ mode: "basic", type: "single",
		q: "After an answer, who decides whether the connection stays open (keep-alive)?",
		options: [
			"The HTTP part, from the request's version and `Connection` header; the event loop just obeys",
			"The event loop, by reading the headers itself",
			"The config file",
			"Nobody: the connection is always closed"
		], answer: 0,
		hint: "The event loop never reads a header.",
		explain: "HTTP (C) knows the rules; the loop (B) only gets told 'close after sending' or not." },

	{ mode: "basic", type: "single",
		q: "A user closes the browser tab while the server is still sending a big page. The server's next `send()` to that socket makes the kernel raise the `SIGPIPE` signal. Why does the server ignore `SIGPIPE` at startup?",
		options: [
			"By default `SIGPIPE` kills the process: one client leaving would take the whole server down",
			"So Ctrl-C cannot stop the server",
			"Because CGI scripts send it to the server",
			"So `send()` waits until the client comes back"
		], answer: 0,
		hint: "What is the default action of `SIGPIPE`?",
		explain: "Writing to a connection the other side has closed raises `SIGPIPE`, whose default action is to terminate the process. Ignored, `send()` just fails, and the server closes that one connection and carries on." },

	{ mode: "basic", type: "single",
		q: "Allocating memory for one client's request fails (`std::bad_alloc`). What happens?",
		options: [
			"That client is closed and the error logged; every other client carries on",
			"The server exits with code 1",
			"The server crashes: grade 0",
			"All clients are disconnected and the server restarts"
		], answer: 0,
		hint: "There is a catch per client.",
		explain: "The per-client catch closes only the failed client. The test suite proves it: 300 MB body under a 64 MB memory cap." },

	{ mode: "basic", type: "order",
		q: "Put one iteration of the event loop in order.",
		items: [
			"Build the poll set (what to watch for each fd)",
			"`poll()`: wait until something is ready, at most 1 s",
			"For each ready fd: accept, recv once, send once, or a CGI pipe read/write",
			"Check the clocks: 408, idle close, CGI timeout, reap finished scripts"
		],
		hint: "Prepare, wait, act, then sweep.",
		explain: "`buildPollSet` -> `poll` -> dispatch the events -> `checkTimeouts`. `run()` repeats until a stop is requested." },

	{ mode: "basic", type: "single",
		q: "A port in the config is already taken by another program. What happens at startup?",
		options: [
			"Fatal: the error names the listener and the reason, sockets already opened are released, exit 1",
			"That listener is skipped, the others start",
			"The server retries every second",
			"The kernel picks another port"
		], answer: 0,
		hint: "A server that silently misses one of its sites is worse than one that does not start.",
		explain: "A bind failure stops the startup with a clear message and exit 1. The test suite checks it (port conflict -> 1)." },

	{ mode: "basic", type: "single",
		q: "How does the server send a 12 MB file to a slow client without blocking?",
		options: [
			"A piece at a time: each time `poll()` says the socket is writable, send what fits and remember where it stopped",
			"One big `send()` that waits until all 12 MB are gone",
			"A loop of `send()` calls until everything is gone",
			"`fork()` a child to send it"
		], answer: 0,
		hint: "Never more than one write without asking `poll()` again.",
		explain: "One `send()` per 'writable' event. The rest waits for the next one, and the other clients are served in between." },

	{ mode: "basic", type: "odd",
		q: "Find the FALSE statement about the net module.",
		options: [
			"The loop reads the `Host` header to know which body limit to apply",
			"Every fd is set non-blocking with `fcntl(fd, F_SETFL, O_NONBLOCK)`",
			"Each readable event leads to exactly one `recv()`",
			"A client that half-closes still gets every answer it is owed"
		], answer: 0,
		hint: "B never interprets HTTP.",
		explain: "B asks the handler: `bodyLimit(request, client)`. It never reads a header itself." },

	{ mode: "basic", type: "single",
		q: "What happens when you press Ctrl-C on the running server?",
		options: [
			"It stops cleanly: closes every client and listening socket, stops running scripts, exits 0",
			"It crashes with a core dump",
			"It ignores the signal",
			"It finishes every open connection first, however long that takes"
		], answer: 0,
		hint: "The signal handler only sets a flag; the loop does the rest.",
		explain: "The loop notices the flag after the current `poll()`, closes everything, and exits 0. The ports are free at once for a restart." },

	{ mode: "basic", type: "single",
		q: "Why must every socket be non-blocking?",
		options: [
			"So one slow client can never freeze the server: a call that would wait returns at once instead",
			"Because blocking sockets are slower to send data",
			"To use less memory",
			"Because `poll()` only accepts non-blocking sockets"
		], answer: 0,
		hint: "One process, many clients.",
		explain: "There is one thread for everybody. If any call waited for one client, all the others would wait too." },

	{ mode: "basic", type: "single",
		q: "What is the difference between a listening socket and a client socket?",
		options: [
			"The listening socket only accepts new connections; each accepted client gets its own socket for its requests",
			"The listening socket reads requests, the client socket sends answers",
			"There is no difference",
			"There is one listening socket per client"
		], answer: 0,
		hint: "What does `accept()` return?",
		explain: "One listening socket per address:port. `accept()` creates a new socket for each client; requests and answers go through that one." },

	{ mode: "basic", type: "single",
		q: "How does one process serve many clients at the same time?",
		options: [
			"An event loop: one `poll()` tells which sockets are ready, and the server does a little work for each of them",
			"One thread per client",
			"One forked process per client",
			"It serves one client at a time, the others wait"
		], answer: 0,
		hint: "`fork` is only for CGI, and threads are not in the allowed functions.",
		explain: "Nobody waits for anybody: each turn of the loop handles whatever is ready, one read or one write at a time." },

	/* ---------------- advanced ---------------- */

	{ mode: "advanced", type: "single",
		q: "Why is `POLLOUT` requested only for a client that has bytes waiting to be sent?",
		options: [
			"A socket is almost always writable: asking for it otherwise makes `poll()` return instantly forever (busy loop)",
			"Because `POLLOUT` and `POLLIN` cannot be asked together",
			"To save memory in the poll set",
			"The subject forbids `POLLOUT`"
		], answer: 0,
		hint: "What does `poll()` do when an event it waits for is always true?",
		explain: "An idle socket is writable all the time. Waiting for `POLLOUT` with nothing to send burns 100% CPU." },

	{ mode: "advanced", type: "single",
		q: "What does `SO_REUSEADDR` buy us?",
		options: [
			"The server can be restarted at once on the same port, without 'Address already in use' from old connections",
			"Two servers can share one port",
			"Faster `accept()`",
			"Several clients can use the same socket"
		], answer: 0,
		hint: "Connections closed a moment ago linger in TIME_WAIT.",
		explain: "Without it, a restart right after a shutdown fails to bind while old connections are in TIME_WAIT." },

	{ mode: "advanced", type: "match",
		q: "`recv()` on a client returned... What does the loop do?",
		left: "RECV RETURNED", right: "THE LOOP",
		pairs: [
			["> 0", "Feed the bytes to the request parser"],
			["0", "Half-close: answer what is owed, then close"],
			["< 0", "Close the connection, without looking at `errno`"]
		],
		hint: "0 is not an error: the client finished sending.",
		explain: "`> 0` data, `0` the client shut its sending side (still answer it), `< 0` close. `errno` is never read after `recv`/`send`." },

	{ mode: "advanced", type: "order",
		q: "Ctrl-C on a running server. Put the shutdown in order.",
		items: [
			"The `SIGINT` handler only sets a flag",
			"`run()` notices the flag after the current `poll()` returns",
			"Every connection is closed (running scripts killed and reaped)",
			"Every listening socket is closed",
			"Exit code 0"
		],
		hint: "A signal handler should do almost nothing.",
		explain: "Flag -> loop notices -> `closeAll()` (connections, their scripts, then sockets) -> exit 0. Ports are free immediately." },

	{ mode: "advanced", type: "single",
		q: "The process runs out of file descriptors (`accept()` fails with `EMFILE`). What does the loop do?",
		options: [
			"Takes the listeners out of the poll set until a connection closes (or 1 s passes), then tries again",
			"Keeps calling `accept()` in a loop until it works",
			"Exits with an error",
			"Closes the oldest client to make room"
		], answer: 0,
		hint: "The waiting client stays in the backlog, so the listener stays readable...",
		explain: "Polling a listener that cannot be accepted returns at once forever (busy loop). Pausing it keeps the CPU calm; current clients are still served." },

	{ mode: "advanced", type: "order",
		q: "Opening one listening socket: put the calls in order.",
		items: ["`getaddrinfo()`", "`socket()`", "`setsockopt(SO_REUSEADDR)`", "`bind()`", "`fcntl(O_NONBLOCK)`", "`listen()`"],
		hint: "Resolve the address before creating anything.",
		explain: "Resolve, create, allow quick reuse of the port, bind, non-blocking, listen." },

	{ mode: "advanced", type: "match",
		q: "Match each net class to what it owns.",
		left: "CLASS", right: "OWNS",
		pairs: [
			["`Socket`", "One listening door: the fd from socket + bind + listen"],
			["`Connection`", "One client: its fd, input/output buffers, parser, timers"],
			["`CgiProcess`", "One running script: its pid and the server's ends of its two pipes"],
			["`EventLoop`", "Every Socket and Connection, and the only `poll()`"]
		],
		hint: "Each class owns one kind of resource.",
		explain: "Every fd has exactly one owner, and the destructor of that owner closes it." },

	{ mode: "advanced", type: "single",
		q: "How many listening sockets does `default.conf` open (listens: `127.0.0.1:8080`, `8081`, `8082`)?",
		options: ["3", "2", "4", "1"],
		answer: 0,
		hint: "One per unique `host:port`, after collapsing onto wildcards.",
		explain: "`127.0.0.1:8080`, `0.0.0.0:8081`, `0.0.0.0:8082`: three sockets, all in the one poll set." },

	{ mode: "advanced", type: "single",
		q: "A client sends an endless header line, never ending with `\\r\\n`. What protects the server's memory?",
		options: [
			"The parser's limits (8 KB request line, 8 KB headers -> 414 / 431, then close) and a backstop cap on the input buffer",
			"Nothing: the server buffers until it runs out of memory",
			"The kernel drops the connection",
			"The idle timer"
		], answer: 0,
		hint: "Each layer has a size limit.",
		explain: "Line too long -> 414, headers too big -> 431, then close. `MAX_INPUT_BUFFER` is a last backstop. The tests check memory stays flat." },

	{ mode: "advanced", type: "match",
		q: "Match each `EventLoop` method to its job.",
		left: "METHOD", right: "JOB",
		pairs: [
			["`buildPollSet()`", "Fill the `pollfd` array: listeners, clients, CGI pipes"],
			["`acceptFrom()`", "Accept a new client and register its Connection"],
			["`onReadable()`", "One `recv()`, then feed the parser"],
			["`onWritable()`", "One `sendSome()`; when the answer is gone, serve the next request"],
			["`checkTimeouts()`", "408, idle close, CGI kill, reap answered scripts"]
		],
		hint: "Follow one loop iteration.",
		explain: "`runOnce()` = buildPollSet -> poll -> dispatch (acceptFrom / onReadable / onWritable / onCgiEvent) -> checkTimeouts." },

	{ mode: "advanced", type: "single",
		q: "What does `EventLoop` keep in `_connections`?",
		options: [
			"`std::map<int, Connection*>`: client fd -> its Connection, grows on accept, shrinks on close",
			"`std::vector<int>` of client fds",
			"`std::map<std::string, Socket*>` by `host:port`",
			"The poll set itself"
		], answer: 0,
		hint: "Events come back from `poll()` as fds.",
		explain: "fd -> Connection*. `_sockets` (vector<Socket*>) holds the listeners, `_orphans` answered-but-running scripts, `_owners` who each poll entry is for." },

	{ mode: "advanced", type: "single",
		q: "`Connection::wantsRead()` is false when...",
		options: [
			"The output buffer still holds an answer, or a CGI script is running for this client (or it stopped reading)",
			"The client's IP is blocked",
			"The idle timer has run out",
			"Never: every client is always polled for reading"
		], answer: 0,
		hint: "One request at a time.",
		explain: "That is back-pressure: no `POLLIN` while an answer is pending or a script runs. Bytes wait in the kernel." },

	{ mode: "advanced", type: "single",
		q: "Which fields of `Connection` are the two client clocks?",
		options: [
			"`_lastActivity` (idle timer) and `_requestStart` (request deadline, 0 when no request is in progress)",
			"`_in` and `_out`",
			"`_close` and `_readClosed`",
			"`_sent` and `_fd`"
		], answer: 0,
		hint: "`touch()` updates one, `beginRequest()` sets the other.",
		explain: "`touch()` refreshes `_lastActivity` on every byte; `beginRequest()` sets `_requestStart` at the first byte, `endRequest()` clears it." },

	{ mode: "advanced", type: "single",
		q: "`Socket`, `Connection`, `CgiProcess` and `EventLoop` declare their copy constructor and `operator=` private. Why?",
		options: [
			"They own fds (and pids): a copy would close the same fd twice, or close it under the other copy",
			"C++98 requires it for classes with pointers",
			"To make the classes abstract",
			"To make them faster to pass by value"
		], answer: 0,
		hint: "One owner per fd, from creation to close.",
		explain: "Owning a resource and allowing copies is the classic double-close bug. Making copying impossible enforces one owner." },

	{ mode: "advanced", type: "single",
		q: "`EventLoop` has two constructors: `(config)` and `(config, handler)`. What is the second one for?",
		options: [
			"Tests: a stand-in `RequestHandler` (its methods are virtual) can make CGI jobs or custom answers",
			"A second server in the same process",
			"The bonus build",
			"Reloading the config without restarting"
		], answer: 0,
		hint: "Why would `RequestHandler`'s methods be virtual?",
		explain: "`tests/unit/loop.cpp` drives the real loop with a fake handler, e.g. turning `/cgi/<name>` into a hand-made `CgiJob`." },

	{ mode: "advanced", type: "single",
		q: "Why do `setIdleTimeout()`, `setRequestTimeout()` and `setCgiTimeout()` exist?",
		options: [
			"So the tests can shorten the clocks and run in seconds",
			"They are read from the config file",
			"The user changes them with signals",
			"For the bonus part"
		], answer: 0,
		hint: "Nobody wants a 60 s test.",
		explain: "Defaults come from `webserv.hpp` (60 / 30 / 30 s); tests set them to a second or two." },

	{ mode: "advanced", type: "single",
		q: "What is the difference between `run()` and `runOnce(timeoutMs)`?",
		options: [
			"`runOnce` is one iteration (poll set, poll, dispatch, timeouts); `run` repeats it until a stop is requested, then closes everything",
			"`run` is for servers, `runOnce` for CGI",
			"`runOnce` serves one request then exits",
			"No difference, one calls the other with the same arguments"
		], answer: 0,
		hint: "The tests need to step the loop.",
		explain: "Tests call `runOnce()` to step the loop between client actions; `main` calls `run()`." },

	{ mode: "advanced", type: "single",
		q: "What does `Client` (passed to the handler) contain?",
		options: [
			"`local`: the address the client reached (`getsockname`); `peer`: where it came from (`accept`)",
			"The client's fd and buffers",
			"The request headers",
			"The client's user-agent string"
		], answer: 0,
		hint: "Two addresses, both from the accepted socket.",
		explain: "`local` routes the request (`matchServer`, CGI `SERVER_*`); `peer` becomes `REMOTE_ADDR`." },

	{ mode: "advanced", type: "single",
		q: "`Connection::sendSome()` sends a large answer over many writes. What does `_sent` avoid?",
		options: [
			"Erasing the sent part of the string after every write, which would copy the rest of a large answer each time",
			"Sending the same answer twice",
			"Calling `poll()`",
			"Allocating the answer"
		], answer: 0,
		hint: "Erasing the front of a `std::string` moves everything after it.",
		explain: "An offset into `_out` instead of `erase()`: the answer is copied once, not once per write." },

	{ mode: "advanced", type: "single",
		q: "`acceptFrom()` has its own protection between `accept()` and inserting into `_connections`. Against what?",
		options: [
			"An allocation failure there would leak the freshly accepted fd: it is closed instead",
			"A client sending data too early",
			"Two clients getting the same fd",
			"A signal arriving during `accept()`"
		], answer: 0,
		hint: "Who owns the fd before the Connection exists?",
		explain: "Until the Connection is in the map, nobody owns the fd. If `new Connection` or the insert throws, the fd is closed, not leaked." },

	{ mode: "advanced", type: "single",
		q: "`installSignals()`, `requestStop()`, `stopRequested()` are static. Why?",
		options: [
			"A signal handler is a plain function: it can only set a process-wide flag, not call a method on a loop object",
			"To make them faster",
			"Because there are several loops",
			"C++98 has no non-static member functions"
		], answer: 0,
		hint: "`signal()` takes a function pointer.",
		explain: "The handler sets a file-static `volatile sig_atomic_t` flag; `requestStop()` sets the same flag from code (tests), and `run()` checks `stopRequested()` after each `poll()`." },

	{ mode: "advanced", type: "single",
		q: "Where is a client's `HttpRequest` parser, and who owns it?",
		options: [
			"Inside the `Connection` (`_request`), one per client, kept across feeds until the request is complete",
			"Inside `RequestHandler`, shared by all clients",
			"Created by `EventLoop` for each `recv()`",
			"A global object in the http module"
		], answer: 0,
		hint: "A request can arrive in many pieces.",
		explain: "Each Connection keeps its parser, so a request split over many `recv()`s is assembled. `reset()` prepares it for the next one." }
];
