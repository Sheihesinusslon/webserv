#ifndef CGI_HPP
# define CGI_HPP

# include <string>

# include "config/LocationConfig.hpp"
# include "http/HttpRequest.hpp"
# include "http/HttpResponse.hpp"
# include "http/RequestHandler.hpp"

/*
** CGI in the HTTP module: which script a request runs, the job the loop executes,
** and the response built from the script's output. Pure: no fd, no process.
** Contract with the loop: docs/ARCHITECTURE.md, "Contracts".
*/

// What routing knows about a CGI request: the only input from routing.
struct CgiTarget
{
	std::string	interpreter;	// cgi_ext value: "/usr/bin/python3"
	std::string	scriptPath;		// resolvePath(): "www/cgi-bin/hello.py"; empty: escapes root
	std::string	scriptName;		// URL path of the script: "/cgi-bin/hello.py"
	std::string	pathInfo;		// what follows it in the URL: "/extra", or empty
	std::string	query;			// after '?', still percent-encoded
};

// path is the normalised URL path, without the query. The script is the first
// segment whose extension has a cgi_ext in location. false: not a CGI request.
bool	findCgiTarget(const LocationConfig &location, const std::string &path,
			const std::string &query, CgiTarget &target);

CgiJob	makeCgiJob(const CgiTarget &target, const HttpRequest &request,
			const Client &client);

// Status, headers and body from a script's stdout. false: not a valid CGI
// response (502).
bool	parseCgiOutput(const std::string &output, HttpResponse &response);

#endif
