#ifndef ERRORPAGE_HPP
# define ERRORPAGE_HPP

# include "config/ServerConfig.hpp"
# include "http/HttpResponse.hpp"

/*
** The response for a status that has no content of its own (errors, redirects).
** The body is the server's error_page for that code when it is set and can be
** read, otherwise a generated page. server may be NULL.
** Returns the object, not the bytes, so the caller can still add headers
** (Location, Allow) and choose Connection before calling buffer().
*/
HttpResponse	errorResponse(int code, const ServerConfig *server);

#endif
