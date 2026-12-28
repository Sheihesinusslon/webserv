#ifndef WEBSERV_BONUS_HPP
# define WEBSERV_BONUS_HPP

# include "webserv.hpp"

# define SESSION_COOKIE "sid"
# define SESSION_TIMEOUT_SEC 1800
# define MAX_SESSIONS 1024
# define MAX_SESSION_KEYS 16		/* values per session */
# define MAX_SESSION_KEY 32			/* key length: letters, digits, '_' */
# define MAX_SESSION_VALUE 256

#endif
