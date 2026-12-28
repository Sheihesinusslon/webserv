#ifndef SESSIONHANDLER_HPP
# define SESSIONHANDLER_HPP

# include "bonus/Session.hpp"
# include "http/RequestHandler.hpp"

/*
** The handler of webserv_bonus: the same answers, plus sessions for CGI
** scripts. docs/ARCHITECTURE.md section 4, Sessions.
**
**   handle()     a script starts: SESSION_ID and SESSION_<KEY> for each
**                stored value join its environment
**   finishCgi()  the script answered: its X-Session-Set / X-Session-Destroy
**                lines change the session and are removed from the answer
**
** The store is state shared across requests, so it is mutable: the loop
** keeps the const interface of the plain handler.
*/
class SessionHandler : public RequestHandler
{
public:
	explicit SessionHandler(const Config &config);
	virtual ~SessionHandler();

	virtual HandlerResult	handle(const HttpRequest &request, const Client &client) const;
	virtual HandlerResult	finishCgi(const HttpRequest &request,
								const Client &client, const std::string &output,
								CgiOutcome outcome) const;

private:
	mutable SessionStore	_sessions;
};

#endif
