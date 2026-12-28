#include "http/RequestHandler.hpp"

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

static bool	hasStatus(const HandlerResult &result, const std::string &status)
{
	return (result.response.compare(0, 9 + status.size(), "HTTP/1.1 " + status) == 0);
}

static std::string	bodyOf(const HandlerResult &result)
{
	size_t	end = result.response.find("\r\n\r\n");

	return (end == std::string::npos ? "" : result.response.substr(end + 4));
}

static Client	clientOn(int port)
{
	Client	client;

	client.local = Listener("127.0.0.1", port);
	client.peer = Listener("127.0.0.1", 54321);
	return (client);
}

// The whole path a request takes in the event loop: parse, body limit at
// HeadersDone, then handle().
static HandlerResult	send(const RequestHandler &handler, const std::string &raw,
						int port = 8910)
{
	HttpRequest			request;
	Client				client = clientOn(port);
	HttpRequest::State	state = request.feed(raw.data(), raw.size());

	if (state == HttpRequest::HeadersDone)
	{
		request.setMaxBodySize(handler.bodyLimit(request, client));
		request.feed(NULL, 0);
	}
	return (handler.handle(request, client));
}

// "GET /x" -> a full request to route.test that asks to stay open
static HandlerResult	ask(const RequestHandler &handler, const std::string &line)
{
	return (send(handler, line + " HTTP/1.1\r\nHost: route.test\r\n\r\n"));
}

static void	testExamples(const RequestHandler &handler)
{
	HandlerResult	result;

	std::cout << "-- the routing examples" << std::endl;
	check("/uploads/../../etc/passwd refused with 400",
		hasStatus(ask(handler, "GET /uploads/../../etc/passwd"), "400 "));
	result = ask(handler, "POST /files/a");
	check("wrong method: 405", hasStatus(result, "405 "));
	check("with Allow listing the methods",
		contains(result.response, "\r\nAllow: GET, DELETE\r\n"));
	result = ask(handler, "GET /old-site");
	check("/old-site: 301", hasStatus(result, "301 "));
	check("with Location: /", contains(result.response, "\r\nLocation: /\r\n"));
}

static void	testCleaning(const RequestHandler &handler)
{
	std::cout << "-- the path is cleaned before matching" << std::endl;
	check("bad escape: 400", hasStatus(ask(handler, "GET /files/a%G1"), "400 "));
	check("escaped line break: 400", hasStatus(ask(handler, "GET /files/a%0Ab"), "400 "));
	// route.conf's /uploads has no upload_store: the POST handler's 403, not a 405
	check("/files/../uploads goes to /uploads (POST allowed there)",
		hasStatus(ask(handler, "POST /files/../uploads/a"), "403 "));
	check("/uploads/../files goes to /files (POST refused there)",
		hasStatus(ask(handler, "POST /uploads/../files/a"), "405 "));
	check("dots hidden as %2e%2e are seen",
		hasStatus(ask(handler, "POST /uploads/%2e%2e/files/a"), "405 "));
	check("percent-decoded path matches", hasStatus(ask(handler, "GET /%66iles/page.txt"), "200 "));
}

static void	testLocations(const RequestHandler &handler)
{
	HandlerResult	result;

	std::cout << "-- which location" << std::endl;
	result = ask(handler, "GET /nowhere");
	check("no matching location: 404", hasStatus(result, "404 "));
	check("with the configured error page", bodyOf(result) == "<p>route 404 page</p>\n");
	check("/filesX does not match /files", hasStatus(ask(handler, "GET /filesX"), "404 "));
	check("/files/ matches /files", hasStatus(ask(handler, "GET /files/"), "200 "));
	check("longest prefix wins: /old-site/deeper redirects",
		hasStatus(ask(handler, "GET /old-site/deeper"), "301 "));
}

static void	testMethods(const RequestHandler &handler)
{
	HandlerResult	result;

	std::cout << "-- methods" << std::endl;
	check("listed method passes (no such file: 404 from DELETE, not 405)",
		hasStatus(ask(handler, "DELETE /files/a"), "404 "));
	check("no allow_methods: GET passes", hasStatus(ask(handler, "GET /open/page.txt"), "200 "));
	result = ask(handler, "DELETE /open/a");
	check("no allow_methods: DELETE refused", hasStatus(result, "405 "));
	check("and Allow says GET", contains(result.response, "\r\nAllow: GET\r\n"));
	result = ask(handler, "HEAD /files/a");
	check("HEAD is never listed: 405", hasStatus(result, "405 "));
	check("HEAD answer has no body", bodyOf(result).empty()
		&& contains(result.response, "\r\nContent-Length: "));
	check("redirect comes before the method check",
		hasStatus(ask(handler, "POST /old-site"), "301 "));
}

static void	testDispatch(const RequestHandler &handler)
{
	std::cout << "-- dispatch and root" << std::endl;
	check("CGI extension reaches its handler: the script runs, even missing",
		ask(handler, "GET /cgi-bin/run.py?x=1").kind == HandlerResult::CgiPending);
	check("other files in /cgi-bin too",
		hasStatus(ask(handler, "GET /cgi-bin/page.txt"), "200 "));
	check("no root: no 403 from routing, GET answers 404",
		hasStatus(send(handler, "GET /x HTTP/1.1\r\nHost: a\r\n\r\n", 8911), "404 "));
}

static void	testBodyLimit(const RequestHandler &handler)
{
	std::cout << "-- body limit follows the cleaned path" << std::endl;
	check("/uploads accepts 3000 bytes (403 from POST: no upload_store, not 413)",
		hasStatus(send(handler, "POST /uploads/a HTTP/1.1\r\nHost: route.test\r\n"
			"Content-Length: 3000\r\n\r\n" + std::string(3000, 'x')), "403 "));
	check("/uploads/../files gets the /files limit (100)",
		hasStatus(send(handler, "DELETE /uploads/../files/a HTTP/1.1\r\n"
			"Host: route.test\r\nContent-Length: 3000\r\n\r\n"), "413 "));
}

static void	testKeepAlive(const RequestHandler &handler)
{
	std::cout << "-- routing answers keep the connection" << std::endl;
	check("404 stays open", !ask(handler, "GET /nowhere").close);
	check("405 stays open", !ask(handler, "POST /files/a").close);
	check("301 stays open", !ask(handler, "GET /old-site").close);
	check("400 from routing stays open",
		!ask(handler, "GET /a%G1").close);
	check("Connection: close is honoured",
		send(handler, "GET /nowhere HTTP/1.1\r\nHost: route.test\r\n"
			"Connection: close\r\n\r\n").close);
}

int	main(void)
{
	Config	config;

	if (!config.load("tests/configs/valid/route.conf"))
	{
		std::cout << "KO   load route.conf: " << config.error() << std::endl;
		return (1);
	}
	RequestHandler	handler(config);

	testExamples(handler);
	testCleaning(handler);
	testLocations(handler);
	testMethods(handler);
	testDispatch(handler);
	testBodyLimit(handler);
	testKeepAlive(handler);
	std::cout << "unit passed: " << g_passed << "   failed: " << g_failed
		<< std::endl;
	return (g_failed == 0 ? 0 : 1);
}
