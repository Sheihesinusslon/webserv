#ifndef WEBSERV_HPP
# define WEBSERV_HPP

# include <iostream>
# include <map>
# include <sstream>
# include <string>
# include <vector>

# define WEBSERV_NAME "webserv"
# define DEFAULT_CONFIG "config/default.conf"

# define DEFAULT_HOST "0.0.0.0"
# define DEFAULT_PORT 80
# define DEFAULT_INDEX "index.html"
# define DEFAULT_CLIENT_MAX_BODY_SIZE 1048576

# define MIN_PORT 1
# define MAX_PORT 65535

# define MIN_STATUS_CODE 300
# define MAX_STATUS_CODE 599

# define METHOD_GET "GET"
# define METHOD_POST "POST"
# define METHOD_DELETE "DELETE"

# define MAX_SERVER_NAMES 64
# define MAX_ALLOW_METHODS 8

# define POLL_INTERVAL_MS 1000
# define CLIENT_TIMEOUT_SEC 60
# define REQUEST_TIMEOUT_SEC 30	/* headers not in by then, or body silent that long -> 408 */
# define RECV_CHUNK_SIZE 8192
# define CGI_TIMEOUT_SEC 30	/* script silent that long (no byte in or out) -> killed, 504 */
# define CGI_CHUNK_SIZE 65536	/* bytes per read from a script's stdout (a pipe holds 64 KB) */
# define LINGER_TIMEOUT_SEC 5	/* lingering close: quiet this long -> close */
# define LINGER_TIME_SEC 30		/* lingering close: at most this long */

# define MAX_REQUEST_LINE 8192	/* longer request line -> 414 */
# define MAX_HEADER_SIZE 8192	/* all header lines together -> 431 */
# define MAX_CHUNK_LINE 1024	/* chunk-size line (hex + extensions) -> 400 */

/* bytes read but not yet parsed, per client -> close. The parser holds the rest,
   and back-pressure keeps this under one RECV_CHUNK_SIZE: the cap is a backstop. */
# define MAX_INPUT_BUFFER (MAX_REQUEST_LINE + MAX_HEADER_SIZE + RECV_CHUNK_SIZE)

#endif
