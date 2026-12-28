// GENERAL: the subject, the rules, the overall architecture.
// Fields: see quiz/README.md.
QUIZ_BANK.general = [

	/* ---------------- basic ---------------- */

	{ mode: "basic", type: "multi",
		q: "Which of these are grade-0 rules from the subject?",
		options: [
			"Only one `poll()` (or equivalent) for all client I/O, listening sockets included",
			"Never read `errno` after a read or write to adjust behaviour",
			"The program must never crash, even when out of memory",
			"Every response must be compressed",
			"The server must support HTTP/2"
		], answer: [0, 1, 2],
		hint: "Three are about the event loop and robustness. HTTP features are never grade-0 here.",
		explain: "One `poll()`, no `errno` after read/write, never crash (even on `bad_alloc`). Compression and HTTP/2 are not asked at all." },

	{ mode: "basic", type: "single",
		q: "How is the server started?",
		options: [
			"`./webserv [configuration file]`: the config is optional, a default path is used",
			"`./webserv <port>`: the port is mandatory",
			"`./webserv`: it never reads a file, everything is hard-coded",
			"`./webserv --nginx nginx.conf`"
		], answer: 0,
		hint: "The subject says the config file comes as an argument OR from a default path.",
		explain: "`./webserv [configuration file]`. Without an argument we load `config/default.conf`." },

	{ mode: "basic", type: "single",
		q: "Which language and flags does the subject impose?",
		options: [
			"C++98 with `c++ -Wall -Wextra -Werror` (and it must still build with `-std=c++98`)",
			"C++17 with `-O2`",
			"C99 with `gcc -Wall`",
			"Any C++ standard, no flags required"
		], answer: 0,
		hint: "Same rule as every 42 C++ module.",
		explain: "C++98, `-Wall -Wextra -Werror`, must compile with `-std=c++98`. No external libraries, no Boost." },

	{ mode: "basic", type: "multi",
		q: "Which Makefile rules does the subject require at least?",
		options: ["`$(NAME)`", "`all`", "`clean`", "`fclean`", "`re`", "`run`", "`install`"],
		answer: [0, 1, 2, 3, 4],
		hint: "The usual five of every 42 project. Nothing to run or install the program.",
		explain: "`$(NAME)`, `all`, `clean`, `fclean`, `re`, and no unnecessary relinking. Our `bonus` and `test` rules are extras." },

	{ mode: "basic", type: "single",
		q: "Reading a regular file from disk (an error page, a static file): does it have to go through `poll()`?",
		options: [
			"No: regular disk files are exempt, `read()` on them never waits",
			"Yes: every `read()` in the program must go through `poll()`",
			"Yes, but only for files bigger than 8 KB",
			"No, because disk files are opened with `O_NONBLOCK`"
		], answer: 0,
		hint: "The subject has a sentence about 'regular disk files'.",
		explain: "The subject exempts regular disk files. Sockets and pipes (things that can wait for data) must go through `poll()`." },

	{ mode: "basic", type: "single",
		q: "What may `fork()` be used for?",
		options: [
			"Only to run CGI scripts",
			"One child per client, to serve requests in parallel",
			"To restart the server after a crash",
			"To read big files in the background"
		], answer: 0,
		hint: "The subject allows exactly one use of fork.",
		explain: "`fork` only for CGI. Everything else runs in the single process, driven by the single `poll()`." },

	{ mode: "basic", type: "single",
		q: "With which flags may `fcntl()` be called?",
		options: [
			"Only `F_SETFL`, `O_NONBLOCK` and `FD_CLOEXEC`",
			"Any flag, it is in the allowed functions list",
			"Only `F_GETFL` and `F_SETFL`",
			"`fcntl` is forbidden"
		], answer: 0,
		hint: "Three names are listed in the subject. Reading the flags back is not one of them.",
		explain: "`F_SETFL` + `O_NONBLOCK` (and `FD_CLOEXEC`). So we write `fcntl(fd, F_SETFL, O_NONBLOCK)` and never read the old flags." },

	{ mode: "basic", type: "single",
		q: "When the subject leaves a behaviour open (a header, a status code, keep-alive), what is the reference?",
		options: ["nginx", "Apache", "Whatever curl prints", "The browser's dev tools"],
		answer: 0,
		hint: "The config file syntax is inspired by the same server.",
		explain: "nginx. The subject says to compare headers and behaviours with it. Where we deliberately differ, the docs say so." },

	{ mode: "basic", type: "match",
		q: "Match each part of the project to what it owns.",
		left: "PART", right: "OWNS",
		pairs: [
			["A - config", "Parses the config file and answers routing questions"],
			["B - net", "Sockets, the single `poll()`, buffers, timeouts, running CGI processes"],
			["C - http", "Parsing requests, building responses, status codes, handlers"],
			["CGI", "Which script runs (C) and how its process runs (B)"]
		],
		hint: "A never sees a socket. C never sees a socket. B never interprets HTTP.",
		explain: "A: config and routing. B: every fd and the loop. C: the HTTP protocol. CGI is split: C describes the job, B runs it." },

	{ mode: "basic", type: "single",
		q: "Why does only one module touch file descriptors?",
		options: [
			"So every grade-0 I/O rule lives in one place, and the other two modules can be built and tested with no networking",
			"Because C++98 cannot share fds between classes",
			"Because `poll()` only works inside one `.cpp` file",
			"To make the binary smaller"
		], answer: 0,
		hint: "Think about the team split, and about where a mistake could cost a 0.",
		explain: "One owner for every fd: the `poll`/`errno`/`fcntl` rules live in `src/net/` only, and A and C stay pure and unit-testable." },

	{ mode: "basic", type: "order",
		q: "Put a simple GET request through the server, in order.",
		items: [
			"B: `poll()` says the listener is readable, `accept()` the client",
			"B: `poll()` says the client is readable, `recv()` the bytes",
			"C: feed the bytes to the parser until the request is complete",
			"A: pick the server block and the location for the request",
			"C: build the response (file, error page, redirect...)",
			"B: `poll()` says the client is writable, `send()` the response"
		],
		hint: "Bytes come in through B, are understood by C with A's help, and leave through B.",
		explain: "accept, recv (B) -> parse (C) -> route (A) -> handle and serialize (C) -> send (B)." },

	{ mode: "basic", type: "odd",
		q: "Find the FALSE statement about the subject.",
		options: [
			"You may `execve` nginx and forward requests to it",
			"Clients must be able to upload files",
			"The server must provide default error pages if none are configured",
			"The server must be able to listen on several ports"
		], answer: 0,
		hint: "One option would mean not writing a web server at all.",
		explain: "The subject says you cannot `execve` another web server. The other three are requirements." },

	{ mode: "basic", type: "single",
		q: "What must the README's very first line be?",
		options: [
			"In italics: 'This project has been created as part of the 42 curriculum by <logins>.'",
			"The program's usage line",
			"A badge with the build status",
			"The project title in bold"
		], answer: 0,
		hint: "It names the authors.",
		explain: "The first line is italic and names the logins. The README also needs Description, Instructions and Resources (including how AI was used)." },

	{ mode: "basic", type: "single",
		q: "What is the minimal valid HTTP/1.1 request you can type in `telnet` or `nc`?",
		options: [
			"`GET / HTTP/1.1` then `Host: localhost` then an empty line",
			"`GET /` then an empty line",
			"`GET / HTTP/1.1` then an empty line",
			"`HTTP/1.1 GET /` then an empty line"
		], answer: 0,
		hint: "HTTP/1.1 makes one header mandatory.",
		explain: "Request line, `Host` header, empty line. Without `Host`, an HTTP/1.1 request gets 400." },

	{ mode: "basic", type: "single",
		q: "What do the two programs in a keep-alive connection gain?",
		options: [
			"Several requests reuse one TCP connection instead of a new connect for each",
			"The server keeps the client's files in memory",
			"The connection can never time out",
			"Requests are answered in parallel"
		], answer: 0,
		hint: "Think of the TCP handshake cost.",
		explain: "Keep-alive reuses the TCP connection for the next request. The server still closes it when it stays idle too long." },

	{ mode: "basic", type: "single",
		q: "What does the bonus part ask for?",
		options: [
			"Cookies and session management, and several CGI types",
			"HTTPS and HTTP/2",
			"A web admin panel",
			"Load balancing between several servers"
		], answer: 0,
		hint: "Two features, one about state between requests.",
		explain: "Cookies + sessions, and multiple CGI types. Only graded if the mandatory part is perfect." },

	{ mode: "basic", type: "single",
		q: "During the evaluation, what does `./webserv -t config/default.conf` show?",
		options: [
			"Whether the config is valid, on stderr, exit 0 or 1, without starting the server (like `nginx -t`)",
			"It runs the test suite",
			"It starts the server in test mode on port 8080",
			"It prints the config with comments removed"
		], answer: 0,
		hint: "nginx has the same flag.",
		explain: "`-t` tests the config and exits, as `nginx -t`. `-T` also dumps the parsed config on stdout." },

	{ mode: "basic", type: "order",
		q: "You type `http://localhost:8080/` in the browser and press Enter. Put what happens in order, until the page shows with its style sheet.",
		items: [
			"The browser turns the name `localhost` into an IP address",
			"It opens a TCP connection to that IP on port 8080",
			"It sends `GET / HTTP/1.1` with a `Host` header",
			"The server answers with the HTML page",
			"The browser finds the CSS link in the HTML and asks for it, usually on the same keep-alive connection"
		],
		hint: "Name, connection, request, answer, then the extra files the page needs.",
		explain: "Name lookup -> TCP connect -> request -> response -> follow-up requests for CSS and images. Keep-alive lets the follow-ups reuse the connection." },

	{ mode: "basic", type: "single",
		q: "`config/default.conf` listens on ports 8080 to 8082, not on 80, the standard HTTP port. Why?",
		options: [
			"Binding a port below 1024 needs root, and the server runs as a normal user",
			"Port 80 is reserved for HTTPS",
			"`poll()` cannot watch port 80",
			"The subject forbids port 80"
		], answer: 0,
		hint: "Try `listen 80;` as a normal user and read the error.",
		explain: "Below 1024, `bind()` fails with 'Permission denied' unless you are root. 8080 is the usual stand-in. (HTTPS is 443.)" },


	{ mode: "basic", type: "single",
		q: "The evaluator asks to see the cookie and session bonus. What do you show?",
		options: [
			"`make bonus`, `./webserv_bonus`, then `/cgi-bin/session.py` in the browser: the visit counter grows on reload, a login survives reloads, the `sid` cookie shows in the dev tools",
			"`./webserv` with a special bonus config file",
			"`make test`: sessions can only be seen in the tests",
			"A page that counts visits in JavaScript"
		], answer: 0,
		hint: "The bonus is a separate binary with its own Makefile rule.",
		explain: "Same `config/default.conf`. A private window gets its own session, and logging out clears the cookie (`Max-Age=0`)." },

	/* ---------------- advanced ---------------- */

	{ mode: "advanced", type: "single",
		q: "What are the two contracts between the modules?",
		options: [
			"A exposes `Config` (listeners, matchServer, matchLocation, resolvePath); B talks to C through `HttpRequest` + `RequestHandler`",
			"Every module includes every other module's headers",
			"A shared global struct filled by everyone",
			"B calls `Config::load()` for every request"
		], answer: 0,
		hint: "One interface on each side of B.",
		explain: "A -> everybody: the read-only `Config` model and its match functions. B <-> C: the parser (`feed`) and the handler (`handle`, `finishCgi`...)." },

	{ mode: "advanced", type: "order",
		q: "From narrow to wide: where is an exception (`bad_alloc`) caught?",
		items: [
			"Per client: that client is closed, the others carry on",
			"Per loop iteration: a failed poll set is logged, the loop tries again",
			"In `main`: report and exit 1, never `abort()`"
		],
		hint: "The narrowest catch loses the least.",
		explain: "Client, iteration, main. Only the last one stops the server, and cleanly (exit 1, no core dump)." },

	{ mode: "advanced", type: "single",
		q: "What can actually throw inside the event loop?",
		options: [
			"Only allocations (`std::bad_alloc`): growing a buffer or a body, building the poll set, creating a Connection",
			"Every failed `recv()` throws",
			"The parser throws on a malformed request",
			"`Config::load()` throws on a bad config"
		], answer: 0,
		hint: "Errors are return values in this code base. Memory is the exception.",
		explain: "Parsers and loaders report errors with return values (`Error` state, `false`). Only memory allocation throws." },

	{ mode: "advanced", type: "single",
		q: "In `main`, what happens before the event loop starts?",
		options: [
			"Parse the arguments (`-t`, `-T`, path), `Config::load()`, then `EventLoop::open()` binds every listener and `run()` starts",
			"The loop starts first and loads the config on the first request",
			"`main` forks one process per server block",
			"`main` opens the sockets itself, then hands them to the config"
		], answer: 0,
		hint: "Config first, sockets second, loop last.",
		explain: "Arguments -> load the config (exit 1 on error) -> open the listeners (exit 1 if a bind fails) -> install signals -> `run()`." },

	{ mode: "advanced", type: "match",
		q: "Match each constant from `webserv.hpp` to its role.",
		left: "CONSTANT", right: "ROLE",
		pairs: [
			["`CLIENT_TIMEOUT_SEC` (60)", "Idle connection -> closed quietly"],
			["`REQUEST_TIMEOUT_SEC` (30)", "Request not complete -> 408"],
			["`CGI_TIMEOUT_SEC` (30)", "Script still running -> killed, 504"],
			["`POLL_INTERVAL_MS` (1000)", "Longest `poll()` wait, so timers are checked"],
			["`DEFAULT_CLIENT_MAX_BODY_SIZE`", "1 MB body limit when the config sets none"]
		],
		hint: "Three clocks, one wait, one size.",
		explain: "All limits and clocks live in one header, so they are easy to find and the tests can override the clocks." },

	{ mode: "advanced", type: "single",
		q: "The evaluator runs `grep -rn \"poll(\" src include` and sees two lines: `EventLoop.cpp:129` and one in `include/http/FileUtils.hpp`. What do you tell them?",
		options: [
			"The `FileUtils.hpp` line is a comment explaining that disk files need no `poll()`; the only call is `EventLoop.cpp:129`",
			"The second one is a `poll()` for disk files, allowed because regular files are exempt",
			"Two `poll()` calls are fine as long as both are in the event loop module",
			"The second one watches the CGI pipes; client sockets use the first"
		], answer: 0,
		hint: "Open the header and read the line.",
		explain: "Say it before the evaluator asks. Listeners, clients and CGI pipes all go through the single call in `runOnce()`." },
	{ mode: "advanced", type: "single",
		q: "`make bonus` builds `webserv_bonus` with sessions. How do they get into the server without changing the event loop?",
		options: [
			"`SessionHandler` derives from `RequestHandler`, whose methods are virtual; `main` picks the class with a `typedef` under `-DBONUS` and passes it to `EventLoop`",
			"`#ifdef BONUS` blocks inside `EventLoop.cpp`",
			"A second event loop runs for the cookies",
			"`main` forks a session process next to the server"
		], answer: 0,
		hint: "The loop only holds a `const RequestHandler &`.",
		explain: "Dependency injection: the loop calls `handle()`, `finishCgi()`... on whatever handler it was given. The loop's unit tests use the same door to pass a stand-in handler." },

	{ mode: "advanced", type: "single",
		q: "`RequestHandler`'s methods are `const`, but `SessionHandler` changes its session store on every request. How?",
		options: [
			"The store is a `mutable` member: the loop keeps its `const` interface, and the state kept across requests sits in one marked place",
			"It uses `const_cast` on `this`",
			"The store is a global variable",
			"The methods are not `const` in the bonus build"
		], answer: 0,
		hint: "C++ has a keyword for 'may change even inside a const object'.",
		explain: "`mutable SessionStore _sessions;`. The interface the loop sees is the same in both builds." }
];
