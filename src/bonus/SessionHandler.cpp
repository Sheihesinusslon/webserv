#include "bonus/SessionHandler.hpp"
#include "bonus/webserv_bonus.hpp"
#include "http/Cgi.hpp"
#include "http/HttpResponse.hpp"
#include "http/HttpUtils.hpp"

#include <cctype>
#include <utility>
#include <vector>

// What a script's X-Session lines ask for.
struct SessionChanges
{
	SessionChanges() : destroy(false) {}

	std::vector<std::pair<std::string, std::string> >	set;	// key, value ("" removes)
	bool												destroy;
};

static std::string	sessionId(const HttpRequest &request)
{
	return (cookieValue(request.header("cookie"), SESSION_COOKIE));
}

// Keys become environment names, SESSION_<KEY>.
static bool	validKey(const std::string &key)
{
	if (key.empty() || key.size() > MAX_SESSION_KEY)
		return (false);
	for (std::size_t i = 0; i < key.size(); i++)
	{
		if (!std::isalnum(static_cast<unsigned char>(key[i])) && key[i] != '_')
			return (false);
	}
	return (true);
}

static std::string	toUpper(std::string s)
{
	for (std::size_t i = 0; i < s.size(); i++)
		s[i] = std::toupper(static_cast<unsigned char>(s[i]));
	return (s);
}

static void	addSessionEnv(std::vector<std::string> &env, const Session *session)
{
	std::map<std::string, std::string>::const_iterator	it;

	if (session == NULL)
	{
		env.push_back("SESSION_ID=");
		return ;
	}
	env.push_back("SESSION_ID=" + session->id);
	for (it = session->data.begin(); it != session->data.end(); ++it)
		env.push_back("SESSION_" + toUpper(it->first) + "=" + it->second);
}

static bool	takeLine(std::string line, SessionChanges &changes)
{
	std::size_t	colon;
	std::size_t	equal;
	std::string	name;
	std::string	value;

	line.erase(line.find_last_not_of("\r\n") + 1);
	colon = line.find(':');
	if (colon == std::string::npos)
		return (false);
	name = toLower(line.substr(0, colon));
	value = trim(line.substr(colon + 1));
	if (name == "x-session-destroy")
		changes.destroy = true;
	else if (name != "x-session-set")
		return (false);
	else if ((equal = value.find('=')) != std::string::npos)
		changes.set.push_back(std::make_pair(toLower(trim(value.substr(0, equal))),
			trim(value.substr(equal + 1))));
	return (true);
}

// The script's output without its X-Session lines; the body is not touched.
static std::string	takeSessionHeaders(const std::string &output,
						SessionChanges &changes)
{
	std::string	kept;
	std::string	line;
	std::size_t	start = 0;
	std::size_t	end;

	while ((end = output.find('\n', start)) != std::string::npos)
	{
		line = output.substr(start, end + 1 - start);
		if (line == "\n" || line == "\r\n")
			break ;						// the headers are over
		if (!takeLine(line, changes))
			kept += line;
		start = end + 1;
	}
	return (kept + output.substr(start));
}

static bool	accepted(const std::string &key, const std::string &value)
{
	return (validKey(key) && value.size() <= MAX_SESSION_VALUE);
}

static bool	storesSomething(const SessionChanges &changes)
{
	for (std::size_t i = 0; i < changes.set.size(); i++)
	{
		if (!changes.set[i].second.empty()
			&& accepted(changes.set[i].first, changes.set[i].second))
			return (true);
	}
	return (false);
}

static void	store(Session &session, const SessionChanges &changes)
{
	for (std::size_t i = 0; i < changes.set.size(); i++)
	{
		const std::string	&key = changes.set[i].first;
		const std::string	&value = changes.set[i].second;

		if (!accepted(key, value))
			continue ;
		if (value.empty())
			session.data.erase(key);
		else if (session.data.count(key) != 0
			|| session.data.size() < MAX_SESSION_KEYS)
			session.data[key] = value;
	}
}

static std::string	setCookie(const std::string &id)
{
	std::string	line = "Set-Cookie: " SESSION_COOKIE "=" + id
		+ "; Path=/; HttpOnly; SameSite=Lax";

	if (id.empty())
		line += "; Max-Age=0";			// the browser drops it
	return (line + "\r\n");
}

// Returns the Set-Cookie line for the answer, "" when the cookie stays as is.
// A session starts with the first value stored, not with the first request.
static std::string	applyChanges(SessionStore &sessions, const std::string &id,
						const SessionChanges &changes)
{
	std::time_t	now = std::time(NULL);
	Session		*session;
	std::string	cookie;

	if (changes.destroy)
	{
		sessions.destroy(id);
		return (setCookie(""));
	}
	session = sessions.find(id, now);
	if (session == NULL)
	{
		if (!storesSomething(changes) || (session = sessions.create(now)) == NULL)
			return ("");
		cookie = setCookie(session->id);
	}
	store(*session, changes);
	return (cookie);
}

SessionHandler::SessionHandler(const Config &config) : RequestHandler(config)
{
}

SessionHandler::~SessionHandler()
{
}

HandlerResult	SessionHandler::handle(const HttpRequest &request,
					const Client &client) const
{
	HandlerResult	result = RequestHandler::handle(request, client);

	if (result.kind == HandlerResult::CgiPending)
		addSessionEnv(result.cgi.env,
			_sessions.find(sessionId(request), std::time(NULL)));
	return (result);
}

// The Set-Cookie line goes in front of the script's own headers, so it reaches
// the browser like any header a script writes. Changes apply only to a valid
// answer: a script that failed (502, 504, ...) changes nothing.
HandlerResult	SessionHandler::finishCgi(const HttpRequest &request,
					const Client &client, const std::string &output,
					CgiOutcome outcome) const
{
	SessionChanges	changes;
	HttpResponse	valid(200);
	std::string		rest = takeSessionHeaders(output, changes);

	if (outcome == CgiExited && (changes.destroy || !changes.set.empty())
		&& parseCgiOutput(rest, valid))
		rest = applyChanges(_sessions, sessionId(request), changes) + rest;
	return (RequestHandler::finishCgi(request, client, rest, outcome));
}
