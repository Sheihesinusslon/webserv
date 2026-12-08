// CGI: running a script per request. C describes it, B runs it.
QUIZ_BANK.cgi = [

	/* ---------------- basic ---------------- */

	{ mode: "basic", type: "single",
		q: "What is CGI?",
		options: [
			"The server runs an external program for a request: the request goes in through environment variables and stdin, the response comes back on its stdout",
			"A library linked into the server to render pages",
			"A protocol between two web servers",
			"A config file format"
		], answer: 0,
		hint: "Common Gateway Interface: the server is the gateway to a program.",
		explain: "RFC 3875: env vars describe the request, stdin carries the body, stdout carries headers + body back." },

	{ mode: "basic", type: "single",
		q: "How does the server decide that a request runs a script?",
		options: [
			"By file extension: the location's `cgi_ext .py /usr/bin/python3` says which interpreter runs `.py` files",
			"Every file in `/cgi-bin` is a script",
			"Files with the executable bit set",
			"The client asks for it with a header"
		], answer: 0,
		hint: "Subject: 'Execution of CGI, based on file extension'.",
		explain: "`cgi_ext <ext> <interpreter>` in a location. The first path segment with such an extension is the script." },

	{ mode: "basic", type: "multi",
		q: "Which system calls does running one CGI script use?",
		options: ["`pipe()`", "`fork()`", "`dup2()`", "`execve()`", "`waitpid()`", "`system()`", "`popen()`"],
		answer: [0, 1, 2, 3, 4],
		hint: "Only functions from the subject's allowed list. Two of these hide a shell and a blocking wait.",
		explain: "pipe (x2), fork, dup2 onto stdin/stdout, execve the interpreter, waitpid to reap. `system`/`popen` are not allowed." },

	{ mode: "basic", type: "single",
		q: "How many pipes does one running script need, and what for?",
		options: [
			"Two: one to write the request body to its stdin, one to read its stdout",
			"One, used in both directions",
			"None: it uses a socket",
			"Three: stdin, stdout and stderr"
		], answer: 0,
		hint: "A pipe only goes one way.",
		explain: "Two pipes. stderr is not piped: it stays the server's log." },

	{ mode: "basic", type: "single",
		q: "Why can't the server just start the script and wait for it to finish?",
		options: [
			"While it waits, every other client would be stuck: the server must never block",
			"Because the script runs as another user",
			"Because C++98 cannot start programs",
			"It can, scripts are fast"
		], answer: 0,
		hint: "One process serves all clients.",
		explain: "The script runs on its own; its pipes join the single `poll()`, and the server keeps serving everybody else meanwhile." },

	{ mode: "basic", type: "single",
		q: "Are the script's pipes in the same `poll()` as the sockets?",
		options: [
			"Yes: one poll set for listeners, clients and pipes",
			"No: a second `poll()` for pipes",
			"No: pipes are read with blocking `read()`",
			"No: the child process writes to the socket directly"
		], answer: 0,
		hint: "How many `poll()` calls are allowed?",
		explain: "Pipes are fds that can wait for data, so they go through the one `poll()`, like sockets." },

	{ mode: "basic", type: "order",
		q: "Put the life of a CGI request in order.",
		items: [
			"The URL ends in `.py`: the server decides to run a script",
			"It creates two pipes and forks",
			"The child plugs the pipes into its stdin/stdout and runs python3",
			"`poll()` drives sending the body in and reading the output out",
			"The output ends: the server collects the child (`waitpid`)",
			"The script's output is turned into the HTTP response"
		],
		hint: "Decide, prepare, run, exchange data, clean up, answer.",
		explain: "Decide it is CGI -> pipe + fork -> exec the interpreter -> move the bytes through `poll()` -> reap the child -> build the response." },

	{ mode: "basic", type: "match",
		q: "Who does what for CGI?",
		left: "TASK", right: "WHO",
		pairs: [
			["Pick the script and the interpreter", "C (http)"],
			["Build the environment variables", "C (http)"],
			["`pipe`, `fork`, `execve`", "B (net)"],
			["Kill a stuck script and `waitpid` it", "B (net)"],
			["Turn the script's output into a response", "C (http)"]
		],
		hint: "Every pid and fd belongs to one module.",
		explain: "C decides what runs and what its output means; B owns the process and the pipes from creation to close." },

	{ mode: "basic", type: "match",
		q: "How did the script end? Match to the answer the client gets.",
		left: "OUTCOME", right: "STATUS",
		pairs: [
			["Exited, valid CGI output", "The script's status (200 by default)"],
			["Exited, output without valid headers", "502"],
			["Killed after 30 s", "504"],
			["`pipe()` or `fork()` failed in the server", "500"]
		],
		hint: "5xx: 0 is ours, 2 is a bad upstream, 4 a slow upstream.",
		explain: "The output decides when the script exits. Bad output -> 502, timeout -> 504, server-side failure -> 500." },

	{ mode: "basic", type: "single",
		q: "The client sent a chunked body to a CGI. What does the script read on stdin?",
		options: [
			"The plain de-chunked body, then EOF; `CONTENT_LENGTH` is its size",
			"The raw chunks with their sizes",
			"Nothing: chunked bodies are refused for CGI",
			"The body, but only after the client closes the connection"
		], answer: 0,
		hint: "Subject: 'the CGI will expect EOF as the end of the body'.",
		explain: "The parser un-chunks, the loop writes the body and closes stdin after the last byte: the script sees EOF." },

	{ mode: "basic", type: "single",
		q: "The script prints headers and a body but no `Content-Length`. How does the server know the body is complete?",
		options: [
			"EOF on the script's stdout marks the end",
			"It waits 30 s",
			"It answers 502",
			"It counts the lines"
		], answer: 0,
		hint: "Subject: 'If no content_length is returned from the CGI, EOF will mark the end'.",
		explain: "The body runs to EOF; the server then sends it with its own `Content-Length`." },

	{ mode: "basic", type: "single",
		q: "In which directory does the script run?",
		options: [
			"The script's own directory (the child `chdir`s there before `execve`), so relative paths work",
			"The server's working directory",
			"`/tmp`",
			"The `upload_store` directory"
		], answer: 0,
		hint: "Subject: 'The CGI should be run in the correct directory for relative path file access'.",
		explain: "The job carries `dir`; the child changes into it, so `open(\"data.txt\")` in the script finds its neighbour." },

	{ mode: "basic", type: "single",
		q: "A script loops forever (`while True: pass`). What happens?",
		options: [
			"After 30 s the server kills it, reaps it and answers 504",
			"The client waits forever",
			"The whole server hangs",
			"The idle timer closes the connection after 60 s without an answer"
		], answer: 0,
		hint: "The CGI has its own clock.",
		explain: "The CGI clock (30 s, not reset) kills it: 504. Other clients are served normally meanwhile." },

	{ mode: "basic", type: "single",
		q: "The client disconnects while its script is running. What happens to the script?",
		options: [
			"It is killed, reaped and both pipes are closed; no answer is built",
			"It runs to the end and its output is dropped",
			"It becomes a zombie",
			"It keeps running and is answered on the next connection"
		], answer: 0,
		hint: "The Connection owns its script.",
		explain: "Closing the connection deletes its `CgiProcess`, whose destructor kills, reaps and closes. No zombie, no leaked fd." },

	{ mode: "basic", type: "single",
		q: "Does the script's exit code decide the HTTP status?",
		options: [
			"No: the output decides, as in nginx",
			"Yes: 0 is 200, anything else 500",
			"Yes: the exit code is the status",
			"Only for Python scripts"
		], answer: 0,
		hint: "A script can answer 404 and exit 0.",
		explain: "The exit code is ignored; only a death by signal (seen in time) is treated as a crash (502)." },

	{ mode: "basic", type: "match",
		q: "Match each CGI environment variable to its value.",
		left: "VARIABLE", right: "VALUE",
		pairs: [
			["`REQUEST_METHOD`", "`GET`, `POST`..."],
			["`QUERY_STRING`", "What follows `?` in the URL (set even when empty)"],
			["`CONTENT_LENGTH`", "Size of the body on stdin"],
			["`REMOTE_ADDR`", "The client's IP address"],
			["`SCRIPT_NAME`", "The script's URL path, e.g. `/cgi-bin/hello.py`"],
			["`PATH_INFO`", "Extra path after the script in the URL"]
		],
		hint: "Subject: 'the full request and arguments provided by the client must be available to the CGI'.",
		explain: "RFC 3875 names. Other request headers go in as `HTTP_*` (e.g. `HTTP_USER_AGENT`)." },

	{ mode: "basic", type: "odd",
		q: "Find the FALSE statement about CGI in our server.",
		options: [
			"The HTTP handler forks the script and reads its output",
			"A script that dies from a signal gets a 502",
			"No zombie lives longer than one loop pass after exiting",
			"The script's stderr goes to the server's log"
		], answer: 0,
		hint: "Which module owns pids and fds?",
		explain: "C only describes the job and parses the output. B forks, polls the pipes and reaps." },

	{ mode: "basic", type: "single",
		q: "Why use CGI at all, rather than static files?",
		options: [
			"To produce dynamic content: a program builds the answer for each request (forms, data, anything computed)",
			"To make static files load faster",
			"To compress pages",
			"To serve images"
		], answer: 0,
		hint: "A static file is the same for every visitor.",
		explain: "A CGI script can read the request (query, form data) and generate a different page each time." },

	{ mode: "basic", type: "single",
		q: "What does the script read on its stdin?",
		options: [
			"The request body, e.g. the data of a POSTed form (nothing for a GET)",
			"The whole raw HTTP request",
			"The config file",
			"The client's socket"
		], answer: 0,
		hint: "The headers arrive another way: environment variables.",
		explain: "Environment variables describe the request; stdin carries its body, followed by EOF." },

	{ mode: "basic", type: "single",
		q: "A Python CGI script prints `Content-Type: text/html`, an empty line, then `<h1>Hi</h1>`. What does the browser get?",
		options: [
			"200 OK with an HTML page saying Hi: the server adds the status line and the other headers",
			"Nothing: the script must print `HTTP/1.1 200 OK` itself",
			"502: no `Content-Length`",
			"The text `Content-Type: text/html` on the page"
		], answer: 0,
		hint: "The script writes CGI headers, not a full HTTP response.",
		explain: "The server turns the script's headers + body into a real HTTP response: status line, `Content-Length`, `Date`..." },

	{ mode: "basic", type: "single",
		q: "A form sends `GET /cgi-bin/search.py?q=webserv`. How does the script get `q=webserv`?",
		options: [
			"In the `QUERY_STRING` environment variable",
			"On its stdin",
			"As a command-line argument",
			"It reads it from the client socket"
		], answer: 0,
		hint: "Everything about the request except the body goes in the environment.",
		explain: "`QUERY_STRING=q=webserv`. A POST form would put its data on stdin instead." },

	/* ---------------- advanced ---------------- */

	{ mode: "advanced", type: "single",
		q: "`/usr/bin/python3` does not exist, so `execve` fails in the child. What happens?",
		options: [
			"The child exits(1) with no output; the server sees EOF with nothing and answers 502",
			"The server crashes",
			"The child keeps running as a copy of the server",
			"500, detected before the fork"
		], answer: 0,
		hint: "After `fork()`, the failure happens in another process.",
		explain: "The child exits at once without output. Empty output is not a valid CGI response: 502." },

	{ mode: "advanced", type: "single",
		q: "After `fork()`, the child has a copy of every server fd (listeners, clients...). Why must it close them?",
		options: [
			"Otherwise the script keeps clients connected and ports bound as long as it runs",
			"To save memory",
			"`execve` fails if they are open",
			"It doesn't need to"
		], answer: 0,
		hint: "A socket is only really closed when every process holding it closes it.",
		explain: "The child closes every fd the loop knows. Close-on-exec cannot be used: it needs `F_SETFD`, and the subject allows only `F_SETFL`." },

	{ mode: "advanced", type: "single",
		q: "What must the script's output contain at least, for a valid answer?",
		options: [
			"A header block ended by an empty line, with at least one of `Status`, `Content-Type` or `Location`",
			"A full `HTTP/1.1 200 OK` status line",
			"Only a body",
			"A `Content-Length`"
		], answer: 0,
		hint: "RFC 3875. The script does not write the status line itself.",
		explain: "CGI headers, empty line, body. Missing all of Status / Content-Type / Location -> 502." },

	{ mode: "advanced", type: "single",
		q: "The script prints `Location: /done` and no `Status`. What does the client get?",
		options: ["302 with `Location: /done`", "200", "301", "502"],
		answer: 0,
		hint: "A redirect without an explicit status.",
		explain: "`Location` without `Status` means 302. `Status: 303 See Other` would set the code explicitly." },

	{ mode: "advanced", type: "single",
		q: "URL `/cgi-bin/x.py/a/b`: which part is the script, which is `PATH_INFO`?",
		options: [
			"Script `/cgi-bin/x.py`, `PATH_INFO` = `/a/b`",
			"Script `/cgi-bin/x.py/a/b`, no `PATH_INFO`",
			"Script `b`, `PATH_INFO` = `/cgi-bin/x.py/a`",
			"404: a file cannot have a path after it"
		], answer: 0,
		hint: "The script is the first segment with a CGI extension.",
		explain: "Everything after the first `.py` segment is `PATH_INFO`." },

	{ mode: "advanced", type: "single",
		q: "Why is a request header `Proxy: ...` NOT passed to the script as `HTTP_PROXY`?",
		options: [
			"Scripts read `HTTP_PROXY` as their outgoing proxy setting: a client could redirect the script's traffic ('httpoxy')",
			"Because proxies are not supported",
			"It is too long",
			"Because the subject forbids it"
		], answer: 0,
		hint: "Many HTTP libraries read a variable with that exact name.",
		explain: "The httpoxy vulnerability. `Transfer-Encoding` is skipped too: the body is no longer chunked." },

	{ mode: "advanced", type: "single",
		q: "Why does the job always set `REDIRECT_STATUS=200`?",
		options: [
			"`php-cgi` refuses to run without it (security check)",
			"It is the status the script must return",
			"Python needs it",
			"It tells the script to redirect"
		], answer: 0,
		hint: "One specific interpreter checks it.",
		explain: "php-cgi with `force-cgi-redirect` only runs when this variable says a server launched it." },

	{ mode: "advanced", type: "single",
		q: "The script's stdout reached EOF but the process is still alive (or it closed stdout and keeps working). What happens?",
		options: [
			"The client is answered now; the script is reaped later, or killed at the CGI timeout",
			"The server waits for it to exit before answering",
			"The server kills it at once",
			"The answer is dropped"
		], answer: 0,
		hint: "The answer is complete; only the process is left.",
		explain: "It moves to `_orphans`; `checkTimeouts` reaps it or kills it at the timeout. No zombies." },

	{ mode: "advanced", type: "single",
		q: "The script never reads its stdin, and the request has a big body. What happens?",
		options: [
			"Writing fails once the script stops reading (`POLLERR`); stdin is closed and the output is still read",
			"The server blocks on `write()`",
			"The server crashes from SIGPIPE",
			"413"
		], answer: 0,
		hint: "SIGPIPE is ignored in the server, and every pipe write goes through `poll()`.",
		explain: "A failed write just closes the script's stdin. Its output is still read and answered." },

	{ mode: "advanced", type: "single",
		q: "What is in a `CgiJob`?",
		options: [
			"`argv` ({interpreter, script}), `env` (`NAME=value` strings), `dir` (where to chdir): plain data, no fd, no pid",
			"The pid and the two pipe fds",
			"A pointer to the Connection",
			"The script's output"
		], answer: 0,
		hint: "It crosses the boundary from C to B.",
		explain: "Plain data, so `handle()` can be unit-tested by looking at the job, and every fd/pid stays in B." },

	{ mode: "advanced", type: "match",
		q: "Match each function to its job.",
		left: "FUNCTION", right: "JOB",
		pairs: [
			["`findCgiTarget()`", "Is this path a script? Interpreter, script path, SCRIPT_NAME, PATH_INFO, query"],
			["`makeCgiJob()`", "argv + environment + working directory"],
			["`parseCgiOutput()`", "The script's stdout -> status, headers, body (false: 502)"],
			["`CgiProcess::start()`", "pipe, fork, execve"],
			["`CgiProcess::reap()`", "`waitpid` without blocking: Running, Exited or Crashed"]
		],
		hint: "Three pure functions in C, then B's process class.",
		explain: "C: findCgiTarget -> makeCgiJob, later parseCgiOutput (inside finishCgi). B: CgiProcess runs and reaps." },

	{ mode: "advanced", type: "match",
		q: "`CgiOutcome` -> what `finishCgi()` answers.",
		left: "OUTCOME", right: "ANSWER",
		pairs: [
			["`CgiExited`", "The parsed output, or 502 if invalid"],
			["`CgiCrashed`", "502, even with output"],
			["`CgiTimedOut`", "504"],
			["`CgiNotStarted`", "500"]
		],
		hint: "Crashed means a signal B did not send.",
		explain: "`finishCgi()` always returns `Respond`. Errors use the server's `error_page`; keep-alive and HEAD follow the request." },

	{ mode: "advanced", type: "single",
		q: "`findCgiTarget()` succeeds but `CgiTarget::scriptPath` is empty. Meaning?",
		options: [
			"The path escaped the location's root (`resolvePath()` returned \"\"): 403",
			"The script does not exist: 404",
			"No interpreter: 500",
			"The script is in the current directory"
		], answer: 0,
		hint: "Where does `scriptPath` come from?",
		explain: "It is `resolvePath()`'s result. Empty = escape -> 403. Existence (404) is checked by `handle()` with a stat." },

	{ mode: "advanced", type: "single",
		q: "Nothing follows the script in the URL (`/cgi-bin/x.py`). What is `PATH_INFO`, and why?",
		options: [
			"`/cgi-bin/x.py`, the script's own path: the 42 `cgi_tester` fails otherwise (an RFC 3875 deviation)",
			"Empty, as RFC 3875 says",
			"`/`",
			"Not set"
		], answer: 0,
		hint: "One documented deviation from the RFC.",
		explain: "The tester rebuilds the URL from `REQUEST_URI` and wants `PATH_INFO` to match it. With extra path (`/x.py/a/b`) we stay RFC-correct." },

	{ mode: "advanced", type: "single",
		q: "Script `www/cgi-bin/hello.py` (relative), `dir` = `www/cgi-bin`. What is `argv[1]`?",
		options: [
			"`hello.py`: the child is already in `dir`, so the file name alone is right",
			"`www/cgi-bin/hello.py`",
			"An absolute path built with `getcwd()`",
			"`/cgi-bin/hello.py`"
		], answer: 0,
		hint: "The child `chdir`s before `execve`; `getcwd` is not in the allowed list.",
		explain: "Relative scripts are passed by file name (also as `SCRIPT_FILENAME`); absolute ones are kept as they are." },

	{ mode: "advanced", type: "single",
		q: "What does `CgiProcess`'s destructor do, and why does it matter?",
		options: [
			"Kills the script if running, reaps it, closes both pipes: client gone, exception and shutdown all take the same path",
			"Nothing: the loop cleans up",
			"Waits for the script to finish",
			"Writes the output to the client"
		], answer: 0,
		hint: "RAII.",
		explain: "Whatever path ends the request, deleting the object leaves no zombie and no fd behind." },

	{ mode: "advanced", type: "single",
		q: "Who owns a `CgiProcess` while it runs, and after the client was answered?",
		options: [
			"The `Connection` (`setCgi` / `releaseCgi`); once answered while still running, the loop's `_orphans` list",
			"The `RequestHandler`",
			"A global list from the start",
			"Nobody: the kernel cleans up"
		], answer: 0,
		hint: "Two owners in sequence, never two at once.",
		explain: "The connection owns it from the moment it exists, so closing a failed client also kills its script. Orphans are reaped by `checkTimeouts`." },

	{ mode: "advanced", type: "single",
		q: "Each pipe entry in the poll set carries the client fd AND the script's id (`PollOwner`). Why the id?",
		options: [
			"A pipe closed earlier in the same pass can have its fd number reused by a new script; the id stops a stale event hitting the new pipe",
			"To sort the poll set",
			"For logging only",
			"The kernel needs it"
		], answer: 0,
		hint: "fd numbers are recycled immediately.",
		explain: "An event is applied only if that client still runs that very script." },

	{ mode: "advanced", type: "single",
		q: "Why are `argv` and `envp` (the `char*` arrays) built BEFORE `fork()`?",
		options: [
			"So nothing allocates in the child: an allocation failure there could not be handled safely",
			"`execve` requires it",
			"To save time in the child",
			"So the parent can free them"
		], answer: 0,
		hint: "Never crash, even on `bad_alloc`, even in a child.",
		explain: "Between fork and execve the child only does syscalls on prepared data. If execve fails: `std::exit(1)` with no output." },

	{ mode: "advanced", type: "single",
		q: "Why is `CgiCrashed` only 'best effort'?",
		options: [
			"stdout reaches EOF while the script is still exiting, so `waitpid(WNOHANG)` often still says 'running' at that moment",
			"Signals cannot be detected",
			"Because `kill()` may fail",
			"Python never crashes"
		], answer: 0,
		hint: "Which comes first: the pipe closing or the process being reapable?",
		explain: "Only a death already visible is `CgiCrashed`; otherwise `CgiExited` and the output decides (a half answer -> 502)." },

	{ mode: "advanced", type: "single",
		q: "`CgiProcess::readSome()` returns false. Meaning?",
		options: [
			"EOF or a read error: stdout is closed, the output is complete",
			"No data yet, try again",
			"The script crashed",
			"The buffer is full"
		], answer: 0,
		hint: "`read() <= 0` on a pipe.",
		explain: "No `errno` check: `<= 0` means that pipe is done. The loop then calls `endCgi()`." },

	{ mode: "advanced", type: "single",
		q: "The parent's pipe ends are `O_NONBLOCK`. What about the child's ends?",
		options: [
			"They stay blocking: scripts expect normal blocking stdin/stdout",
			"Also non-blocking",
			"They are closed",
			"They become sockets"
		], answer: 0,
		hint: "A Python script calling `sys.stdin.read()` does not expect EAGAIN.",
		explain: "Only the server must never block; the script is its own process and may block on its stdin." },

	{ mode: "advanced", type: "single",
		q: "In the child, before `execve`, `SIGPIPE` is set back to `SIG_DFL`. Why?",
		options: [
			"The server ignores SIGPIPE, and ignored signals stay ignored across `execve`; scripts expect the default",
			"To kill the server",
			"So the script can send signals",
			"It is required by `dup2`"
		], answer: 0,
		hint: "Signal dispositions: handlers are reset by execve, SIG_IGN is not.",
		explain: "A script writing to a closed pipe should die normally, as it would when launched from a shell." },

	{ mode: "advanced", type: "single",
		q: "`parseCgiOutput()`: the script sends `Content-Length: 100` but only 40 body bytes. Result?",
		options: ["502: a declared length longer than the output is invalid", "A 40-byte body", "Padding to 100", "504"],
		answer: 0,
		hint: "A longer body would be cut to the declared length; a shorter one...",
		explain: "Longer than declared: cut. Shorter than declared: the script did not finish its answer -> 502." },

	{ mode: "advanced", type: "single",
		q: "What remains to be done for CGI (as of this branch)?",
		options: [
			"`handle()` must return `CgiPending` once it routes requests; both sides are built and tested",
			"Nothing, CGI is served end to end",
			"The loop cannot run jobs yet",
			"`parseCgiOutput()` is not written"
		], answer: 0,
		hint: "Check the Status table at the top of ARCHITECTURE.md.",
		explain: "C builds the job and parses output; B runs jobs. Wiring waits for request routing in `handle()`." }
];
