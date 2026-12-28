# Config module — parsing, checking, matching

Turns the config file into a read-only model, then answers three questions for every
request: which server, which location, which file. No socket, no HTTP.

---

## The grammar

`config/default.conf` is the reference; every directive appears there. Shortened:

```
server {
    listen        127.0.0.1:8080;      host:port, a bare port, or a bare host (port 80)
    server_name   webserv.test;
    root          www/site;
    index         index.html;
    autoindex     off;
    client_max_body_size 1048576;      bytes
    error_page    404 www/errors/404.html;

    location /uploads {
        allow_methods  GET POST DELETE;
        root           www/uploads;
        upload_store   www/uploads;
        autoindex      on;
    }
    location /cgi-bin { cgi_ext .py /usr/bin/python3; cgi_ext .php /usr/bin/php-cgi; }
    location /old-site { return 301 /; }
}
```

A location may also set `root`, `index`, `autoindex` and `client_max_body_size`; what it
does not set, it **inherits** from its server (each field remembers whether it was set).

Decisions:

- **Body sizes are plain bytes**: no `1m` / `10M` suffixes.
- **`upload_store` present means uploads are allowed**: there is no separate switch.
- **`error_page` takes one code per line.**
- **`return` only redirects**: 301, 302, 303, 307 or 308, then the `Location`. nginx
  also allows `return 200 text`; the subject asks only for redirection.
- **A `cgi_ext` interpreter is an absolute path.** The script runs in its own folder,
  so a relative interpreter would be looked up from there, and there is no `getcwd`.

A config that breaks a rule is refused with its file and line:
`webserv: broken.conf: line 3: unknown directive 'autoindeks' in server block`, exit 1.

---

## Loading

```
  config/default.conf
        |  ConfigTokenizer   read the file, split into words and { } ;
        v
   vector<Token>
        |  ConfigParser      server { } and location { } blocks
        v
   vector<ServerConfig>
        |  Config            normalizeNames, resolveListens, validate, inherit,
        v                    collectListeners, checkPaths
   Config: read-only until the process ends
```

Every step sets `error()` on failure instead of throwing; `main` prints it and exits 1.
Only `checkPaths()` never fails: it adds warnings (*Paths on disk*). The tokenizer and
parser are temporaries of `load()`; only `Config` remains.

What `default.conf` becomes:

```
  Config
  +-- server[0]  listens 127.0.0.1:8080, 0.0.0.0:8081
  |              locations /  /assets  /kapouet  /uploads  /cgi-bin  /old-site
  +-- server[1]  listens 0.0.0.0:8082
  |              locations /  /api
  +-- listeners  127.0.0.1:8080  0.0.0.0:8081  0.0.0.0:8082     the sockets B opens
```

| class | holds | answers |
|---|---|---|
| `Config` | every server, the unique listeners | `matchServer(listener, host)` |
| `ServerConfig` | one `server { }` | `matchLocation(path)`, `errorPage(code)` |
| `LocationConfig` | one `location { }` | `isMethodAllowed()`, `cgiInterpreter()`, `resolvePath(uri)` |
| `Listener` | one `host:port` | `key()`: `"0.0.0.0:8081"` |

The match functions return pointers into `Config`, `NULL` for no match.

---

## `listen`

A value without a colon is a port when it is all digits, otherwise a host. The host must
be a name or address as RFC 3986 section 3.2.2 defines it, IPv6 in brackets (`[::1]`,
`[fe80::1%eth0]`). At load it is resolved to its numeric address (`localhost` ->
`127.0.0.1`); a host that does not resolve is a config error.

**Wildcard and specific address on one port.** Linux refuses to bind `0.0.0.0:8090`
and `127.0.0.1:8090` together, so only the wildcard gets a socket. The specific
`listen` still decides which server answers (step 1 below).

---

## Which server: `matchServer(local, host)`

```
  1. the servers that listen on the address the client reached
     none -> the servers on the wildcard of that port
  2. among them, the one whose server_name equals Host
  3. no name matches -> the one without a server_name: the default
  4. none without a name -> the first declared
```

**Comparing names.** The `Host` header loses its port before the comparison
(`webserv.test:8080` → `webserv.test`; in `[::1]:8080` only what follows `]` is a port).
Both sides are lowercased, so `Host: WebServ.Test` finds `server_name webserv.test`.
Host names ignore case; URL paths do not.

**Refused at load.** Two servers on the same address:port that step 2 or 3 could not
tell apart are a config error: the same `server_name` twice, or two servers without a
name. A named server and a nameless one may share an address:port. That is virtual
hosting: one socket, several sites, chosen by `Host` (`tests/configs/valid/http.conf`,
port 8950).

**Difference from nginx: the default server.** When no name matches, nginx answers
with the first server declared on that address:port, unless one is marked
`listen ... default_server`. We have no `default_server`: the server without a
`server_name` is the default, wherever it stands in the file. Example:

```
server { listen 8080; server_name a.test; }
server { listen 8080; }                     # no name
```

With `Host: other.test`, nginx answers with `a.test` (declared first); webserv answers
with the second server (nameless). Step 4 matches nginx only when every server has a
name.

---

## Which location: `matchLocation(path)`

The **longest matching prefix** wins; order in the file does not matter.

- **The prefix must end on a boundary**: at a `/` or at the end of the path. nginx
  uses a pure string prefix and would match `/assetsfoo` with `location /assets`.
- **A trailing `/` is dropped at load**: `location /trailing/` is `/trailing`.
- The path is cleaned before (HTTP_MODULE.md, *Routing rules*), so
  `/uploads/../../etc` cannot borrow `/uploads`' rules.

| locations `/`  `/a`  `/a/b`  `/assets` | matches |
|---|---|
| `/assets/x.png` | `/assets`: longer than `/` |
| `/assetsfoo` | `/`: `/assets` does not end on a boundary |
| `/a/b/c` | `/a/b`: longest |
| `/a/bc` | `/a`: `/a/b` does not end on a boundary |

Without a `location /`, a path that fits nothing gets `NULL`, answered 404.

---

## Which file: `resolvePath(uri)`

The location prefix is **stripped** and replaced by `root`, as in the subject's example
(nginx's `alias`, not its `root`):

```
  /kapouet/pouic/toto/pouet   location /kapouet, root /tmp/www   ->  /tmp/www/pouic/toto/pouet
  /kapouet/a/../b                                                ->  /tmp/www/b
  /kapouet/../../etc                                             ->  ""   escapes: 403
```

The result is checked to stay inside `root`. No disk access: whether the file exists
is the method handler's business.

So the prefix always disappears: `location /assets` with the server's `root www/site`
maps `/assets/logo.svg` to `www/site/logo.svg`, not `www/site/assets/logo.svg`.

---

## Paths on disk

At the end of `load()`, `checkPaths()` checks the paths the config names. A problem is
a **warning** on stderr, for a normal start as well as for `-t` and `-T`:

| directive | must be |
|---|---|
| `root` | a readable directory |
| `upload_store` | a writable directory |
| `error_page` | a readable regular file |
| `cgi_ext` interpreter | an executable regular file |

```
webserv: warning: config/default.conf: server webserv.test, location /kapouet: root '/tmp/www' not found
```

A warning, not an error, as in nginx: a file can disappear after startup anyway, so the
handlers cope at request time (missing root: 404; missing `error_page`: the built-in
page; missing interpreter: only that CGI request fails). And the server still starts
where `php-cgi` is not installed.

---

## Testing

| file | checks |
|---|---|
| `tests/unit/config.cpp` | the tokenizer, the `listen` forms, inheritance from server to location, directives stored, the nameless default, path warnings |
| `tests/unit/matching.cpp` | `matchServer` (virtual hosting, `Host` forms, the default); which listeners get a socket when a wildcard and a specific address overlap; `matchLocation` (longest prefix, the `/` boundary) |
| `tests/unit/paths.cpp` | `resolvePath`: URL to file path, slashes and dots, nothing escapes the root |
| `tests/unit/listener.cpp` | address spellings (IPv4, IPv6, `localhost`), wildcards, the address a socket reports |

The same through the real binary: `tests/py/test_config.py` runs `-t` / `-T` on every
config in `tests/configs/` (valid, invalid, warn), see [TESTING.md](TESTING.md).
