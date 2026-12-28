# HTTP module — parsing, routing, answers

Turns request bytes into answer bytes. Asks the config module where a request goes;
never touches a socket. Disk files are read and written directly (the subject exempts
them from `poll()`).

---

## The files

```
  HttpRequest      incremental parser: one per connection, owned by the loop
  RequestHandler   the entry point: one for the process, keeps no per-request state
  Route            where a request goes: server, location, cleaned path, query, file
  Uri              normalizeTarget(): split, decode, resolve . and ..;  encodePath()
  HttpResponse     the bytes of an answer: status line, headers, body
  ErrorPage        errorResponse(): the server's error_page, or a built-in page
  HttpStatus       reasonPhrase(): 404 -> "Not Found"
  StaticFile       GET:    serveStatic(), mimeType()
  Autoindex        GET:    the listing of a folder without an index file
  Upload           POST:   storeUpload()
  Delete           DELETE: deleteFile()
  Cgi              CGI:    findCgiTarget(), makeCgiJob(), parseCgiOutput()
  FileUtils        checkFile(), readFile(): regular disk files only
  HttpUtils        toLower(), trim(), hexValue()

  bonus/Session         SessionStore, cookieValue()            make bonus
  bonus/SessionHandler  RequestHandler plus sessions for CGI   make bonus
```

---

## From request to response

```
  handle(request, client)
  |  the parser refused it?                          -> its code, always close
  |  findRoute()
  |    1. matchServer(client.local, Host)            (config)
  |    2. normalizeTarget(target) -> path, query     bad        -> 400
  |    3. matchLocation(path)                        (config)   none -> 404
  |    4. the location has return                               -> its code + Location
  |       method not allowed                                    -> 405 + Allow
  |       resolvePath(path) -> route.file            escapes    -> 403
  |  dispatch(route)
  |    an extension with cgi_ext  -> CgiPending{job}  (the loop runs it)
  |    GET -> serveStatic()   POST -> storeUpload()   DELETE -> deleteFile()
  v
  finish(): Connection header, HEAD, buffer()       -> Respond
```

Every answer leaves through `finish()`, so the `Connection` header and
`HandlerResult::close` can never disagree. `bodyLimit()` runs steps 1 to 3 on the same
cleaned path, so `/upload/../x` cannot borrow `/upload`'s larger limit.

---

## The parser

`feed()` takes bytes however they are split, even one at a time.

```
  RequestLine -> Headers -> WaitLimit -> FixedBody ------------------------> Done
                                 |                                          ^
                                 +---> ChunkSize -> ChunkData -> ChunkDataEnd
                                          ^   | size 0                    |
                                          |   +-> Trailers ---------------+
                                          +-------------------------------+
```

`WaitLimit` is the `HeadersDone` pause: the loop sets the location's body limit, then
the body is read (ARCHITECTURE.md, *Contracts*).

| refused | status |
|---|---|
| request line over 8 KB | 414 |
| header lines over 8 KB in all (trailers: the same budget) | 431 |
| a malformed request line, a bad byte in the target, a target not starting with `/` | 400 |
| a header without `:`, a space before `:`, a control byte, obsolete line folding | 400 |
| HTTP/1.1 without `Host`; `Host` or `Content-Length` twice | 400 |
| `Content-Length` and `Transfer-Encoding` together (request smuggling) | 400 |
| a bad chunk size, a chunk line over 1 KB, chunk data longer than its size | 400 |
| an unknown method; a `Transfer-Encoding` other than `chunked` | 501 |
| a version other than 1.0 / 1.1 | 505 |
| a body over `client_max_body_size` (or a `Content-Length` of 1 GB or more) | 413 |

Accepted, as nginx does: a bare LF as line end (`nc` sends it), empty lines before the
request line, the absolute form `GET http://host:8080/a` (its host replaces `Host`),
repeated headers (joined with `, `), chunk extensions and trailers (dropped). A known
method we do not implement (`PUT`, `HEAD` ...) passes the parser and gets 405 from
routing.

---

## Routing rules

- **Clean the path before matching**: query split off, `%xx` decoded, `.` and `..`
  resolved, `//` merged. Matching first would let `/uploads/../../etc/passwd` inherit
  `/uploads`' rules. `..` above `/`, a bad `%` escape or an escaped control byte is 400.
  The trailing `/` is kept: it tells a folder from a file. The query stays encoded, for
  CGI.
- **A location without `allow_methods` accepts GET only**, so a forgotten line never
  makes a location writable. nginx allows everything there.
- **HEAD gets 405**: `allow_methods` cannot list it, and the 42 tester expects it. The
  answer code still handles HEAD (headers, no body).
- **A location without `root`** is not refused: GET, DELETE and CGI answer 404 there,
  POST uses `upload_store`.
- **CGI comes after these checks**: a script where the method is refused gets 405 and
  never runs.

---

## Answers

```
  HTTP/1.1 <code> <reason>
  Server: webserv
  Date: <GMT date>
  Content-Type: ...        only with a body that has a type
  Content-Length: ...      always with a body; 204 and 304 have neither
  Connection: keep-alive | close
  <other headers>          Location, Allow, Set-Cookie, a CGI script's headers
```

- `addHeader()` ignores the headers only `buffer()` can get right (`Server`, `Date`,
  `Content-Length`, `Connection`, `Transfer-Encoding`), so a script's header never
  appears twice. A CR or LF in a name or value drops the header (response splitting).
- **Keep-alive**: HTTP/1.1 stays open unless `Connection: close`, HTTP/1.0 closes unless
  `Connection: keep-alive`. After a parse error or a 408: always close.
- **Error pages**: the server's `error_page` for that code, else a built-in page in
  nginx's layout. A missing `error_page` file never changes the status. Without a server
  (a request too broken for `Host`), the built-in page.

---

## GET

`serveStatic()`; the codes are nginx's.

| request | answer |
|---|---|
| a regular file | 200, `Content-Type` from the extension; unknown: `application/octet-stream` |
| a folder, no `/` at the end | 301 to the same URL with `/` (relative links need it) |
| a folder with `/` | its `index` file |
| a folder without an index file | the listing if `autoindex on`, otherwise 404 |
| a file with `/` at the end (`/style.css/`) | 404 |
| missing / not readable / no `root` | 404 / 403 / 404 |
| not a regular file (a FIFO would block) | 403 |
| the file cannot be opened (out of fds) | 500 |

- **A folder without an index file is 404**, not nginx's 403: the 42 tester requires
  it. An index that exists but cannot be read stays 403.
- **The listing** (`Autoindex.cpp`) copies nginx's page: parent link, folders first,
  sorted, date and size, hidden files left out. Names are URL-encoded in links and
  HTML-escaped in text, so an uploaded file name cannot inject markup.

---

## POST: uploads

Every POST that is not CGI goes to `storeUpload()`. The location needs `upload_store`
(403 without it), and that folder must be writable (500 otherwise).

| body | stored as |
|---|---|
| `multipart/form-data` | one file per part with a `filename`; plain fields ignored; no file at all: 400 |
| anything else | one file named by the URL: `POST /uploads/a.txt` -> `a.txt`, `POST /uploads` -> `upload-<time>` |

- **Names stay in the store**: only the last segment of a `filename` is kept
  (`../../a.txt` -> `a.txt`); a hidden name, a control byte or over 255 bytes is 400; a
  folder in the URL is 403, the store is flat.
- **Nothing is overwritten**: `O_CREAT | O_EXCL`; a taken name becomes `a-1.txt`,
  `a-2.txt` ... (409 after 1000).
- **All or nothing**: the whole body is checked before the first write; if a write
  fails, the files of that request are removed (500).
- **201 Created** with the list of stored names, and `Location` when a GET can reach the
  file (the location's `root` is the store, as in `default.conf`).

---

## DELETE

`deleteFile()`, on any file under the location's `root`: `allow_methods` is the
permission.

| request | answer |
|---|---|
| a regular file | removed, 204 |
| missing, or a path through a file (`/a.txt/x`) | 404 |
| a file with `/` at the end | 404, as for GET |
| a folder, with or without `/` | 403, never removed |
| the folder holding the file is not writable | 403 |
| the removal fails anyway | 500 |

The folder decides, not the file: removing a name changes its folder, so the check is
`access(folder, W_OK | X_OK)`, as `rm` does. The removal is `std::remove()`: `unlink`
is not in the subject's list.

---

## CGI

The handler only describes the script; the loop runs it (NET_MODULE.md, *Running a CGI
script*). Three pure functions in `Cgi.hpp`:

```cpp
bool   findCgiTarget(const LocationConfig &, const std::string &path,
                     const std::string &query, CgiTarget &);        // false: not CGI
CgiJob makeCgiJob(const CgiTarget &, const HttpRequest &, const Client &);
bool   parseCgiOutput(const std::string &output, HttpResponse &);   // false: 502
```

- **Which script**: the first path segment whose extension has a `cgi_ext`; the rest is
  `PATH_INFO` (`/cgi-bin/x.py/a/b` -> script `/cgi-bin/x.py`, `PATH_INFO` `/a/b`).
- **Before it runs**: outside the root, a folder or an unreadable file is 403. The
  script needs no execute bit: the interpreter runs it.
- **A missing script still runs**, as nginx hands any matching URL to FastCGI. The 42
  tester requires it (`POST /directory/youpla.bla` must reach `cgi_tester`). Where the
  interpreter needs the file, it gives no valid answer, and `finishCgi()` says 404.
- **The job**: `argv = { interpreter, script }`; the child runs in the script's folder,
  so relative paths in the script work, and the script is passed by its file name.
- **The environment** (RFC 3875): `GATEWAY_INTERFACE`, `SERVER_SOFTWARE`,
  `SERVER_PROTOCOL`, `SERVER_NAME`, `SERVER_PORT`, `REQUEST_METHOD`, `REQUEST_URI`,
  `SCRIPT_NAME`, `SCRIPT_FILENAME`, `PATH_INFO`, `QUERY_STRING`, `REMOTE_ADDR`,
  `REMOTE_PORT`, `REDIRECT_STATUS=200`, `CONTENT_LENGTH` and `CONTENT_TYPE` with a body,
  and every other header as `HTTP_*`, except `Transfer-Encoding` (the body is already
  de-chunked) and `Proxy` ("httpoxy").
- **One deviation**: with nothing after the script, `PATH_INFO` should be empty; it is
  the script's path, because the 42 `cgi_tester` answers 500 otherwise.
- **The output**: headers until the first empty line; at least one of `Status`,
  `Content-Type`, `Location`. `Location` alone gives 302. Without `Content-Length` the
  body runs to EOF; a `Content-Length` longer than the output is 502.

| outcome | answer |
|---|---|
| `CgiExited` | the parsed answer; invalid output 502, or 404 when the script file does not exist |
| `CgiCrashed` | 502, even with output |
| `CgiTimedOut` | 504 |
| `CgiNotStarted` | 500 |

**Several interpreters (bonus).** A location may list several `cgi_ext`; the extension
picks the interpreter. `default.conf` runs `.py` with `python3` and `.php` with
`php-cgi`. PHP needs no special case, but `php-cgi` is strict: it refuses to run
without `REDIRECT_STATUS`, opens the script from `SCRIPT_FILENAME`, and parses `$_GET` /
`$_POST` itself from `QUERY_STRING`, `CONTENT_TYPE` and `CONTENT_LENGTH`. Without
`php-cgi` installed, `-t` warns and a `.php` request gets 502.

---

## Sessions (bonus)

`make bonus` builds `webserv_bonus` with `SessionHandler` in place of `RequestHandler`.
The browser holds only an id in the `sid` cookie; the values stay in the server's
memory and are gone when it stops. CGI scripts use them, as PHP's `$_SESSION`: files,
uploads and error pages never get a cookie.

```
 browser                      webserv_bonus                         script
 GET /cgi-bin/session.py ---> handle(): no sid cookie
                              env SESSION_ID=                  ---> visits = 0 + 1
                              finishCgi()  <--- X-Session-Set: visits=1
                              new session 4f1c..., line removed
 <--- 200, Set-Cookie: sid=4f1c...; Path=/; HttpOnly; SameSite=Lax

 GET, Cookie: sid=4f1c... --> handle(): session found
                              env SESSION_ID=4f1c..., SESSION_VISITS=1  --->  ...
```

| the script writes | the server |
|---|---|
| `X-Session-Set: user=ana` | stores `user`; later runs get `SESSION_USER=ana` |
| `X-Session-Set: user=` | removes `user` |
| `X-Session-Destroy: 1` | forgets the session, sends `Set-Cookie: sid=; ...; Max-Age=0` |

- **In**: when `handle()` returns `CgiPending`, `SESSION_ID` and one `SESSION_<KEY>` per
  value join the env. `SESSION_ID` is set even without a session (empty), so a script
  knows it runs under `webserv_bonus`.
- **Out**: `finishCgi()` takes the `X-Session-*` lines out before parsing, so the
  browser never sees them, and applies them only to a valid answer. A new session's
  `Set-Cookie` goes in front of the script's headers.
- **A session starts with the first value stored**, not the first request: curl, the
  tester and siege send no cookies and would fill the store.
- **Ids**: 16 bytes from `/dev/urandom`, 32 hex digits (read like the config file:
  neither socket nor pipe). Without random bytes, no session; an unknown id is never
  adopted.
- **Limits** (`webserv_bonus.hpp`): 30 min idle; 1024 sessions, the least recently used
  goes; 16 keys (letters, digits, `_`), values up to 256 bytes.
- **The cookie has no `Max-Age`**: it lasts until the browser closes, like PHP's
  `PHPSESSID`. `HttpOnly` hides it from page scripts, `SameSite=Lax` from other sites'
  forms.
- Two scripts of one session at once both read the old values; the last answer wins.
- The store is state across requests, so it is `mutable`: the loop keeps the `const`
  interface.

Demo: `www/cgi-bin/session.py`, a visit counter with log in and log out.

---

## Testing

| file | checks |
|---|---|
| `tests/unit/http_request.cpp` | every split of a request, each refusal and its code, chunked, pipelining |
| `tests/unit/http_response.cpp` | headers, HEAD, 204, error pages custom and built-in |
| `tests/unit/uri.cpp`, `routing.cpp` | path cleaning; the routing steps and rules (`route.conf`) |
| `tests/unit/handler.cpp` | the contract: `bodyLimit()`, 413, keep-alive, `finishCgi()` |
| `tests/unit/static_file.cpp`, `autoindex.cpp`, `upload.cpp`, `delete.cpp` | GET, the listing, POST, DELETE on a temporary tree |
| `tests/unit/cgi.cpp`, `session.cpp` | the CGI functions and job; the session store and handler |

The same through the real binary: `tests/py/`, see [TESTING.md](TESTING.md).
