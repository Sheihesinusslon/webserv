*This project has been created as part of the 42 curriculum by upetrova, ngusev.*

# webserv

## Description

TODO

`webserv` is an HTTP server written from scratch in C++ 98. It parses an
NGINX-inspired configuration file, listens on one or more `interface:port`
pairs, and serves static content, file uploads and CGI scripts to standard web
browsers. All client I/O is non-blocking and driven by a single `poll()` (or
equivalent) call.

## Features

TODO

## Instructions

### Build

```sh
make          # builds ./webserv
make bonus    # builds ./webserv_bonus
make clean    # removes object files
make fclean   # removes object files and binaries
make re       # fclean + all
make test     # builds and runs tests/run_tests.py (Python 3, standard library only)
```

The project is compiled with `c++ -Wall -Wextra -Werror -std=c++98`

### Run

```sh
./webserv [configuration file]        # start the server
./webserv -t [configuration file]     # test the configuration and exit
./webserv -T [configuration file]     # test the configuration, dump it, and exit
```

If no configuration file is given, `config/default.conf` is used.

```
$ ./webserv -t config/default.conf
webserv: configuration file config/default.conf test is successful

$ ./webserv -t broken.conf
webserv: broken.conf: line 3: unknown directive 'autoindeks' in server block
```

Stop a running server with `Ctrl-C` (`SIGINT`) or `SIGTERM`; it closes every socket and
exits `0`.

## Configuration

TODO

## Project structure

```
.
├── Makefile
├── config/           configuration files
├── include/          mandatory headers
│   └── bonus/        bonus-only headers
├── src/              mandatory sources
│   └── bonus/        bonus-only sources
├── tests/            test suite (run_tests.py), unit tests and the provided testers
└── docs/             subject and reference material
```

## Technical choices

TODO

## Resources

- [Common Gateway Interface (CGI)](https://en.wikipedia.org/wiki/Common_Gateway_Interface) — the CGI link given in the subject
- [RFC 2616 — HTTP/1.1](https://datatracker.ietf.org/doc/html/rfc2616)
- [RFC 3986 — URI Generic Syntax](https://datatracker.ietf.org/doc/html/rfc3986#section-3.2.2) — the `host` grammar used to validate `listen` values and to strip the port from a `Host` header
- [RFC 6874 — IPv6 zone identifiers in literals](https://datatracker.ietf.org/doc/html/rfc6874)
- [MDN — HTTP overview](https://developer.mozilla.org/en-US/docs/Web/HTTP)
- [Beej's Guide to Network Programming](https://beej.us/guide/bgnet/)
- [NGINX — ngx_http_core_module (server / location directives)](https://nginx.org/en/docs/http/ngx_http_core_module.html)

### AI usage

TODO — describe which tasks and which parts of the project AI was used for.
