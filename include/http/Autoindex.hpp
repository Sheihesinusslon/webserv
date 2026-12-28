#ifndef AUTOINDEX_HPP
# define AUTOINDEX_HPP

# include "http/HttpResponse.hpp"
# include "http/Route.hpp"

/*
** The page for a folder that has no index file, when its location says
** "autoindex on" (issue #12). Same layout as nginx:
**
**   Index of /gallery/
**   ../
**   sub/                         27-Dec-2026 14:08                   -
**   one.txt                      27-Dec-2026 14:08                   4
**
** route.file is the folder on disk, route.path its URL (ends with "/").
** 200 text/html, or the error that fits: 403 unreadable, 404 gone, 500.
*/
HttpResponse	directoryListing(const Route &route);

#endif
