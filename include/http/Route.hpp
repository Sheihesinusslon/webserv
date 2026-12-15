#ifndef ROUTE_HPP
# define ROUTE_HPP

# include <string>

# include "config/LocationConfig.hpp"
# include "config/ServerConfig.hpp"

/*
** Where a request goes, worked out once by RequestHandler and handed to the
** method handlers (GET #11, POST #13, DELETE #14, CGI #17).
**
**   GET /cgi-bin/../cgi-bin/hello%20world.py?name=ana
**     server    the block that answers webserv.test
**     location  the "/cgi-bin" block
**     path      "/cgi-bin/hello world.py"       cleaned (Uri.hpp)
**     query     "name=ana"                      still encoded, for CGI
**     file      "www/cgi-bin/hello world.py"    on disk, inside the root
**
** The pointers point into the Config, which lives as long as the server.
** file is empty when the location has no root: there are no files here, and
** each method handler decides what that means (GET: 404, POST: upload_store).
*/
struct Route
{
	Route() : server(NULL), location(NULL) {}

	const ServerConfig		*server;
	const LocationConfig	*location;
	std::string				path;
	std::string				query;
	std::string				file;
};

#endif
