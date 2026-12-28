#ifndef REQUESTHANDLER_HPP
# define REQUESTHANDLER_HPP

# include <cstddef>
# include <string>
# include <vector>

# include "config/Config.hpp"
# include "config/Listener.hpp"
# include "http/HttpRequest.hpp"
# include "http/Route.hpp"

/*
** The contract between the event loop (net, B) and the HTTP layer (http, C).
** Full description with the loop's side of it: docs/ARCHITECTURE.md, "Contracts".
**
** The loop owns every fd and never reads a header; the handler reads headers
** and never calls recv / send / poll. One RequestHandler serves the whole
** process: it keeps no per-request state, everything it needs is passed in.
**
**   State s = request.feed(data, n);
**   if (s == HttpRequest::HeadersDone)
**   {
**       request.setMaxBodySize(handler.bodyLimit(request, client));
**       s = request.feed(NULL, 0);
**   }
**   if (s == HttpRequest::Complete || s == HttpRequest::Error)
**       result = handler.handle(request, client);
**   // result.kind == Respond    -> queue result.response
**   // result.kind == CgiPending -> run result.cgi, poll it, then finishCgi()
*/

// Who is talking to us. Both ends come from the accepted socket.
struct Client
{
	Listener	local;	// address the client reached (getsockname): matchServer, SERVER_*
	Listener	peer;	// address the client came from (accept): REMOTE_ADDR
};

/*
** A CGI script to run, as plain data. The handler decides what runs; the loop
** runs it: pipe, fork, execve, polling the pipes, kill, waitpid. No fd or pid
** ever crosses the boundary, so each has one owner from creation to close.
** The script's stdin is request.body(), already de-chunked by the parser.
*/
struct CgiJob
{
	std::vector<std::string>	argv;	// { interpreter, script path }: absolute,
										// or relative to dir (the child chdirs first)
	std::vector<std::string>	env;	// "NAME=value", RFC 3875
	std::string					dir;	// the child chdirs here before execve
};

// How a CgiJob ended, as the loop saw it. finishCgi() turns it into a status.
enum CgiOutcome
{
	CgiExited,		// stdout reached EOF and the script exited: its output decides
	CgiCrashed,		// the script died from a signal the loop did not send: 502
	CgiTimedOut,	// the loop killed it, silent for CGI_TIMEOUT_SEC: 504
	CgiNotStarted	// pipe or fork failed in the server: 500
};

struct HandlerResult
{
	enum Kind
	{
		Respond,	// response holds a complete HTTP response: send it
		CgiPending	// a script must run: run cgi, then call finishCgi()
	};

	HandlerResult();

	Kind		kind;
	std::string	response;	// Respond: serialized status line, headers and body
	bool		close;		// Respond: close the connection once response is sent
	CgiJob		cgi;		// CgiPending
};

// Virtual so that the loop's tests can stand in for the real handler.
class RequestHandler
{
public:
	explicit RequestHandler(const Config &config);
	virtual ~RequestHandler();

	// At HeadersDone: the client_max_body_size of the location the request goes to.
	virtual size_t			bodyLimit(const HttpRequest &request, const Client &client) const;

	// At Complete or Error. An Error request is answered with its errorStatus().
	virtual HandlerResult	handle(const HttpRequest &request, const Client &client) const;

	virtual HandlerResult	timeout(const HttpRequest &request, const Client &client) const;

	// The job of a CgiPending result is over. output is everything the script
	// wrote to stdout (so far, if it was killed). Always returns Respond.
	virtual HandlerResult	finishCgi(const HttpRequest &request,
								const Client &client, const std::string &output,
								CgiOutcome outcome) const;

private:
	const ServerConfig	*serverFor(const HttpRequest &request,
							const Client &client) const;
	int					findRoute(const HttpRequest &request,
							const Client &client, Route &route) const;
	bool				scriptMissing(const HttpRequest &request,
							const Client &client) const;

	const Config	&_config;
};

#endif
