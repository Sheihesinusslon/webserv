#include "bonus/Session.hpp"
#include "bonus/SessionHandler.hpp"
#include "bonus/webserv_bonus.hpp"
#include "config/Config.hpp"
#include "http/HttpRequest.hpp"

#include <iostream>
#include <string>

static int	g_passed = 0;
static int	g_failed = 0;

static void	check(const std::string &name, bool condition)
{
	if (condition)
	{
		std::cout << "OK   " << name << std::endl;
		g_passed++;
	}
	else
	{
		std::cout << "KO   " << name << std::endl;
		g_failed++;
	}
}

static bool	contains(const std::string &s, const std::string &needle)
{
	return (s.find(needle) != std::string::npos);
}

static bool	isId(const std::string &id)
{
	return (id.size() == 32
		&& id.find_first_not_of("0123456789abcdef") == std::string::npos);
}

// The value of NAME in the job's env, "<unset>" when absent.
static std::string	env(const CgiJob &job, const std::string &name)
{
	for (std::size_t i = 0; i < job.env.size(); i++)
	{
		if (job.env[i].compare(0, name.size() + 1, name + "=") == 0)
			return (job.env[i].substr(name.size() + 1));
	}
	return ("<unset>");
}

// The id in "Set-Cookie: sid=<id>; ...", "" when there is none.
static std::string	cookieIn(const std::string &response)
{
	std::size_t	at = response.find("Set-Cookie: sid=");

	if (at == std::string::npos)
		return ("");
	at += 16;
	return (response.substr(at, response.find(';', at) - at));
}

static void	testCookieValue(void)
{
	std::cout << "-- cookieValue" << std::endl;
	check("only one", cookieValue("sid=abc", "sid") == "abc");
	check("among others", cookieValue("a=1; sid=abc; b=2", "sid") == "abc");
	check("spaces around", cookieValue("a=1 ;  sid = abc ", "sid") == "abc");
	check("joined headers", cookieValue("a=1, sid=abc", "sid") == "abc");
	check("absent", cookieValue("a=1; b=2", "sid") == "");
	check("name only", cookieValue("sid; a=1", "sid") == "");
	check("not a prefix match", cookieValue("xsid=1", "sid") == "");
	check("empty header", cookieValue("", "sid") == "");
}

static void	testStore(void)
{
	SessionStore	store;
	Session			*session;
	std::string		first;

	std::cout << "-- SessionStore" << std::endl;
	session = store.create(1000);
	check("create: 32 hex digits", session != NULL && isId(session->id));
	first = session->id;
	check("ids differ", store.create(1000)->id != first);
	check("find", store.find(first, 1000) != NULL);
	check("unknown id", store.find("0123", 1000) == NULL);
	check("still alive at the timeout",
		store.find(first, 1000 + SESSION_TIMEOUT_SEC) != NULL);
	check("find refreshes the clock",
		store.find(first, 1000 + 2 * SESSION_TIMEOUT_SEC) != NULL);
	check("idle too long: gone",
		store.find(first, 1001 + 3 * SESSION_TIMEOUT_SEC) == NULL);
	first = store.create(5000)->id;
	store.destroy(first);
	check("destroy", store.find(first, 5000) == NULL);
}

static void	testLimit(void)
{
	SessionStore	store;
	std::string		oldest = store.create(0)->id;

	std::cout << "-- MAX_SESSIONS" << std::endl;
	for (std::time_t t = 1; t <= MAX_SESSIONS; t++)
		store.create(t);
	check("never more than MAX_SESSIONS", store.size() == MAX_SESSIONS);
	check("the least recently used went", store.find(oldest, MAX_SESSIONS) == NULL);
	store.create(MAX_SESSIONS + SESSION_TIMEOUT_SEC + 1);
	check("expired sessions dropped on create", store.size() == 1);
}

// A request to cgi.test (tests/configs/valid/cgi.conf), with a sid cookie.
static void	request(HttpRequest &r, const std::string &sid)
{
	std::string	raw = "GET /cgi-bin/echo.py HTTP/1.1\r\nHost: cgi.test\r\n";

	if (!sid.empty())
		raw += "Cookie: theme=dark; sid=" + sid + "\r\n";
	raw += "\r\n";
	if (r.feed(raw.data(), raw.size()) == HttpRequest::HeadersDone)
	{
		r.setMaxBodySize(1000);
		r.feed(NULL, 0);
	}
}

static Client	client(void)
{
	Client	c;

	c.local = Listener("127.0.0.1", 8930);
	c.peer = Listener("127.0.0.1", 40000);
	return (c);
}

static CgiJob	start(const SessionHandler &handler, const std::string &sid)
{
	HttpRequest	r;

	request(r, sid);
	return (handler.handle(r, client()).cgi);
}

static std::string	answer(const SessionHandler &handler, const std::string &sid,
						const std::string &output, CgiOutcome outcome = CgiExited)
{
	HttpRequest	r;

	request(r, sid);
	return (handler.finishCgi(r, client(), output, outcome).response);
}

static void	testHandler(const SessionHandler &handler)
{
	std::string	response;
	std::string	sid;

	std::cout << "-- SessionHandler" << std::endl;
	check("no session: SESSION_ID empty", env(start(handler, ""), "SESSION_ID") == "");
	response = answer(handler, "", "Content-Type: text/plain\n\nhi");
	check("nothing stored: no cookie", cookieIn(response).empty());

	response = answer(handler, "", "X-Session-Set: User = ana\r\n"
		"X-Session-Set: bad-key=1\nContent-Type: text/plain\n\nX-Session-Set: a=b");
	sid = cookieIn(response);
	check("first value: new session, Set-Cookie", isId(sid));
	check("cookie attributes", contains(response, "; Path=/; HttpOnly; SameSite=Lax\r\n"));
	check("X-Session lines removed", !contains(response, "X-Session-Set: User"));
	check("the body is not touched", contains(response, "\r\n\r\nX-Session-Set: a=b"));

	CgiJob	job = start(handler, sid);
	check("SESSION_ID from the cookie", env(job, "SESSION_ID") == sid);
	check("key case folded: SESSION_USER", env(job, "SESSION_USER") == "ana");
	check("a key that is no name: ignored", env(job, "SESSION_BAD-KEY") == "<unset>");

	response = answer(handler, sid, "X-Session-Set: user=\nX-Session-Set: n=1\n"
		"Content-Type: text/plain\n\n");
	check("known session: no new cookie", cookieIn(response).empty());
	job = start(handler, sid);
	check("empty value removes", env(job, "SESSION_USER") == "<unset>");
	check("other key stored", env(job, "SESSION_N") == "1");

	answer(handler, sid, "X-Session-Set: n=2\n\n");
	check("invalid answer: nothing changes", env(start(handler, sid), "SESSION_N") == "1");
	answer(handler, sid, "X-Session-Set: n=3\nContent-Type: a\n\n", CgiTimedOut);
	check("script killed: nothing changes", env(start(handler, sid), "SESSION_N") == "1");
	answer(handler, sid, "X-Session-Set: n=" + std::string(MAX_SESSION_VALUE + 1, 'x')
		+ "\nContent-Type: a\n\n");
	check("value too long: ignored", env(start(handler, sid), "SESSION_N") == "1");

	response = answer(handler, "", "X-Session-Set: k=\nContent-Type: a\n\n");
	check("only removals: no session", cookieIn(response).empty());
	response = answer(handler, "0123456789abcdef0123456789abcdef",
		"X-Session-Set: n=1\nContent-Type: a\n\n");
	check("unknown id: a new one, never adopted", isId(cookieIn(response))
		&& cookieIn(response) != "0123456789abcdef0123456789abcdef");

	response = answer(handler, sid, "X-Session-Destroy: 1\nStatus: 303\n"
		"Location: /\n\n");
	check("destroy: cookie cleared", contains(response, "Set-Cookie: sid=; ")
		&& contains(response, "Max-Age=0"));
	check("destroy: the script's answer kept", contains(response, "HTTP/1.1 303 "));
	check("destroy: session gone", env(start(handler, sid), "SESSION_ID") == "");
}

int	main(void)
{
	Config	config;

	if (!config.load("tests/configs/valid/cgi.conf"))
	{
		std::cout << "KO   load cgi.conf" << std::endl;
		return (1);
	}
	SessionHandler	handler(config);

	testCookieValue();
	testStore();
	testLimit();
	testHandler(handler);
	std::cout << "unit passed: " << g_passed << "   failed: " << g_failed
		<< std::endl;
	return (g_failed == 0 ? 0 : 1);
}
