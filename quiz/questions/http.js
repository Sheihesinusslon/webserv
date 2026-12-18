// HTTP (part C): parsing requests, building responses, status codes, the B/C contract.
QUIZ_BANK.http = [

	/* ---------------- basic ---------------- */

	{ mode: "basic", type: "match",
		q: "Match each status code to its meaning in our server.",
		left: "CODE", right: "WHEN",
		pairs: [
			["400", "Malformed request (bad request line, missing Host in HTTP/1.1...)"],
			["403", "Forbidden: path escapes the root, no permission"],
			["404", "The file does not exist"],
			["405", "Method not in the location's `allow_methods`"],
			["413", "Body bigger than `client_max_body_size`"]
		],
		hint: "4xx: the client's fault. Each one names a different problem.",
		explain: "400 malformed, 403 forbidden, 404 missing, 405 method not allowed, 413 body too large." },

	{ mode: "basic", type: "single",
		q: "`Content-Length: 50000000` on a location with a 1 MB limit. When is 413 sent?",
		options: [
			"Right after the headers, before any of the body is read",
			"After the whole 50 MB body arrived",
			"After the first 1 MB",
			"Never: the body is truncated to 1 MB"
		], answer: 0,
		hint: "Why buffer 50 MB just to refuse it?",
		explain: "The declared length is checked at `HeadersDone`. A chunked body is refused as soon as a chunk would pass the limit." },

	{ mode: "basic", type: "match",
		q: "Keep-alive rules: what happens after the answer?",
		left: "REQUEST", right: "CONNECTION",
		pairs: [
			["HTTP/1.1, no Connection header", "Stays open"],
			["HTTP/1.1 + `Connection: close`", "Closes"],
			["HTTP/1.0, no Connection header", "Closes"],
			["HTTP/1.0 + `Connection: keep-alive`", "Stays open"]
		],
		hint: "1.1 is persistent by default, 1.0 is not.",
		explain: "HTTP/1.1 defaults to keep-alive, HTTP/1.0 to close; the `Connection` header flips the default." },

	{ mode: "basic", type: "single",
		q: "Why is `Content-Length` so important in a keep-alive response?",
		options: [
			"It tells the client where this response ends and the next one can start on the same connection",
			"Browsers refuse responses without it",
			"It is used for caching",
			"It is only needed for images"
		], answer: 0,
		hint: "Without it, the only way to end the body is to close the connection.",
		explain: "On a persistent connection the client needs the body size to know the response is complete." },

	{ mode: "basic", type: "order",
		q: "Inside C, put the handling of a request in order.",
		items: [
			"Normalise the URI: strip the query, percent-decode, resolve `.` and `..`",
			"Ask A for the server block, the location and the file path",
			"Check the location rules: method (405), redirect (301), path escape (403)",
			"Run the handler: file, autoindex, upload, delete or CGI",
			"Serialize the status line, headers and body into one buffer"
		],
		hint: "Clean the input before using it to route.",
		explain: "Normalise -> route -> enforce rules -> handle -> serialize. B then sends the buffer." },

	{ mode: "basic", type: "single",
		q: "`autoindex on` and a request for a directory that has no index file. What does nginx answer (our reference)?",
		options: [
			"A generated HTML listing of the directory",
			"404",
			"403",
			"The first file in the directory"
		], answer: 0,
		hint: "That is what 'directory listing' means.",
		explain: "With autoindex: a listing. With autoindex off and no index file, nginx answers 403." },

	{ mode: "basic", type: "single",
		q: "How does a browser upload a file with an HTML form?",
		options: [
			"POST with `Content-Type: multipart/form-data`: parts separated by a boundary, each with its own headers",
			"PUT with the raw file",
			"GET with the file in the query string",
			"DELETE then POST"
		], answer: 0,
		hint: "Look at the `enctype` of an upload form.",
		explain: "`multipart/form-data`. The server finds the parts by the boundary and stores the file in `upload_store`." },

	{ mode: "basic", type: "odd",
		q: "Find the FALSE statement about the HTTP module.",
		options: [
			"It calls `send()` once the response is built",
			"It decides whether the connection is kept open",
			"It never calls `recv`, `send` or `poll`",
			"It can be unit-tested without any socket"
		], answer: 0,
		hint: "Who owns every fd?",
		explain: "C returns bytes; B sends them. C never makes a socket syscall." },

	{ mode: "basic", type: "single",
		q: "`DELETE /uploads/a.txt` on a location whose `allow_methods` is `GET POST`. Answer?",
		options: ["405 Method Not Allowed", "403 Forbidden", "404 Not Found", "501 Not Implemented"],
		answer: 0,
		hint: "DELETE is a method the server knows.",
		explain: "Known method, not allowed in this location: 405, with `Allow: GET, POST`." },

	{ mode: "basic", type: "order",
		q: "Put the parts of an HTTP request in order.",
		items: [
			"Request line: `GET /index.html HTTP/1.1`",
			"Headers: `Host: localhost`, `Content-Length: 12`...",
			"An empty line",
			"The body (optional, e.g. a POST's data)"
		],
		hint: "The empty line separates two of them.",
		explain: "Request line, headers, empty line, body. A response has the same shape with a status line first." },

	{ mode: "basic", type: "match",
		q: "Match each status class to its meaning.",
		left: "CLASS", right: "MEANING",
		pairs: [
			["2xx", "Success"],
			["3xx", "Redirection: look elsewhere"],
			["4xx", "The client made a mistake"],
			["5xx", "The server (or its script) failed"]
		],
		hint: "200 OK, 301, 404, 500.",
		explain: "The first digit says who is responsible. Accurate codes are a subject requirement." },

	{ mode: "basic", type: "match",
		q: "Match each required method to what it does.",
		left: "METHOD", right: "DOES",
		pairs: [
			["GET", "Fetch a resource (a page, a file)"],
			["POST", "Send data to the server (a form, an upload)"],
			["DELETE", "Remove a resource"]
		],
		hint: "Read, create, remove.",
		explain: "The three methods the subject requires." },

	{ mode: "basic", type: "single",
		q: "`FOO / HTTP/1.1` vs `PUT / HTTP/1.1` on a location with `allow_methods GET`. What does each get?",
		options: [
			"`FOO`: 501 (unknown method); `PUT`: 405 (known, but not allowed here)",
			"Both 405",
			"Both 501",
			"Both 400"
		], answer: 0,
		hint: "One is refused by the parser, the other by the location rules.",
		explain: "Unknown method -> 501 from the parser. A real method the location does not allow -> 405 (with an `Allow` header)." },

	{ mode: "basic", type: "single",
		q: "A client sends a small POST. webserv's one `recv()` returns only `POST /cgi-bin/hello.py HTTP/1.1\\r\\nHost: loc`. What does webserv do?",
		options: [
			"The parser keeps these bytes, the loop goes back to `poll()`, and parsing continues when the rest arrives",
			"Answer 400: the headers are incomplete",
			"Call `recv()` again in a loop until the empty line arrives",
			"Close: a request split in two is broken"
		], answer: 0,
		hint: "TCP is a stream of bytes, not a list of messages.",
		explain: "One `recv()` can return half a request, or one and a half. The parser is incremental: it keeps what it has and waits for more, and bytes after a complete request are kept for the next one." },

	{ mode: "basic", type: "single",
		q: "webserv has read a request's headers and now reads its body. How does it know where the body ends?",
		options: [
			"`Content-Length` gives its size, or `Transfer-Encoding: chunked` sends it in pieces, each with its size, ending with a 0-size piece",
			"`Content-Type` gives the size",
			"An empty line after the body",
			"When the client closes the connection"
		], answer: 0,
		hint: "The client must announce it in the headers.",
		explain: "Chunked is for a sender that does not know the total size in advance. The server un-chunks the body before handling it (and before passing it to a CGI). Neither header means no body." },

	{ mode: "basic", type: "single",
		q: "Someone sends `GET / HTTP/1.1` to webserv with no `Host` header. What does webserv answer, and why?",
		options: [
			"400: HTTP/1.1 makes `Host` mandatory, because one IP address can serve several sites and `Host` says which one",
			"200 from the first server block: `Host` is optional",
			"404: no server block matches an empty name",
			"505: such a request is not valid HTTP/1.1"
		], answer: 0,
		hint: "Think of virtual hosting.",
		explain: "webserv compares `Host` (port stripped, lowercased) with the `server_name`s on that address to pick the block. HTTP/1.0 requests may omit it." },

	{ mode: "basic", type: "single",
		q: "In a demo you send the same GET, POST and DELETE requests twice each. Which statement is right?",
		options: [
			"GET changes nothing; repeating GET or DELETE leaves the same end state; repeating a POST can create a second copy",
			"All three change the server; GET just changes less",
			"POST is the safe one, because its data is in the body",
			"The second DELETE crashes the server (500) because the file is gone"
		], answer: 0,
		hint: "'Safe' and 'idempotent' are the words.",
		explain: "GET is safe (read only). GET and DELETE are idempotent: twice ends in the same state (the second DELETE just gets 404). POST is neither: two uploads can store two files." },

	{ mode: "basic", type: "single",
		q: "HTTP is called a **stateless** protocol. What does that mean for webserv?",
		options: [
			"Each request is handled on its own; nothing is remembered from earlier requests, so recognising a user needs cookies (the bonus part)",
			"The server keeps no files on disk",
			"A connection carries only one request",
			"Responses have no status code"
		], answer: 0,
		hint: "Even on a keep-alive connection, the second request does not 'know' the first.",
		explain: "Keep-alive reuses the TCP connection, not any state. A cookie carries an id from a response to the next requests, so the server can recognise the client: sessions build on that." },

	/* ---------------- advanced ---------------- */

	{ mode: "advanced", type: "single",
		q: "Are header names case-sensitive? (`content-length` vs `Content-Length`)",
		options: [
			"No: names are case-insensitive, the parser stores them lowercased",
			"Yes: only the exact capitalisation counts",
			"Only for custom headers",
			"Only in HTTP/1.0"
		], answer: 0,
		hint: "RFC 9110.",
		explain: "Header names ignore case. `header(\"Content-Length\")` and `header(\"content-length\")` give the same value." },

	{ mode: "advanced", type: "match",
		q: "More codes: match each to its meaning.",
		left: "CODE", right: "WHEN",
		pairs: [
			["408", "The request did not finish within 30 s"],
			["414", "Request line (the URL) longer than 8 KB"],
			["431", "Header lines together bigger than 8 KB"],
			["501", "Method we do not know, or a Transfer-Encoding other than chunked"],
			["505", "HTTP version other than 1.0 or 1.1"]
		],
		hint: "4xx limits come from the parser; 5xx here means 'we do not implement that'.",
		explain: "408 timeout, 414 URI too long, 431 headers too large, 501 not implemented, 505 version not supported." },

	{ mode: "advanced", type: "single",
		q: "Why does the parser pause after the headers (`HeadersDone`) before reading the body?",
		options: [
			"The body limit depends on the location, and only Host + path (in the headers) say which location applies",
			"To let the client rest",
			"To check the file exists first",
			"Because the body arrives in another packet"
		], answer: 0,
		hint: "`client_max_body_size` can differ per location.",
		explain: "The parser knows nothing about Config. It stops, the loop asks for the location's limit, sets it, and the body is read under that limit." },

	{ mode: "advanced", type: "single",
		q: "After a refused request (400, 413...), what happens to the connection?",
		options: [
			"It is closed after the error answer",
			"It stays open for the next request",
			"It is closed without an answer",
			"The server waits for the client to close"
		], answer: 0,
		hint: "After a broken request, can you know where the next one starts?",
		explain: "A request the parser refused always closes: the stream position is unknown. If the client is still sending a body, the server first reads and drops it for a few seconds (lingering close, as nginx), so the client sees the answer instead of a connection reset." },

	{ mode: "advanced", type: "multi",
		q: "Which headers does the response builder always write itself?",
		options: ["`Server`", "`Date`", "`Content-Length`", "`Connection`", "`Content-Type` (when there is a body type)", "`Set-Cookie`"],
		answer: [0, 1, 2, 3, 4],
		hint: "The ones every response needs; cookies are a bonus feature.",
		explain: "`buffer()` writes Server, Date, Content-Type, Content-Length and Connection, so they can never appear twice." },

	{ mode: "advanced", type: "single",
		q: "A request has two `Host` headers with different values. Answer?",
		options: ["400: duplicates are ambiguous", "The first one is used", "The last one is used", "Both are tried"],
		answer: 0,
		hint: "Which site was meant?",
		explain: "Duplicate `Host` or `Content-Length` -> 400. Guessing would open the door to confusion attacks." },

	{ mode: "advanced", type: "single",
		q: "What are the four states `HttpRequest::feed()` can return?",
		options: [
			"`Incomplete`, `HeadersDone`, `Complete`, `Error`",
			"`Reading`, `Done`, `Failed`",
			"`RequestLine`, `Headers`, `Body`, `Done`",
			"`Ok`, `Partial`, `BadRequest`, `Timeout`"
		], answer: 0,
		hint: "One of them exists only to set the body limit.",
		explain: "Need more bytes / headers parsed (set the limit now) / whole request / refused, see `errorStatus()`." },

	{ mode: "advanced", type: "order",
		q: "How does B feed a request? Put the calls in order.",
		items: [
			"`request.feed(data, n)` returns `HeadersDone`",
			"`handler.bodyLimit(request, client)`",
			"`request.setMaxBodySize(limit)`",
			"`request.feed(NULL, 0)` resumes and reads the body -> `Complete`",
			"`handler.handle(request, client)` -> `HandlerResult`"
		],
		hint: "The limit must be known before the body is read.",
		explain: "feed -> HeadersDone -> bodyLimit -> setMaxBodySize -> feed(NULL, 0) -> Complete -> handle. Every request goes through HeadersDone once, even a GET." },

	{ mode: "advanced", type: "single",
		q: "After `Complete`, what do `takeLeftover()` and `reset()` do?",
		options: [
			"Take the bytes received after this request (pipelining), forget the request, then feed the leftover back for the next one",
			"Free the body and close the connection",
			"Return the body and clear the headers",
			"Undo the last `feed()`"
		], answer: 0,
		hint: "Three requests in one packet.",
		explain: "`feed()` ignores bytes after Complete. The loop takes them out, resets the parser and feeds them back once the answer is sent." },

	{ mode: "advanced", type: "single",
		q: "Which values can `HttpRequest::errorStatus()` return after `Error`?",
		options: [
			"400, 413, 414, 431, 501, 505",
			"Any 4xx or 5xx",
			"Only 400",
			"400, 404, 405, 500"
		], answer: 0,
		hint: "Only what the parser can tell from the bytes alone: no config, no disk.",
		explain: "Malformed, too large, URI too long, headers too large, not implemented, bad version. 403/404/405 need the config or the disk." },

	{ mode: "advanced", type: "match",
		q: "When does B call each `RequestHandler` method?",
		left: "METHOD", right: "CALLED WHEN",
		pairs: [
			["`bodyLimit()`", "The parser reports `HeadersDone`"],
			["`handle()`", "The request is `Complete` or `Error`"],
			["`timeout()`", "The 30 s request deadline passed"],
			["`finishCgi()`", "A CGI job is over (EOF, timeout, crash, failed start)"]
		],
		hint: "One per moment in a request's life.",
		explain: "Each returns what B needs next: a size, or a `HandlerResult`. `finishCgi()` always returns `Respond`." },

	{ mode: "advanced", type: "match",
		q: "The two kinds of `HandlerResult`: what does B do?",
		left: "KIND", right: "B DOES",
		pairs: [
			["`Respond`", "Queue `response` bytes; if `close`, close once sent"],
			["`CgiPending`", "Run `cgi` (the job), poll its pipes, then call `finishCgi()`"]
		],
		hint: "One is ready now, one arrives later.",
		explain: "A static answer is built in one go. A CGI answer cannot be: `handle()` only describes the job." },

	{ mode: "advanced", type: "single",
		q: "How many `RequestHandler` objects are there, and what state does one keep between requests?",
		options: [
			"One for the whole process, built from the Config; it keeps no per-request state (const methods, everything passed in)",
			"One per connection, holding the request",
			"One per request, deleted after the answer",
			"One per server block"
		], answer: 0,
		hint: "Look at the `const` on its methods.",
		explain: "Stateless: request and client come in as arguments. That is what makes it simple to test and safe to share." },

	{ mode: "advanced", type: "single",
		q: "`errorResponse(code, server)` returns an `HttpResponse`, not bytes. Why?",
		options: [
			"So the caller can still add headers (`Location`, `Allow`) and choose `Connection` before `buffer()`",
			"Because error pages are never sent",
			"Because B serializes it",
			"To avoid copying the page"
		], answer: 0,
		hint: "A 301 needs a `Location`, a 405 an `Allow`.",
		explain: "Body from the configured page or a generated one; the caller finishes the headers, then `buffer()`." },

	{ mode: "advanced", type: "single",
		q: "`readFile(path, content)` returns `int`. What does it mean?",
		options: [
			"0 = success, otherwise the HTTP status that fits: 404, 403 or 500",
			"The number of bytes read",
			"An `errno` value",
			"1 = success, 0 = failure"
		], answer: 0,
		hint: "The caller wants to answer the client directly.",
		explain: "Missing -> 404, no permission or not a regular file -> 403, other failure -> 500." },

	{ mode: "advanced", type: "single",
		q: "Why can `timeout()` not rely on the `Host` header to pick an error page?",
		options: [
			"The request may be only half received, maybe without any headers",
			"Because 408 never has a body",
			"Because B removes the headers",
			"It can, Host is always there"
		], answer: 0,
		hint: "When does the request deadline fire?",
		explain: "408 fires for a request that did not finish: maybe only `GET /ind` arrived. No Host -> no server block to ask." },

	{ mode: "advanced", type: "single",
		q: "What does `HttpRequest::target()` return for `GET /a%20b?x=1 HTTP/1.1`?",
		options: [
			"`/a%20b?x=1`: raw, not decoded, query included",
			"`/a b`",
			"`/a b?x=1`",
			"`/a%20b`"
		], answer: 0,
		hint: "Normalising is a later step.",
		explain: "The parser keeps the raw target. Splitting the query and decoding happen in C's normalisation, before routing." }
];
