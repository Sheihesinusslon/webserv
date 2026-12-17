#ifndef UPLOAD_HPP
# define UPLOAD_HPP

# include "http/HttpRequest.hpp"
# include "http/HttpResponse.hpp"
# include "http/Route.hpp"

/*
** POST: stores the request body as files in the location's upload_store.
** Rules and status codes: docs/ARCHITECTURE.md section 4, "Uploads".
**
**   multipart/form-data   every part with a filename becomes a file
**   any other body        one file, named by the URL: POST /uploads/a.txt
**
** Answers 201 Created, or the error page for 400, 403, 409 or 500.
*/
HttpResponse	storeUpload(const HttpRequest &request, const Route &route);

#endif
