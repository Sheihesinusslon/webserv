#include "http/RequestHandler.hpp"
#include "http/Cgi.hpp"
#include "http/ErrorPage.hpp"
#include "http/HttpStatus.hpp"
#include "http/HttpUtils.hpp"
#include "webserv.hpp"

#include <sstream>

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

static HandlerResult	respond(int code, bool close)
{
	HandlerResult		result;
	std::ostringstream	out;
	std::string			body;

	if (code == 200)
		body = "Hello, world!\n";
	else
	{
		std::ostringstream	text;
		text << code << " " << reasonPhrase(code) << "\n";
		body = text.str();
	}
	out << "HTTP/1.1 " << code << " " << reasonPhrase(code) << "\r\n"
		<< "Content-Type: text/plain\r\n"
		<< "Content-Length: " << body.size() << "\r\n"
		<< "Connection: " << (close ? "close" : "keep-alive") << "\r\n"
		<< "\r\n" << body;
	result.kind = HandlerResult::Respond;
	result.response = out.str();
	result.close = close;
	return (result);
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

size_t	RequestHandler::bodyLimit(const HttpRequest &request,
			const Client &client) const
{
	const ServerConfig		*server;
	const LocationConfig	*location;

	server = _config.matchServer(client.local, request.header("host"));
	if (server == NULL)
		return (DEFAULT_CLIENT_MAX_BODY_SIZE);
	location = server->matchLocation(
			request.target().substr(0, request.target().find('?')));
	if (location == NULL)
		return (server->clientMaxBodySize);
	return (location->clientMaxBodySize);
}

// Stub
HandlerResult	RequestHandler::handle(const HttpRequest &request,
					const Client &client) const
{
	(void)client;
	if (request.errorStatus() != 0)
		return (respond(request.errorStatus(), true));
	return (respond(200, closeAfter(request)));
}

// Stub
HandlerResult	RequestHandler::timeout(const HttpRequest &request,
					const Client &client) const
{
	(void)request;
	(void)client;
	return (respond(408, true));
}

HandlerResult	RequestHandler::finishCgi(const HttpRequest &request,
					const Client &client, const std::string &output,
					CgiOutcome outcome) const
{
	const ServerConfig	*server;
	HttpResponse		response(200);
	HandlerResult		result;

	server = _config.matchServer(client.local, request.header("host"));
	if (outcome == CgiTimedOut)
		response = errorResponse(504, server);
	else if (outcome == CgiNotStarted)
		response = errorResponse(500, server);
	else if (outcome == CgiCrashed || !parseCgiOutput(output, response))
		response = errorResponse(502, server);
	result.kind = HandlerResult::Respond;
	result.close = closeAfter(request);
	response.setClose(result.close);
	response.setHeadOnly(request.method() == "HEAD");
	result.response = response.buffer();
	return (result);
}
