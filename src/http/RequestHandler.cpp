#include "http/RequestHandler.hpp"
#include "http/Cgi.hpp"
#include "http/Delete.hpp"
#include "http/ErrorPage.hpp"
#include "http/FileUtils.hpp"
#include "http/HttpResponse.hpp"
#include "http/HttpUtils.hpp"
#include "http/StaticFile.hpp"
#include "http/Upload.hpp"
#include "http/Uri.hpp"
#include "webserv.hpp"

// Connection is a comma-separated list of tokens: "keep-alive, Upgrade"
static bool	hasToken(const std::string &list, const std::string &token)
{
	std::string	lower = toLower(list);
	size_t		start = 0;

	while (start <= lower.size())
	{
		size_t	comma = lower.find(',', start);
		if (comma == std::string::npos)
			comma = lower.size();
		if (trim(lower.substr(start, comma - start)) == token)
			return (true);
		start = comma + 1;
	}
	return (false);
}

// RFC 9112 section 9.3: HTTP/1.1 stays open unless asked to close, HTTP/1.0
// closes unless asked to stay open. After a parse error the stream position
// is unknown, so the connection always closes.
static bool	closeAfter(const HttpRequest &request)
{
	const std::string	&connection = request.header("connection");

	if (request.errorStatus() != 0 || hasToken(connection, "close"))
		return (true);
	if (request.version() == "HTTP/1.1")
		return (false);
	return (!hasToken(connection, "keep-alive"));
}

// The one way out: the Connection header and result.close come from the same
// value, so they can never disagree. A HEAD answer never carries a body.
static HandlerResult	finish(HttpResponse &response, const HttpRequest &request,
							bool close)
{
	HandlerResult	result;

	response.setClose(close);
	response.setHeadOnly(request.method() == "HEAD");
	result.kind = HandlerResult::Respond;
	result.response = response.buffer();
	result.close = close;
	return (result);
}

// A location without allow_methods accepts GET only: forgetting the line
// must make a location read-only, never writable.
static bool	methodAllowed(const LocationConfig &location, const std::string &method)
{
	if (location.allowMethods.empty())
		return (method == METHOD_GET);
	return (location.isMethodAllowed(method));
}

// "GET, POST", for the Allow header of a 405.
static std::string	allowedList(const LocationConfig &location)
{
	std::string	list;

	if (location.allowMethods.empty())
		return (METHOD_GET);
	for (size_t i = 0; i < location.allowMethods.size(); i++)
	{
		if (i > 0)
			list += ", ";
		list += location.allowMethods[i];
	}
	return (list);
}

// The answer when routing stops a request. A redirect carries Location;
// a 405 carries Allow (RFC 9110 requires it).
static HandlerResult	refuse(int status, const HttpRequest &request,
							const Route &route)
{
	HttpResponse	response = errorResponse(status, route.server);

	if (status == 405)
		response.addHeader("Allow", allowedList(*route.location));
	else if (status >= 300 && status < 400 && route.location != NULL)
		response.addHeader("Location", route.location->redirectTarget);
	return (finish(response, request, closeAfter(request)));
}

// A CGI request runs the interpreter even when the script is missing, as nginx
// hands it to FastCGI: the 42 cgi_tester answers any .bla URL. finishCgi()
// turns a missing script that gave no valid answer into 404. A directory or an
// unreadable file is still 403; without a root there are no files, as for GET: 404.
static HandlerResult	startCgi(const HttpRequest &request, const Client &client,
							const Route &route, const CgiTarget &target)
{
	HandlerResult	result;
	int				status;

	if (route.location->root.empty())
		status = 404;
	else if (target.scriptPath.empty())
		status = 403;
	else if ((status = checkFile(target.scriptPath)) == 404)
		status = 0;							// missing: the interpreter decides
	if (status != 0)
		return (refuse(status, request, route));
	result.kind = HandlerResult::CgiPending;
	result.cgi = makeCgiJob(target, request, client);
	return (result);
}

static HandlerResult	upload(const HttpRequest &request, const Route &route)
{
	HttpResponse	response = storeUpload(request, route);

	return (finish(response, request, closeAfter(request)));
}

static HandlerResult	removeFile(const HttpRequest &request, const Route &route)
{
	HttpResponse	response = deleteFile(route);	// Delete.hpp

	return (finish(response, request, closeAfter(request)));
}

// Step 5: hand the request to the worker for its method.
static HandlerResult	dispatch(const HttpRequest &request, const Client &client,
							const Route &route)
{
	CgiTarget	target;

	if (findCgiTarget(*route.location, route.path, route.query, target))
		return (startCgi(request, client, route, target));
	if (request.method() == METHOD_GET)
	{
		HttpResponse	response = serveStatic(route);	// StaticFile.hpp
		return (finish(response, request, closeAfter(request)));
	}
	if (request.method() == METHOD_POST)
		return (upload(request, route));
	return (removeFile(request, route));	// DELETE, the only method left
}

HandlerResult::HandlerResult() : kind(Respond), close(true)
{
}

RequestHandler::RequestHandler(const Config &config) : _config(config)
{
}

RequestHandler::~RequestHandler()
{
}

// The server block for this request: by the address the client reached, then
// by Host. Works even after a parse error, when Host may be missing:
// matchServer() then falls back to the default server of that address.
const ServerConfig	*RequestHandler::serverFor(const HttpRequest &request,
						const Client &client) const
{
	return (_config.matchServer(client.local, request.header("host")));
}

size_t	RequestHandler::bodyLimit(const HttpRequest &request,
			const Client &client) const
{
	const ServerConfig		*server = serverFor(request, client);
	const LocationConfig	*location;
	std::string				path;
	std::string				query;

	if (server == NULL)
		return (DEFAULT_CLIENT_MAX_BODY_SIZE);
	// same cleaned path as findRoute(): "/upload/../x" must not get /upload's limit
	if (!normalizeTarget(request.target(), path, query))
		return (server->clientMaxBodySize);	// handle() will answer 400
	location = server->matchLocation(path);
	if (location == NULL)
		return (server->clientMaxBodySize);
	return (location->clientMaxBodySize);
}

// Steps 1 to 4 of routing (ARCHITECTURE.md section 5). Fills route and
// returns 0 when the request may go on to a method handler, otherwise the
// status to answer: 400, 404, the location's return code, 405 or 403.
int	RequestHandler::findRoute(const HttpRequest &request, const Client &client,
		Route &route) const
{
	route.server = serverFor(request, client);
	if (route.server == NULL)
		return (500);			// every listener has a server: cannot happen
	if (!normalizeTarget(request.target(), route.path, route.query))
		return (400);
	route.location = route.server->matchLocation(route.path);
	if (route.location == NULL)
		return (404);
	if (route.location->hasRedirect())
		return (route.location->redirectCode);
	if (!methodAllowed(*route.location, request.method()))
		return (405);
	if (route.location->root.empty())
		return (0);				// no files here: the method handler decides
	route.file = route.location->resolvePath(route.path);
	if (route.file.empty())
		return (403);			// would leave the root
	return (0);
}

HandlerResult	RequestHandler::handle(const HttpRequest &request,
					const Client &client) const
{
	if (request.errorStatus() != 0)				// the parser refused it
	{
		HttpResponse	response = errorResponse(request.errorStatus(),
							serverFor(request, client));
		return (finish(response, request, true));
	}
	Route	route;
	int		status = findRoute(request, client, route);	// steps 1 to 4
	if (status != 0)
		return (refuse(status, request, route));
	return (dispatch(request, client, route));					// step 5
}

HandlerResult	RequestHandler::timeout(const HttpRequest &request,
					const Client &client) const
{
	HttpResponse	response = errorResponse(408, serverFor(request, client));

	return (finish(response, request, true));
}

HandlerResult	RequestHandler::finishCgi(const HttpRequest &request,
					const Client &client, const std::string &output,
					CgiOutcome outcome) const
{
	const ServerConfig	*server = serverFor(request, client);
	HttpResponse		response(200);

	if (outcome == CgiTimedOut)
		response = errorResponse(504, server);
	else if (outcome == CgiNotStarted)
		response = errorResponse(500, server);
	else if (outcome == CgiCrashed)
		response = errorResponse(502, server);
	else if (!parseCgiOutput(output, response))
		response = errorResponse(scriptMissing(request, client) ? 404 : 502, server);
	return (finish(response, request, closeAfter(request)));
}

// The script ran without giving a valid answer: if its file does not exist,
// that is why ("python3 missing.py" prints nothing), and the answer is 404.
bool	RequestHandler::scriptMissing(const HttpRequest &request,
			const Client &client) const
{
	Route		route;
	CgiTarget	target;

	if (findRoute(request, client, route) != 0
		|| !findCgiTarget(*route.location, route.path, route.query, target))
		return (false);
	return (checkFile(target.scriptPath) == 404);
}
