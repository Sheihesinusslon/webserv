#ifndef DELETE_HPP
# define DELETE_HPP

# include "http/HttpResponse.hpp"
# include "http/Route.hpp"

/*
** DELETE on files. ARCHITECTURE.md section 6, "DELETE on files".
**
**   "/uploads/a.txt"     a regular file              -> removed, 204
**   "/uploads/missing"   nothing there               -> 404
**   "/uploads/"          a directory                 -> 403
**   "/uploads/a.txt/"    a file used as a folder     -> 404
**   read-only folder / location without root         -> 403 / 404
*/

// route comes from RequestHandler::findRoute(), already checked: the method
// is allowed and route.file stays inside the root.
HttpResponse	deleteFile(const Route &route);

#endif
