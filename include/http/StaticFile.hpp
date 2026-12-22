#ifndef STATICFILE_HPP
# define STATICFILE_HPP

# include <string>

# include "http/HttpResponse.hpp"
# include "http/Route.hpp"

/*
** GET on files (issue #11). ARCHITECTURE.md section 6, "GET".
**
**   "/style.css"      a file                 -> 200, Content-Type text/css
**   "/gallery"        a directory, no slash  -> 301, Location: /gallery/
**   "/"               a directory            -> its index file, 200
**   "/gallery/"       no index file          -> listing if autoindex (#12), else 403
**   "/style.css/"     a file used as folder  -> 404
**   missing / unreadable / no root           -> 404 / 403 / 404
*/

// The type of a file from its extension: "logo.SVG" -> "image/svg+xml".
// Unknown or none -> "application/octet-stream": the browser downloads it.
std::string		mimeType(const std::string &path);

// route comes from RequestHandler::findRoute(), already checked.
HttpResponse	serveStatic(const Route &route);

#endif
