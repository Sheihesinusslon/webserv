// NET (part B): sockets, the single poll(), connections, timeouts, robustness.
QUIZ_BANK.net = [

	/* ---------------- basic ---------------- */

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
			["Request deadline (30 s from the first byte; body bytes restart it)", "Answer 408, then close"],
			["CGI clock (30 s, from the script's start)", "Kill the script, answer 504"]
		],
		hint: "Only one of them has nobody to answer.",
		explain: "Idle: nothing in progress, just close (like nginx). Request: 408. CGI: kill + 504." },

	{ mode: "basic", type: "single",
		q: "A client sends `GET / HTTP/1.1` one byte every 100 ms, forever. What does it get?",
		options: ["408 Request Timeout after 30 s, then close", "Nothing, ever", "400 Bad Request at once", "Closed silently after 60 s"],
		answer: 0,
		hint: "Every byte resets the idle timer. Not the other one.",
		explain: "The request deadline starts at the first byte, and header bytes do not restart it (only body bytes do, so a slow upload that keeps moving is not cut off): 408 at 30 s, then close." },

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
		q: "The evaluator asks: \"webserv is one process with no threads. Why can't it just call `recv()` on a client and wait until the request arrives?\" What is the right answer?",
		options: [
			"While it waits for that client, nobody else is served: all other clients and new connections freeze",
			"A blocking `recv()` spins in a loop and burns 100 % CPU",
			"Blocking sockets do not exist in C++98",
			"The kernel closes the other connections while one is blocked"
		], answer: 0,
		hint: "A blocked process sleeps. Who is left to serve the others?",
		explain: "Blocking costs no CPU, it costs everyone else's time. Retrying non-blocking calls in a loop is the opposite mistake (100 % CPU). One `poll()` on every fd avoids both." },

	{ mode: "basic", type: "single",
		q: "Each entry of the array webserv passes to `poll()` is a `struct pollfd` with two flag fields, `events` and `revents`. Who fills in which?",
		options: [
			"webserv fills `events` (what it wants to know), the kernel fills `revents` (what actually happened)",
			"webserv fills both; the kernel only returns how many fds are ready",
			"The kernel fills both",
			"`events` is what webserv asks for, `revents` records which I/O webserv already did on that fd"
		], answer: 0,
		hint: "One field is the question, the other is the answer.",
		explain: "`events` is the question (`POLLIN`: tell me when I can read), `revents` the kernel's answer. The return value only counts the entries whose `revents` is not 0." },

	{ mode: "basic", type: "single",
		q: "A client sends 20 KB. webserv does one `recv()` of 8 KB and goes back to `poll()`. What happens to the other 12 KB?",
		options: [
			"They stay in the kernel's buffer, and `poll()` reports the socket readable again at once",
			"They are lost: everything must be read in one go",
			"The client has to send them again",
			"`poll()` reports the socket again only when new bytes arrive"
		], answer: 0,
		hint: "`poll()` reports a state ('there is data'), not an event ('data just arrived').",
		explain: "`poll()` is level-triggered: as long as unread data waits, the fd stays readable. That is why one `recv()` per wake-up loses nothing." },

	{ mode: "basic", type: "single",
		q: "webserv is sending a response, so for that client it asked `poll()` for `POLLOUT` only. Then the client program is killed (Ctrl-C on curl). How does webserv find out?",
		options: [
			"`POLLHUP` / `POLLERR` are reported even when not asked for, or the next `send()` fails; either way the client is closed",
			"Only when the 60 s idle timer runs out",
			"Only if it also asked for `POLLIN`",
			"The kernel sends webserv a `SIGCHLD`"
		], answer: 0,
		hint: "Some `revents` flags come whatever you asked for.",
		explain: "The client's kernel closes its socket, so ours sees the hang-up. If the client machine loses power instead, nothing ever arrives: then the idle timer closes the connection after 60 s without progress." },

	{ mode: "basic", type: "single",
		q: "The evaluator asks: \"Why did you use `poll()` and not `select()` or `epoll`?\" Which answer is right?",
		options: [
			"`select()` cannot watch fds above 1024; `poll()` has no such limit, works on Linux and macOS, and is simpler than `epoll`",
			"The subject allows only `poll()`",
			"`poll()` is faster than `epoll` because it uses a plain array",
			"`poll()` exists only on macOS, like the school machines"
		], answer: 0,
		hint: "The subject accepts all of them, as long as there is one call.",
		explain: "Any equivalent is allowed if one call drives all the I/O. `epoll` (Linux) and `kqueue` (BSD, macOS) scale better to thousands of fds; at our scale `poll()` is simple and portable." },

	{ mode: "basic", type: "single",
		q: "The evaluator says: \"`poll()` blocks too. Isn't that the blocking you said you avoid?\" What is the right answer?",
		options: [
			"Yes, on purpose: it is the one place webserv waits, and it waits on all fds at once, waking for whichever is ready first",
			"No: `poll()` always returns at once",
			"Yes, it is a flaw the subject tolerates",
			"It blocks only on listening sockets"
		], answer: 0,
		hint: "What is forbidden is waiting on ONE client.",
		explain: "Sleeping in `poll()` costs no CPU and holds nobody up: any ready fd wakes it. Every other call (`accept`, `recv`, `send`, pipe I/O) is made only when it cannot wait." },

	{ mode: "basic", type: "single",
		q: "A teammate writes a helper `readWholeRequest(client)` that calls `poll()` on that one client in a loop until its request is complete. Why does it break the rule that `poll()` sits in the main loop?",
		options: [
			"While the helper waits for that client, the main loop cannot run: other clients and new connections get nothing",
			"It is fine: it only uses `poll()`, never a blocking `recv()`",
			"`poll()` may only be called from `main()`",
			"The main loop and the helper would read the same bytes twice"
		], answer: 0,
		hint: "Where is the program while the helper waits?",
		explain: "A second wait anywhere is a hidden blocking call. In webserv no handler ever waits: an incomplete request is stored and the loop moves on; the rest is read on a later turn." },

	{ mode: "basic", type: "single",
		q: "Another server's loop calls `poll()` on its read fds and handles the reads, then `poll()` on its write fds and handles the writes. Why does that fail the sheet's 'reading and writing simultaneously' check?",
		options: [
			"Two `poll()` calls (grade 0), and while it sleeps in the read poll, answers that are ready to go out are not sent",
			"It works; it is only a bit slower",
			"`poll()` cannot wait for `POLLOUT`",
			"Its writes skip `poll()`"
		], answer: 0,
		hint: "What if nobody sends anything for a minute?",
		explain: "One call must wait for both kinds at once and wake for whichever comes first. webserv's one array mixes `POLLIN` and `POLLOUT` entries." },

	{ mode: "basic", type: "single",
		q: "A server polls its clients for `POLLIN` only. As soon as a request is parsed, it calls `send()` with the response. What is wrong?",
		options: [
			"The `send()` is a write without `poll()` saying the socket can take data: forbidden (grade 0), and with a full buffer it would block or fail",
			"Nothing: a `send()` on a non-blocking socket never needs `poll()`",
			"`send()` must come before `recv()` on a socket",
			"`POLLIN` also means the socket is writable"
		], answer: 0,
		hint: "The rule covers reads AND writes.",
		explain: "webserv only queues the answer. The client is polled for `POLLOUT` on the next turn, and `send()` runs once the kernel says there is room." },

	{ mode: "basic", type: "single",
		q: "The evaluator says: \"Each client fd asks for `POLLIN` or `POLLOUT`, never both, so you don't check reading and writing simultaneously.\" What is the best answer?",
		options: [
			"'Simultaneously' means one `poll()` call: the same array holds `POLLIN` and `POLLOUT` entries and wakes for whichever is ready; show it with `strace`",
			"Agree, and promise to add `POLLOUT` to every client",
			"Explain that `epoll` would check both and `poll()` cannot",
			"Say the subject only requires reads to go through `poll()`"
		], answer: 0,
		hint: "The rule is about the call, not about each fd.",
		explain: "`strace -e trace=poll ./webserv` with a slow upload and a GET running shows `{fd=6, events=POLLIN}, {fd=7, events=POLLOUT}` in one call. Each client asks only for what it can use right now." },

	{ mode: "basic", type: "single",
		q: "Why doesn't webserv ask for `POLLOUT` on every client all the time, to be sure it never misses a chance to write?",
		options: [
			"A socket is almost always writable, so `poll()` would return at once on every turn and the loop would spin at 100 % CPU",
			"`poll()` allows `POLLOUT` on one fd per call",
			"A client polled for `POLLOUT` with nothing sent to it disconnects",
			"The subject allows `POLLOUT` only for CGI pipes"
		], answer: 0,
		hint: "What does `poll()` do when an event it waits for is always true?",
		explain: "`POLLOUT` means 'there is room in the send buffer', which is true almost always. It is asked for only while bytes are waiting to be sent." },

	{ mode: "basic", type: "single",
		q: "A browser connects to webserv on `127.0.0.1:8080`, whose listening socket is fd 3. What does `accept()` on fd 3 do?",
		options: [
			"It returns a new fd (e.g. 6) for this client only, with the client's address; fd 3 keeps listening for others",
			"fd 3 becomes the client's socket, and a new listening socket is opened",
			"It performs the TCP handshake, which cannot happen before `accept()`",
			"It returns the first bytes of the request"
		], answer: 0,
		hint: "A listening socket never carries request data.",
		explain: "The kernel already did the handshake and queued the connection (the backlog). `accept()` takes it out of the queue as a new socket; requests and answers go through that one." },

	{ mode: "basic", type: "single",
		q: "`default.conf` gives three listening sockets, and `ss -ltnp` shows them as fds 3, 4 and 5. Why those numbers?",
		options: [
			"0, 1 and 2 are stdin, stdout and stderr, and the kernel always gives out the lowest free number",
			"The order of the `listen` lines picks them",
			"They are derived from the port numbers",
			"`poll()` reserves fds 3 to 5 for listening sockets"
		], answer: 0,
		hint: "Which fds does every process already have open?",
		explain: "An fd is an index into the process's table of open files. The first client then gets 6, and a closed fd's number is reused for the next one." },

	{ mode: "basic", type: "single",
		q: "Ten clients are connected to webserv on `127.0.0.1:8080`. Their sockets and the listening socket all use local port 8080. How does the kernel know which socket an incoming packet is for?",
		options: [
			"A connection is identified by four values: local IP and port, client IP and port; each client has its own port",
			"It doesn't: every packet goes to the listening socket",
			"Each client socket secretly uses another local port",
			"By the `Host` header"
		], answer: 0,
		hint: "Look at the client's side of the connection.",
		explain: "The client's port (e.g. 50392) is picked by its system and differs per connection, so every (local, peer) pair is unique. The listening socket has no peer at all." },

	/* ---------------- advanced ---------------- */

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
		explain: "Each Connection keeps its parser, so a request split over many `recv()`s is assembled. `reset()` prepares it for the next one." },

	{ mode: "advanced", type: "match",
		q: "`poll()` in `runOnce()` returned... What does the loop do?",
		left: "POLL RETURNED", right: "THE LOOP",
		pairs: [
			["> 0", "Walk the array and handle each entry whose `revents` is set"],
			["0", "1 s passed with no event: nothing to handle, check the clocks"],
			["-1", "Interrupted (Ctrl-C): stop if the stop flag is set, else loop again"]
		],
		hint: "A count, a timeout, an interruption.",
		explain: "-1 is never analysed with `errno`: the loop checks its own stop flag. After 0 or a count, `checkTimeouts()` runs." },

	{ mode: "advanced", type: "match",
		q: "`buildPollSet()` asks `wantsRead()` and `wantsWrite()` for each client. Match the client's state to what it is polled for.",
		left: "CLIENT STATE", right: "POLLED FOR",
		pairs: [
			["Waiting for or reading a request", "`POLLIN`"],
			["Response built, not fully sent yet", "`POLLOUT` only"],
			["Its CGI script is running", "Nothing (0): errors are still reported"]
		],
		hint: "`wantsRead()` contains `!wantsWrite()`.",
		explain: "`wantsWrite()` = unsent bytes in `_out`. `wantsRead()` = not closed for reading, nothing to send, no script. The two `if`s in `buildPollSet()` are never both true: that is back-pressure." },

	{ mode: "advanced", type: "single",
		q: "In `Connection`, what does `wantsRead()` returning true mean?",
		options: [
			"The server is ready to read from this client's socket (`recv()`), so it asks `poll()` for `POLLIN`",
			"The client wants to read a response from the server",
			"The client is sending data right now",
			"The request is complete and waits to be handled"
		], answer: 0,
		hint: "Who 'wants'? A `Connection` is the server's side of the connection.",
		explain: "The names are from the server's point of view: `wantsRead` = the server wants to `recv`, `wantsWrite` = it has bytes to `send`. `wantsRead` is true even for a silent keep-alive client between requests." },

	{ mode: "advanced", type: "single",
		q: "In `acceptFrom()`, webserv calls `fcntl(fd, F_SETFL, O_NONBLOCK)` on the fd `accept()` just returned, although the listening socket is already non-blocking. Why?",
		options: [
			"On Linux an accepted socket does not inherit `O_NONBLOCK`, so a `recv()` or `send()` on it could block the whole loop",
			"`accept()` clears the flag on the listening socket, so it is set back",
			"It has no effect; it logs the new fd",
			"It makes the fd close when a CGI script starts"
		], answer: 0,
		hint: "What does a new socket inherit from the listening one?",
		explain: "If `fcntl` fails, the new fd is closed at once. The subject allows `fcntl` only with `F_SETFL`, `O_NONBLOCK` and `FD_CLOEXEC`." },

	{ mode: "advanced", type: "single",
		q: "webserv listens on `0.0.0.0:8081`. A client connects to `127.0.0.1:8081`. Why does `acceptFrom()` call `getsockname()` on the new client fd to fill `Client.local`?",
		options: [
			"`0.0.0.0` means any interface; `getsockname()` gives the address the client actually reached, used by `matchServer()` and for CGI `SERVER_PORT`",
			"To get the client's own address, used as `REMOTE_ADDR`",
			"To check that the client is still connected",
			"To bind the new fd to port 8081"
		], answer: 0,
		hint: "Two addresses describe a connection. Which one does `accept()` already give?",
		explain: "`Client` holds two addresses: `local` (from `getsockname`) routes the request, `peer` (from `accept`) becomes `REMOTE_ADDR`." }
];
