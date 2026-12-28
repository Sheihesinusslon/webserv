# HTTP module — parsing, routing, answers

---

## The files

```
  HttpRequest      incremental parser: one per Connection, owned by the loop
  RequestHandler   the entry point: one per process, keeps no per-request state
  Route            where a request goes: server, location, cleaned path, query, file
  Uri              normalizeTarget(): split, decode, resolve . and ..   encodePath()
  HttpResponse     builds the bytes: status line, headers, body
  ErrorPage        errorResponse(): the server's error_page, or a built-in page
  HttpStatus       reasonPhrase(): "404" -> "Not Found"
  StaticFile       GET:    serveStatic(), mimeType()
  Autoindex        GET:    the listing of a folder without index (autoindex on)
  Upload           POST:   storeUpload()
  Delete           DELETE: deleteFile()
  Cgi              CGI:    findCgiTarget(), makeCgiJob(), parseCgiOutput()
  FileUtils        checkFile(), readFile(): disk files only
  HttpUtils        toLower(), trim(), hexValue()

  bonus/Session         SessionStore, cookieValue()           (make bonus)
  bonus/SessionHandler  RequestHandler plus sessions for CGI  (make bonus)
```

---

## From request to response

```
  handle(request, client)
  |
  |  parser said Error?  -> errorResponse(errorStatus()), always close
  |
  |  findRoute(): steps 1 to 4                         refused -> refuse(status)
  |    1. matchServer(client.local, Host)              (A)
  |    2. normalizeTarget(target) -> path, query       bad      -> 400
  |    3. matchLocation(path)                          (A)  none -> 404
  |    4. location has return                               -> its code + Location
  |       method allowed?                                   no   -> 405 + Allow
  |       root set? resolvePath(path) -> route.file    escapes  -> 403
  |
  |  dispatch(route): step 5
  |    cgi_ext matches the path   -> CgiPending{job}   (the loop runs it)
  |    GET                        -> serveStatic()
  |    POST                       -> storeUpload()
  |    DELETE                     -> deleteFile()
  |
  v
  finish(): Connection header, HEAD, buffer()      -> HandlerResult{Respond}
```

Every answer leaves through `finish()`, so the `Connection` header and
`HandlerResult::close` come from the same value and never disagree.

`bodyLimit()`, called at `HeadersDone`, runs steps 1 to 3 on the same cleaned path, so
`/upload/../x` cannot borrow `/upload`'s larger `client_max_body_size`.

---

## The parser

`HttpRequest::feed()` takes bytes however they are split, even one at a time, and
returns `Incomplete`, `HeadersDone`, `Complete` or `Error`. Why `HeadersDone` exists and
how the loop drives it: ARCHITECTURE.md section 4, *Feeding a request*.

```
  RequestLine -> Headers -> WaitLimit -> FixedBody ---------------------> Done
                                 |                                         ^
                                 +----> ChunkSize -> ChunkData -> ChunkDataEnd
                                           ^   | size 0                  |
                                           |   +-> Trailers -------------+
                                           +------------------------------+
```

| refused | status |
|---|---|
| request line longer than 8 KB (`MAX_REQUEST_LINE`) | 414 |
| all header lines together over 8 KB (`MAX_HEADER_SIZE`); trailers get the same budget | 431 |
| not `METHOD SP target SP HTTP/x.y`, bad byte in the target, target not starting with `/` | 400 |
| header without `:`, a space before `:`, a control byte in a value, obsolete line folding | 400 |
| HTTP/1.1 without `Host`; `Host` or `Content-Length` twice | 400 |
| `Content-Length` and `Transfer-Encoding` together (request smuggling) | 400 |
| bad chunk size line, or a chunk line over 1 KB, or data longer than its size | 400 |
| unknown method (`GET HEAD POST PUT DELETE OPTIONS PATCH CONNECT TRACE` are known) | 501 |
| `Transfer-Encoding` other than `chunked` | 501 |
| a version other than 1.0 / 1.1 | 505 |
| body over `client_max_body_size`: `Content-Length` at `HeadersDone`, chunked as soon as a chunk would pass it; a `Content-Length` of 1 GB or more | 413 |

Accepted, as nginx does:

- **A bare LF ends a line** like CRLF (RFC 9112 section 2.2; `nc` sends bare LF).
- **Empty lines before the request line are skipped**: some clients send an extra CRLF
  after a POST body.
- **The absolute form** `GET http://host:8080/a HTTP/1.1` (RFC 9112 section 3.2.2): the
  target becomes `/a` and `host:8080` replaces the `Host` header.
- **Repeated headers** other than `Host` and `Content-Length` are joined with `, `.
- Chunk extensions and trailers are read and dropped.

A known method the server does not implement (`PUT`, `HEAD` ...) passes the parser and
is refused by routing with 405: `allow_methods` accepts only GET, POST and DELETE.

---

## Routing rules

Decisions checked by `tests/unit/routing.cpp`:

- **Normalise before matching.** Strip the query, percent-decode, resolve `.` and `..`,
  merge `//`. Matching first would let `/uploads/../../etc/passwd` inherit `/uploads`'
  rules. `resolvePath()` re-checks containment anyway.
- **`..` above `/` is 400**, as in nginx. So are bad `%` escapes and escaped control
  bytes (`%00`-`%1F`, `%7F`). The trailing `/` is kept: it tells a folder from a file.
  The query stays encoded, for CGI.
- **A location without `allow_methods` accepts GET only.** Forgetting the line makes a
  location read-only, never writable. nginx allows every method there, but has no
  DELETE handler; this server has one.
- **HEAD gets 405** everywhere, since `allow_methods` cannot list it; the 42 tester
  expects 405 for `/`. The answer machinery handles HEAD (headers, no body) should it
  ever be allowed.
- **A location without `root` is not refused.** `route.file` stays empty and the method
  handler decides: GET, DELETE and CGI answer 404, POST uses `upload_store`.
- **CGI comes after these checks**: a script in a location that refuses the method gets
  405 and never runs.

---

## Responses

`HttpResponse::buffer()` writes, in this order:

```
  HTTP/1.1 <code> <reason>
  Server: webserv
  Date: <RFC 9110 date, GMT>
  Content-Type: ...          only with a body, and only if a type is set
  Content-Length: ...        always with a body; 204 and 304 have neither
  Connection: keep-alive | close
  <extra headers>            Location, Allow, headers from a CGI script
```

- `addHeader()` ignores `Server`, `Date`, `Content-Length`, `Connection` and
  `Transfer-Encoding`, which only `buffer()` can get right, and treats `Content-Type`
  as the body's type. A header copied from a CGI script can never appear twice.
- A name or value with CR or LF is dropped (response splitting).
- HEAD: the same headers, `Content-Length` included, without the body.
- Reason phrases are RFC 9110's (`413 Content Too Large`); an unlisted code says
  `Unknown`.

**Keep-alive.** `closeAfter()` reads the `Connection` header as a token list: HTTP/1.1
stays open unless it says `close`, HTTP/1.0 closes unless it says `keep-alive`. After a
parse error, or a 408, the stream position is unknown: always close.

**Error pages.** `errorResponse(code, server)` serves the server's `error_page` for
that code, read from disk. Missing, unreadable or not set: a built-in page in nginx's
layout. A broken `error_page` never changes the status the client gets. Redirects use
the same function, so a 301 carries a small page too. `server` may be `NULL` (a request
too broken to have a `Host`): the built-in page then.

---

## GET

`serveStatic()` (`StaticFile.hpp`), from `route.file`. Checked by
`tests/unit/static_file.cpp`, the listing by `tests/unit/autoindex.cpp`; the status
codes are nginx's.

| request | answer |
|---|---|
| a regular file | 200, `Content-Type` from the extension (`mimeType()`); unknown: `application/octet-stream` |
| a folder, URL without `/` at the end | 301, `Location:` the same URL with `/` (encoded, query kept) |
| a folder, URL with `/` | its `index` file, 200 |
| no index file | the listing (`Autoindex.hpp`) if `autoindex on`, otherwise 404 |
| index there but not readable | 403 |
| a file with `/` at the end (`/style.css/`) | 404 |
| missing / not readable / location without `root` | 404 / 403 / 404 |
| the file cannot be opened (e.g. out of fds) | 500 |

- **A folder without an index file is 404**, not nginx's 403: the 42 tester requires
  it (`GET /directory/Yeah`). An index that exists but cannot be read stays 403.
- **The 301 matters for relative links**: on `/gallery` a link to `one.txt` resolves to
  `/one.txt`, on `/gallery/` to `/gallery/one.txt`.
- **Regular files only.** `checkFile()` refuses anything else with 403: opening a FIFO
  would block the server. The whole file is read into memory (`readFile()`), which
  suits the sizes this server serves.

---

## POST: uploads

Every POST that is not CGI goes to `storeUpload()` (`Upload.hpp`). The location needs
`upload_store` (403 without it), and that directory must be writable (500 otherwise;
`webserv -t` already warns at load).

| body | stored as |
|---|---|
| `multipart/form-data` | one file per part with a `filename`; plain fields are ignored; no file at all: 400 |
| anything else | one file named by the URL: `POST /uploads/a.txt` -> `a.txt`, `POST /uploads` -> `upload-<unix time>` |

- **Names stay in the store.** A multipart `filename` keeps only its last segment
  (`../../a.txt`, `C:\x\a.txt` -> `a.txt`). A hidden name (leading `.`, so `..` too), a
  control byte or more than 255 bytes: 400. A folder in the URL (`/uploads/sub/a.txt`):
  403, the store is flat.
- **Nothing is overwritten.** Files are opened with `O_CREAT | O_EXCL`; a taken name
  becomes `a-1.txt`, `a-2.txt`, ... (409 after 1000).
- **All or nothing.** The whole body is checked before the first write (bad multipart,
  missing or over-long boundary: 400). If a write fails, the files already written by
  that request are removed: 500.
- **201 Created**, a `text/plain` list of what was stored, and `Location` for the first
  file when a GET can reach it: when the location's `root` is the upload store, as in
  `config/default.conf`.
- `client_max_body_size` is enforced before, by the parser. The body arrives
  de-chunked.

---

## DELETE

`deleteFile()` (`Delete.hpp`), from `route.file`. Checked by `tests/unit/delete.cpp`
and `tests/py/test_upload.py`.

| request | answer |
|---|---|
| a regular file | removed, 204, no body |
| missing, or a path through a file (`/a.txt/x`) | 404 |
| a folder, with or without `/` at the end | 403, nothing removed |
| a file with `/` at the end (`/a.txt/`) | 404, as for GET |
| the folder holding the file is not writable | 403 |
| location without `root` | 404 |
| the removal fails anyway | 500 |

- **The folder decides, not the file.** Removing a name changes the folder that holds
  it, so the check is `access(folder, W_OK | X_OK)`; an unreadable file in a writable
  folder is removed, as `rm` and nginx do.
- **Any file under the location's `root`**, not only uploads: `allow_methods` is the
  authorisation, and `resolvePath()` keeps the file inside the root.
- **Folders are never removed.** nginx's dav module would delete one sent with a `/`;
  this server answers 403, so a folder can never be emptied by mistake.
- **`std::remove()`**, from `<cstdio>`: `unlink` is not in the subject's list.
  `std::remove` is C++98, like `std::time` for timeouts.

---

## CGI

The handler only *describes* the script; the loop runs it (ARCHITECTURE.md section 4,
*CGI: the pending answer*). Three pure functions in `Cgi.hpp`:

```cpp
bool   findCgiTarget(const LocationConfig &, const std::string &path,   // normalised, no query
                     const std::string &query, CgiTarget &);            // false: not CGI
CgiJob makeCgiJob(const CgiTarget &, const HttpRequest &, const Client &);
bool   parseCgiOutput(const std::string &output, HttpResponse &);       // false: 502
```

**Which script.** The first path segment whose extension has a `cgi_ext` in the
location; the rest of the path is `PATH_INFO` (`/cgi-bin/x.py/a/b` -> `/cgi-bin/x.py` +
`/a/b`). `CgiTarget` holds the interpreter, the script's path on disk (`resolvePath()`,
empty when it escapes `root`), `SCRIPT_NAME`, `PATH_INFO` and the query, still encoded.

**Before it runs** (`startCgi()` in `RequestHandler.cpp`): a location without `root`
404, a script path outside the root 403, a directory or unreadable file 403
(`checkFile()`). The script needs no execute bit: the interpreter runs it.

**A missing script still runs**, as nginx hands any matching URL to FastCGI without
looking at the disk. The 42 tester requires it: `POST /directory/youpla.bla` must reach
`cgi_tester`, which answers without reading the file. Where the interpreter needs the
file, it writes no valid answer (`python3 missing.py` prints nothing), and
`finishCgi()` answers 404 instead of 502 because the file is not there.

**The job.** `argv = { interpreter, script }`, `dir` = the script's directory. The child
runs in `dir`, so a relative script is passed by its file name (`hello.py`), also as
`SCRIPT_FILENAME`; an absolute one is kept. There is no `getcwd` in the subject's list
to make it absolute.

**The environment** (RFC 3875): `GATEWAY_INTERFACE`, `SERVER_SOFTWARE`,
`SERVER_PROTOCOL`, `SERVER_NAME` (the `Host` without its port, else the address
reached), `SERVER_PORT`, `REQUEST_METHOD`, `REQUEST_URI`, `SCRIPT_NAME`,
`SCRIPT_FILENAME`, `PATH_INFO`, `QUERY_STRING` (set even when empty), `REMOTE_ADDR`,
`REMOTE_PORT`, `REDIRECT_STATUS=200`, `CONTENT_LENGTH` (the de-chunked size) when there
is a body, `CONTENT_TYPE`, and every other header as `HTTP_*` - except
`Transfer-Encoding` (the body is no longer chunked) and `Proxy` (`HTTP_PROXY` would set
the script's proxy: "httpoxy").

**One deviation from RFC 3875:** with nothing after the script, `PATH_INFO` should be
empty; we set it to the script's URL path (`/cgi-bin/x.py`). The 42 `cgi_tester` (Go's
CGI library) rebuilds the URL from `REQUEST_URI` and answers `500 PATH_INFO not found`
unless `PATH_INFO` equals its decoded path. With an extra path (`/x.py/a/b`) `PATH_INFO`
stays RFC-correct (`/a/b`).

**The output.** Headers end at the first empty line, `\n` or `\r\n`. At least one of
`Status`, `Content-Type`, `Location` is required. `Status` sets the code, with our reason
phrase; `Location` without `Status` gives 302; a `Content-Length` cuts the body, and one
longer than the output is a 502; without it the body runs to EOF. Other headers pass
through, except those `HttpResponse` writes itself.

**`finishCgi()`**

| outcome | answer |
|---|---|
| `CgiExited` | the parsed answer; invalid output 502, or 404 when the script file does not exist |
| `CgiCrashed` | 502, even with output |
| `CgiTimedOut` | 504 |
| `CgiNotStarted` | 500 |

Errors use the server's `error_page`; keep-alive and HEAD follow the request.

**Several interpreters (bonus).** A location may list several `cgi_ext` lines; the
script's extension picks the interpreter. `config/default.conf` maps `.py` to `python3`
and `.php` to `php-cgi`. PHP needs no special case in the server, but `php-cgi` is
strict about its environment:

- `REDIRECT_STATUS` must be set, or it refuses to run (`cgi.force_redirect`).
- It opens the script from `SCRIPT_FILENAME`, not from `argv`. The relative name works
  because the child is already in the script's directory.
- It parses the query and a form body itself (`$_GET`, `$_POST`) from `QUERY_STRING`,
  `CONTENT_TYPE` and `CONTENT_LENGTH`; a chunked upload reaches it de-chunked.
- `http_response_code()` and `header("Location: ...")` become `Status` and `Location`
  lines; a fatal error becomes `Status: 500`. Its error messages go to stderr, which
  the script shares with the server, so they end up in the server's log.

Where `php-cgi` is not installed, `webserv -t` warns about the interpreter and a `.php`
request gets 502: the child cannot `execve` and writes nothing. The demo scripts
`www/cgi-bin/hello.py` and `hello.php` show a form that posts to itself.

---

## Sessions (bonus)

`make bonus` builds `webserv_bonus`: the same server, with `SessionHandler`
(`include/bonus/`) in place of `RequestHandler`. A typedef at the top of `main.cpp`
picks the class (`ServerHandler`, by `-DBONUS`); `main` builds it and hands it to
the loop (`EventLoop(config, handler)`), which only sees a `const RequestHandler &`
and calls its virtual methods. A, B and the mandatory C do not change.

The browser holds only an id, in the `sid` cookie. The values stay in the server's
memory (`SessionStore`) and are gone when it stops. CGI scripts are the only users, as
with PHP's `$_SESSION`: files, uploads and error pages never get a cookie.

```
 browser                      webserv_bonus                         script
 GET /cgi-bin/session.py ---> handle(): no sid cookie
                              env SESSION_ID=                  ---> visits = 0 + 1
                              finishCgi()  <--- X-Session-Set: visits=1
                              new session 4f1c..., line removed
 <--- 200, Set-Cookie: sid=4f1c...; Path=/; HttpOnly; SameSite=Lax

 GET, Cookie: sid=4f1c... --> handle(): session found
                              env SESSION_ID=4f1c...
                                  SESSION_VISITS=1             ---> visits = 1 + 1 ...
```

| the script writes | the server |
|---|---|
| `X-Session-Set: user=ana` | stores `user`; later runs get `SESSION_USER=ana` |
| `X-Session-Set: user=` | removes `user` |
| `X-Session-Destroy: 1` | forgets the session, answers `Set-Cookie: sid=; ...; Max-Age=0` |

- **In** (`handle()`): when the result is `CgiPending`, `SESSION_ID` and one
  `SESSION_<KEY>` per value join the job's `env`. `SESSION_ID` is there even without a
  session (empty), so a script can tell it runs under `webserv_bonus`.
- **Out** (`finishCgi()`): the two header lines are taken out of the script's output
  before `parseCgiOutput()` reads it, so they never reach the browser. They apply only
  to a valid answer from a script that exited: a 502 or 504 changes nothing. A new
  session puts its `Set-Cookie` line in front of the script's headers, so it goes out
  like any header a script writes.
- **A session starts with the first value stored**, not with the first request. curl,
  the 42 tester and siege send no cookies, so a session per request would fill the
  store with sessions nobody comes back to.
- **Ids**: 16 bytes from `/dev/urandom` as 32 hex digits, read with `std::ifstream`
  like the config file (neither socket nor pipe, so no `poll()`). A guessable id gives
  someone else's session away, so without random bytes no session is created. An id the
  server does not know is ignored, never adopted.
- **Limits** (`webserv_bonus.hpp`), so memory stays bounded: 30 min idle
  (`SESSION_TIMEOUT_SEC`), then forgotten; 1024 sessions, when full the least recently
  used goes; 16 keys per session, of letters, digits and `_` (case folded, at most 32);
  values up to 256 bytes. Anything else is ignored.
- **The cookie has no `Max-Age`**: it lasts until the browser closes, as PHP's
  `PHPSESSID`, and the server's timeout ends the session. `HttpOnly` hides it from page
  scripts, `SameSite=Lax` keeps other sites' forms from sending it.
- **No locking**: two scripts of one session running at once both read the old values,
  and the last to answer wins.
- `RequestHandler` keeps no state between requests; `SessionHandler` keeps one, the
  store. Its methods stay `const` for the loop, so the store is `mutable`.

**Demo:** `www/cgi-bin/session.py`, a visit counter with log in / log out; with the
mandatory `webserv` it says sessions need `webserv_bonus`. **Tests:**
`tests/unit/session.cpp` (store, cookie parsing, the handler on
`tests/configs/valid/cgi.conf`) and `tests/py/test_session.py` (the bonus binary on
`tests/configs/valid/session.conf`).

---

## Testing

| file | checks |
|---|---|
| `tests/unit/http_request.cpp` | the parser: every split of a request, each refusal and its code, chunked, pipelining, `reset()` |
| `tests/unit/http_response.cpp` | `buffer()`, filtered headers, HEAD, 204, `readFile()`, error pages custom and built-in |
| `tests/unit/uri.cpp` | `normalizeTarget()`: split, decode, dots, trailing slash |
| `tests/unit/handler.cpp` | the contract: `bodyLimit()`, 413, keep-alive, parser errors, `finishCgi()` (`handler.conf`) |
| `tests/unit/routing.cpp` | the routing steps and rules above (`route.conf`) |
| `tests/unit/static_file.cpp`, `upload.cpp`, `delete.cpp` | GET, POST, DELETE on a temporary tree |
| `tests/unit/autoindex.cpp` | the listing: nginx's layout, folders first, sorted, hidden files left out, names encoded and escaped |
| `tests/unit/cgi.cpp` | the three CGI functions and the job `handle()` returns (`cgi.conf`) |
| `tests/unit/session.cpp` | the session store, cookie parsing, `SessionHandler` on `cgi.conf` |

The same behaviour through the real binary: `tests/py/test_http.py`, `test_upload.py`,
`test_cgi.py`, `test_session.py` (`webserv_bonus`), see [TESTING.md](TESTING.md).
