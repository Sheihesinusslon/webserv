# Config module — tokenizing, parsing, matching

---

## Flow

```
  config/default.conf
          |
          v
  +-------------------+
  | ConfigTokenizer   |  readFile() -> scan()
  +-------------------+
          |
          v
   vector<Token>
          |
          v
  +-------------------+
  | ConfigParser      |  parseServer() -> parseLocation()
  +-------------------+
          |
          v
   vector<ServerConfig>
          |
          v
  +-------------------+
  | Config            |  normalizeNames() -> resolveListens()
  |                   |  -> validate() -> inherit() -> collectListeners()
  |                   |  -> checkPaths()
  +-------------------+
          |
          v
   Config, read-only for the rest of the process
```

Any step can fail: it sets `error()` and `main` exits 1. Nothing throws.
The exception is `checkPaths()`: it never fails, it only adds to `warnings()`
(see *Paths on disk* below).

The tokenizer and parser are **stack temporaries** — they die when `load()` returns.
Only `Config` survives.

---

## Relationships

```
  Config
  |
  +-- _servers : vector<ServerConfig>            1..n
  |        |
  |        +-- listens    : vector<Listener>     1..n
  |        +-- locations  : vector<LocationConfig>  0..n
  |
  +-- _listeners : vector<Listener>              sockets to open: unique, wildcard-collapsed
```

`default.conf` produces:

```
  Config
  |
  +-- server[0]  listens: 127.0.0.1:8080, 0.0.0.0:8081
  |              locations: /  /assets  /kapouet  /uploads  /cgi-bin  /old-site
  |
  +-- server[1]  listens: 0.0.0.0:8082
  |              locations: /  /api
  |
  +-- _listeners: 127.0.0.1:8080  0.0.0.0:8081  0.0.0.0:8082
```

| class | holds | answers |
|---|---|---|
| `Config` | all servers + unique listeners | `matchServer(listener, host)` |
| `ServerConfig` | one `server { }` block | `matchLocation(path)`, `errorPage(code)` |
| `LocationConfig` | one `location { }` block | `isMethodAllowed()`, `cgiInterpreter()`, `resolvePath(uri)` |
| `Listener` | one `host:port` | `key()` -> `"0.0.0.0:8081"` |

`matchServer()` and `matchLocation()` return pointers **into** `Config`; `NULL` = no match.
Valid as long as `Config` is alive.

---

## `listen` values

Three forms, as in nginx: `host:port`, bare `port` (host defaults to `0.0.0.0`), and
bare `host` (port defaults to `80`). A colon-less value is a port when it is all
digits, otherwise a host.

The host is validated against the `host` rule of RFC 3986 section 3.2.2 — a `reg-name`
or IPv4 literal (letters, digits and the unreserved marks `.` `-` `_` `~`), or a
bracketed `IP-literal`: `[::1]`, the IPv4-mapped `[::ffff:192.0.2.1]`, or a zone id
`[fe80::1%eth0]` (RFC 6874). Sub-delims that RFC 3986 permits in a `reg-name` (`$`,
`!`, …) are rejected: a `listen` host must be resolvable, not merely URI-legal.

At load, `resolveListens()` replaces each host with its numeric address: `localhost` ->
`127.0.0.1`, `[0::1]` -> `[::1]`. A host that does not resolve (`listen my_host.local:8500;`
with no DNS or `/etc/hosts` entry) is a config error, `host not found in listen ...`,
for a normal start as well as for `-t`.

### Wildcard and specific address on one port

```
  listen 8090;             -> 0.0.0.0:8090    socket
  listen 127.0.0.1:8090;   -> 127.0.0.1:8090  no socket: covered by the wildcard
```

Linux refuses to bind both, so `collectListeners()` opens only the wildcard of each port
and family (`0.0.0.0` and `[::]` are separate). The specific `listen` still decides
routing, see `matchServer` step 1.

---

## Matching rules

### Which server — `matchServer(listener, hostHeader)`

```
  1. keep only servers that listen on the connection's local host:port
     if none -> keep the servers on the wildcard of that port instead
  2. of those, the first whose server_name equals the Host header
  3. no name match -> the one WITHOUT a server_name on that listener (the default)
  4. no nameless one either -> the FIRST declared for that listener
  5. nothing listens there -> NULL
```

Because step 2 relies on the name, `load()` rejects two server blocks that share a
listener and cannot be told apart: same `server_name`, or neither having one. A named
block and a nameless default may share a listener - that is ordinary virtual hosting.

The `Host` header is normalised first: `"Second.Test:8081"` -> strip `:port` ->
lowercase -> `"second.test"`. `server_name` values are lowercased at load time, so the
comparison is a plain `==`. Host names are case-insensitive (RFC 9110); paths are not.

Stripping the port is bracket-aware: an IPv6 literal carries its own colons, so only a
colon *after* the closing `]` separates the port (`[::1]:8081` -> `[::1]`, `[::1]` kept
whole). This is the `IP-literal` host form of RFC 3986 section 3.2.2.

Step 1 plus step 2 is **virtual hosting** — several sites on one socket, told apart
only by `Host`. With two blocks on `listen 8081`, one named `webserv.test`, the other
`second.test`:

```
  0.0.0.0:8081  +--> Host: webserv.test  -> server[0]
                +--> Host: second.test   -> server[1]
                +--> Host: anything else -> the nameless block if there is one,
                                            otherwise server[0] (first declared)
```

`tests/configs/valid/http.conf` does this on port 8950 (`test_http.py`). In
`config/default.conf` the two servers listen on different ports.

### Which location — `matchLocation(path)`

```
  longest matching prefix wins; order in the file is irrelevant
```

Two refinements:

- **The prefix must end on a boundary.** `/assetsfoo` does *not* match `location /assets`
  — the match has to end at a `/` or at end-of-string. (nginx uses a pure string prefix
  and would match it; we deliberately don't.)
- **Trailing slashes are stripped at load.** `location /trailing/` is stored as
  `/trailing`, so both spellings behave the same.

Worked example. A server declaring four locations:

```
  location /          location /a          location /a/b          location /assets
```

| request path | matches | why |
|---|---|---|
| `/` | `/` | only `/` is a prefix |
| `/index.html` | `/` | no other location is a prefix |
| `/assets/x.png` | `/assets` | both `/` and `/assets` fit; `/assets` is longer |
| `/assetsfoo` | `/` | `/assets` is rejected by the boundary rule |
| `/a/b/c/d` | `/a/b` | `/`, `/a` and `/a/b` all fit; longest wins |
| `/a/x` | `/a` | `/a/b` is not a prefix of `/a/x` |
| `/a/bc` | `/a` | `/a/b` is rejected by the boundary rule |
| `/nope` | `/` | nothing more specific fits, so the catch-all takes it |

If this server had no `location /`, the rows above that fall back to `/` would return
`NULL` instead — meaning no location matched at all.

### URL to file — `LocationConfig::resolvePath(uri)`

The location prefix is **stripped** and replaced by `root` — alias semantics, per the
subject's example.

```
  uri            /kapouet/pouic/toto/pouet
  location.path  /kapouet                    <- strip
  location.root  /tmp/www                    <- prepend
                 -------------------------------------------
  result         /tmp/www/pouic/toto/pouet
```

Steps: strip the prefix, join with `root`, resolve `.` `..` and `//` lexically, then
check the result is still inside `root`. Escapes return `""` -> caller answers **403**.
No disk access: whether the file exists is the method handler's business
(HTTP_MODULE.md).

```
  /kapouet/a/../b        -> /tmp/www/b          stays inside
  /kapouet/../../etc     -> ""                  escapes -> 403
  /kapouet//./x          -> /tmp/www/x          collapsed
  /kapouet               -> /tmp/www            exact match
```

> **Consequence worth knowing:** the prefix always disappears. `location /assets` with
> an inherited `root www/site` maps `/assets/logo.png` to `www/site/logo.png`, *not*
> `www/site/assets/logo.png`. To serve a matching folder, set the root explicitly:
> `location /assets { root www/site/assets; }`.

---

## Paths on disk

At the end of `load()`, `checkPaths()` checks that the paths the config names exist.
A problem is a **warning**: `load()` still succeeds, and `main` prints each entry of
`warnings()` on stderr, for a normal run as well as for `-t` and `-T`.

| directive | must be | checked with |
|---|---|---|
| `root` (server, and a location that sets its own) | a directory, readable | `stat`, `access(R_OK \| X_OK)` |
| `upload_store` | a directory, writable | `stat`, `access(W_OK \| X_OK)` |
| `error_page` | a regular file, readable | `stat`, `access(R_OK)` |
| `cgi_ext` interpreter | a regular file, executable | `stat`, `access(X_OK)` |

```
webserv: warning: config/default.conf: server webserv.test, location /kapouet: root '/tmp/www' not found
webserv: warning: config/default.conf: server webserv.test: error_page 404 'www/errors/404.html' not found
```

A server is named by its first `server_name`, or by its first listener when it has
none (`server 0.0.0.0:8601`). A location that inherits its `root` is not reported
again: the server's warning already covers it. Relative paths are checked against the
directory `webserv` is started from.

**Why a warning and not an error.** nginx does the same: `nginx -t` accepts a missing
`root` or `error_page` and the problem only shows when a request arrives. The handlers
must cope with a missing path at request time anyway, because a file can disappear
after startup: a missing root gives 404, a missing `error_page` falls back to the
built-in page (`ErrorPage.cpp` already does), and a missing interpreter fails only
that CGI request. Rejecting the config would also stop
the server from starting over one optional path, such as `php-cgi` not being installed
on the evaluation machine.

