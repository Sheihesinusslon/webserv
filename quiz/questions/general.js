// GENERAL: the subject, the rules, the overall architecture.
// Fields: see quiz/README.md.
QUIZ_BANK.general = [

	/* ---------------- basic ---------------- */

	{ mode: "basic", type: "single",
		q: "Which break of the rules costs a grade of **0**, not just a lost point?",
		options: [
			"Calling `recv()` on a client socket that `poll()` did not report as ready",
			"Answering 404 where nginx would answer 403",
			"A response without a `Date` header",
			"A config file that is not called `default.conf`"
		], answer: 0,
		hint: "The subject singles out one I/O rule with an explicit grade. Which one is about readiness?",
		explain: "Every read or write on a socket or pipe must come after `poll()` said it is ready. The subject says breaking it is a grade of 0." },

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
		q: "Can `poll()` be replaced?",
		options: [
			"Yes: `select()`, `epoll` or `kqueue` are accepted as equivalents, but still only ONE call for all the I/O",
			"No: it has to be `poll()` itself",
			"Yes: one `poll()` per client is fine",
			"Yes: blocking sockets with a thread per client"
		], answer: 0,
		hint: "The subject names equivalents. The 'only one' part does not change.",
		explain: "Any equivalent (`select`, `epoll`, `kqueue`) is allowed, as long as one call drives all the I/O. We use `poll()`." },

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
		q: "Which module is allowed to touch a socket or pipe file descriptor?",
		options: [
			"Only B (`src/net/`): config and http are pure",
			"Any module, as long as it uses `poll()`",
			"A and B: A opens the listening sockets",
			"C: it has to read requests and send responses"
		], answer: 0,
		hint: "It is the design rule that keeps all grade-0 rules in one place.",
		explain: "Only B. A and C are pure (bytes in, bytes out), so they can be tested without any network." },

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

	{ mode: "basic", type: "single",
		q: "The subject says a request must never hang indefinitely. How does the server guarantee it?",
		options: [
			"Timers: an unfinished request gets 408, a silent connection is closed, a slow CGI is killed (504)",
			"Every socket is blocking with `SO_RCVTIMEO`",
			"The server restarts itself every minute",
			"The client is trusted to close the connection"
		], answer: 0,
		hint: "Look at what the loop checks after every `poll()`.",
		explain: "The loop checks its clocks after every `poll()` (which itself wakes at least once a second): request deadline -> 408, idle -> close, CGI -> 504." },

	{ mode: "basic", type: "single",
		q: "What is **virtual hosting**?",
		options: [
			"Several sites on the same `host:port`, told apart by the request's `Host` header",
			"Running the server inside a virtual machine",
			"One site served on several ports",
			"A fake server used by the tests"
		], answer: 0,
		hint: "The `server_name` directive is what makes it possible.",
		explain: "Several `server` blocks on one socket; `Host` picks one. The subject calls it out of scope but allowed, and we implement it." },

	{ mode: "basic", type: "multi",
		q: "Which HTTP methods does the subject require at least?",
		options: ["GET", "POST", "DELETE", "PUT", "PATCH", "OPTIONS"],
		answer: [0, 1, 2],
		hint: "Read, create, remove.",
		explain: "GET, POST and DELETE. Other methods are not required." },

	{ mode: "basic", type: "single",
		q: "What happens if the program crashes during the evaluation, for any reason (even out of memory)?",
		options: [
			"The project is considered non-functional: grade 0",
			"One point is lost",
			"Nothing if it restarts by itself",
			"Only matters for the bonus part"
		], answer: 0,
		hint: "It is in the first bullet of the General rules.",
		explain: "Crash = grade 0. That is why we catch `bad_alloc` per client, per loop iteration and in `main`." },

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

	/* ---------------- advanced ---------------- */

	{ mode: "advanced", type: "match",
		q: "Match each header folder to its part.",
		left: "FOLDER", right: "PART",
		pairs: [
			["`include/config/`", "A: Config, ServerConfig, LocationConfig, Listener"],
			["`include/net/`", "B: Socket, Connection, EventLoop, CgiProcess"],
			["`include/http/`", "C: HttpRequest, HttpResponse, RequestHandler, Cgi"],
			["`include/webserv.hpp`", "Shared constants: timeouts, limits, defaults"]
		],
		hint: "The folder names follow the parts.",
		explain: "One folder per part, plus `webserv.hpp` for constants like `CLIENT_TIMEOUT_SEC` or `MAX_HEADER_SIZE`." },

	{ mode: "advanced", type: "single",
		q: "`Listener` (a `host:port`) is used by the net module to open sockets. Why does it live in `config/`?",
		options: [
			"A produces it and B only consumes it: B depends on A's headers, never the other way round",
			"Because `config/` is compiled first",
			"It is a mistake that should be moved",
			"Because sockets are part of the config file"
		], answer: 0,
		hint: "Think about the direction of the dependencies.",
		explain: "The type belongs to whoever produces it. Keeping it in `config/` keeps the dependency one-way: net -> config." },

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

	{ mode: "advanced", type: "single",
		q: "How do you check from the shell that there is exactly one `poll()` call?",
		options: [
			"`grep \"poll(\" src/` gives one hit, in the event loop",
			"Run the server under `strace` and count",
			"It is checked by the compiler",
			"Count the `#include <poll.h>` lines"
		], answer: 0,
		hint: "The simplest tool that searches the sources.",
		explain: "A grep in `src/` shows one call, in `EventLoop`. Evaluators often do exactly this." },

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
		q: "How are the tests run, and where do they live?",
		options: [
			"`make && tests/run_tests.sh`: unit tests in `tests/unit/`, integration against the real binary in the script",
			"`make test` only runs the config checker",
			"There are no tests, only manual curl calls",
			"`./webserv --test`"
		], answer: 0,
		hint: "A shell script at the root of `tests/`.",
		explain: "`tests/run_tests.sh` builds and runs the unit tests (`tests/unit/*.cpp`) and drives the real binary (curl, /dev/tcp, signals, limits)." },

	{ mode: "advanced", type: "single",
		q: "Why is the Makefile's source list split into `SRC_CONFIG`, `SRC_NET`, `SRC_HTTP`?",
		options: [
			"So three people adding files never edit the same line (no merge conflicts)",
			"Because each part is compiled with different flags",
			"Each part becomes its own library",
			"`make` requires one variable per folder"
		], answer: 0,
		hint: "It is a teamwork choice, not a build one.",
		explain: "One list per owner: parallel work on the Makefile never collides." },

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

	{ mode: "advanced", type: "single",
		q: "Who gets the loaded `Config`, and how do they use it?",
		options: [
			"The `EventLoop` (its listeners, to open sockets) and the `RequestHandler` built from it (routing); both only read it",
			"Every Connection gets its own copy",
			"Only `main`, which answers routing questions for the others",
			"The handler reloads the file for each request"
		], answer: 0,
		hint: "The model is immutable after `load()`.",
		explain: "One `Config`, passed by const reference: B reads `listeners()`, C calls `matchServer()` / `matchLocation()`." },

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
		explain: "All limits and clocks live in one header, so they are easy to find and the tests can override the clocks." }
];
