*This project has been created as part of the 42 curriculum by upetrova, jgirinez, ngusev.*

# webserv

## Description

`webserv` is an HTTP/1.1 server written in C++98. The goal of the project is to understand what a web server really does:
accept many clients at once, read and answer HTTP requests, and run programs (CGI) to
build dynamic pages.

The server reads an nginx-like configuration file, listens on one or more
`address:port` pairs, and serves static files, directory listings, uploads and CGI
scripts to ordinary browsers. All sockets and pipes are non-blocking and driven by a
single `poll()` loop, so one slow client never stalls the others.

### Features

- `GET`, `POST` (file uploads, `multipart/form-data` or a raw body) and `DELETE`
- several servers, ports and host names (virtual hosting by the `Host` header)
- per location: allowed methods, root, index file, directory listing, upload folder,
  body size limit, redirection
- default error pages, or custom ones from the configuration
- keep-alive, pipelining, chunked request bodies
- CGI through Python and PHP, run inside the same `poll()` loop as the clients
- timeouts for slow or silent clients (408) and scripts (504)
- never crashes: not on bad requests, vanished clients or exhausted memory
- **bonus** (`make bonus`): cookies and sessions, several CGI interpreters

## Instructions

### Build

```sh
make          # ./webserv
make bonus    # ./webserv_bonus: the same server with cookies and sessions
make test     # build and run the test suite (needs Python 3, standard library only)
make clean    # remove object files; fclean also removes the binaries; re rebuilds
```

Compiled with `c++ -Wall -Wextra -Werror -std=c++98`. The CGI demos need
`/usr/bin/python3` and `/usr/bin/php-cgi`.

### Run

```sh
./webserv [configuration file]        # start; config/default.conf if none is given
./webserv -t [configuration file]     # check the configuration and exit
./webserv -T [configuration file]     # check it, print what was parsed, and exit
```

```
$ ./webserv -t broken.conf
webserv: broken.conf: line 3: unknown directive 'autoindeks' in server block
```

Stop the server with `Ctrl-C` or `SIGTERM`: it closes every connection and exits `0`.

### Demo

With `./webserv` and the default configuration:

| URL | what it shows |
|---|---|
| http://127.0.0.1:8080/ | the demo site |
| http://127.0.0.1:8080/assets/gallery/ | a directory listing |
| http://127.0.0.1:8080/upload.html | upload a file, then find it in `/uploads/` |
| http://127.0.0.1:8080/cgi-bin/hello.py | a form handled by a Python script (`hello.php`: the same in PHP) |
| http://127.0.0.1:8082/ | the second server |
| http://127.0.0.1:8080/cgi-bin/session.py | a visit counter and a login (`./webserv_bonus` only) |

```sh
curl -i http://127.0.0.1:8080/old-site                  # 301 to /
curl -i -X DELETE http://127.0.0.1:8080/uploads/<name>  # 204, then 404
```

`location /kapouet` serves from `/tmp/www`, as in the subject's example. Run
`sh www/setup_kapouet.sh` once to create it; until then `-t` warns that it is missing.

## Configuration

```nginx
server {
	listen 127.0.0.1:8080;            # address:port, or a port alone
	server_name webserv.test;
	root www/site;
	index index.html;
	client_max_body_size 1048576;     # in bytes
	error_page 404 www/errors/404.html;

	location /uploads {
		allow_methods GET POST DELETE;  # without it: GET only
		upload_store www/uploads;
		autoindex on;
	}
	location /cgi-bin {
		root www/cgi-bin;
		cgi_ext .py /usr/bin/python3;
	}
	location /old-site {
		return 301 /;
	}
}
```

Locations inherit the server's directives. `root` replaces the location prefix, like
nginx's `alias`: with `location /kapouet` and `root /tmp/www`, `/kapouet/pouic` is
`/tmp/www/pouic`. The full grammar and the matching rules are in
[docs/CONFIG_MODULE.md](docs/CONFIG_MODULE.md).

## Technical choices

- **Three modules with fixed contracts**: config (reads the file, answers "which
  server, which location, which file"), net (owns every socket, pipe and process, and
  the `poll()` loop), http (parses requests and builds answers without touching a file
  descriptor). Each can be tested alone.
- **CGI without blocking**: the http module only describes the script to run; the
  event loop starts it and reads its output in the same `poll()` as the clients.
- **Read and write only when `poll()` says so**, one call per event, and never decide
  anything from `errno` after a read or write.
- **Three safety nets** against exceptions: per client, per loop turn, and in `main`.
- **nginx as the reference** for status codes, headers, keep-alive and timeouts; the
  few deliberate differences are listed in
  [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md#where-we-differ-from-nginx).

More in [docs/](docs/): the architecture, one document per module, the tests, and an
overview deck.

## Project structure

```
.
├── Makefile          make, make bonus, make test
├── config/           default.conf: the configuration used by default
├── include/  src/    the server: config/, net/, http/, bonus/ (sessions)
├── www/              the demo site served by default.conf
├── tests/            unit/ (C++), py/ (Python suite), configs/, cgi/, the 42 testers
└── docs/             architecture and module documents, the subject, the slides
```

## Resources

- [RFC 9110](https://www.rfc-editor.org/rfc/rfc9110) and
  [RFC 9112](https://www.rfc-editor.org/rfc/rfc9112): HTTP semantics and HTTP/1.1
  messages (they replace [RFC 2616](https://datatracker.ietf.org/doc/html/rfc2616))
- [RFC 3875](https://www.rfc-editor.org/rfc/rfc3875): CGI 1.1, the environment a script
  receives; the subject's link:
  [Common Gateway Interface](https://en.wikipedia.org/wiki/Common_Gateway_Interface)
- [RFC 6265](https://www.rfc-editor.org/rfc/rfc6265): cookies (bonus)
- [RFC 3986, section 3.2.2](https://datatracker.ietf.org/doc/html/rfc3986#section-3.2.2)
  and [RFC 6874](https://datatracker.ietf.org/doc/html/rfc6874): host and IPv6 address
  syntax, used for `listen` and the `Host` header
- [nginx: ngx_http_core_module](https://nginx.org/en/docs/http/ngx_http_core_module.html):
  the `server` and `location` directives we imitate
- [MDN: HTTP](https://developer.mozilla.org/en-US/docs/Web/HTTP)
- [Beej's Guide to Network Programming](https://beej.us/guide/bgnet/)

### AI usage

Initially, the team created a backlog and split the work not by module but into
  atomic pieces of the app, one ticket each, small enough to build, test and review
  on their own.

Coding assistants were used for:

- guided step-by-step development: each step was explained before it was written,
  then reviewed by the team;
- reviewing code against the subject and nginx's behaviour, and finding edge cases;
- writing tests: C++ unit tests and the Python suite;
- writing the documentation in `docs/`: the architecture and the contracts between
  modules, which kept the development and the communication between developers in
  sync.

The design, the module contracts and every merged change were discussed, read and
tested by the team, through pull request reviews and CI (GitHub Actions).
