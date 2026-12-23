#include "http/Cgi.hpp"
#include "http/RequestHandler.hpp"
#include "webserv.hpp"

#include <algorithm>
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

static void	checkEqual(const std::string &name, const std::string &got,
				const std::string &want)
{
	if (got == want)
		check(name, true);
	else
	{
		std::cout << "KO   " << name << " (want \"" << want << "\", got \""
			<< got << "\")" << std::endl;
		g_failed++;
	}
}

static bool	startsWith(const std::string &s, const std::string &prefix)
{
	return (s.compare(0, prefix.size(), prefix) == 0);
}

static bool	contains(const std::string &s, const std::string &needle)
{
	return (s.find(needle) != std::string::npos);
}

static LocationConfig	cgiLocation(void)
{
	LocationConfig	location;

	location.path = "/cgi-bin";
	location.root = "www/cgi-bin";
	location.hasRoot = true;
	location.cgiExt[".py"] = "/usr/bin/python3";
	location.cgiExt[".bla"] = "/opt/cgi_tester";
	return (location);
}

static void	feed(HttpRequest &request, const std::string &raw)
{
	if (request.feed(raw.data(), raw.size()) == HttpRequest::HeadersDone)
	{
		request.setMaxBodySize(1000000);
		request.feed(NULL, 0);
	}
}

static Client	client(void)
{
	Client	c;

	c.local = Listener("127.0.0.1", 8080);
	c.peer = Listener("[::1]", 54321);
	return (c);
}

// The value of NAME in the job's env, "<unset>" when absent.
static std::string	env(const CgiJob &job, const std::string &name)
{
	std::size_t	i;

	for (i = 0; i < job.env.size(); i++)
	{
		if (startsWith(job.env[i], name + "="))
			return (job.env[i].substr(name.size() + 1));
	}
	return ("<unset>");
}

static void	testFindTarget(void)
{
	LocationConfig	location = cgiLocation();
	CgiTarget		target;

	std::cout << "-- findCgiTarget" << std::endl;
	check("script found", findCgiTarget(location, "/cgi-bin/hello.py", "a=1",
		target));
	checkEqual("interpreter from cgi_ext", target.interpreter, "/usr/bin/python3");
	checkEqual("script path from root", target.scriptPath, "www/cgi-bin/hello.py");
	checkEqual("script name", target.scriptName, "/cgi-bin/hello.py");
	checkEqual("no path info", target.pathInfo, "");
	checkEqual("query kept", target.query, "a=1");
	check("with path info", findCgiTarget(location, "/cgi-bin/sub/x.bla/a/b.txt",
		"", target));
	checkEqual("script ends at its extension", target.scriptName,
		"/cgi-bin/sub/x.bla");
	checkEqual("the rest is path info", target.pathInfo, "/a/b.txt");
	checkEqual("other interpreter", target.interpreter, "/opt/cgi_tester");
	check("first matching segment wins", findCgiTarget(location,
		"/cgi-bin/a.py/b.py", "", target) && target.pathInfo == "/b.py");
	check("unknown extension: not CGI", !findCgiTarget(location,
		"/cgi-bin/page.html", "", target));
	check("no extension: not CGI", !findCgiTarget(location, "/cgi-bin/run", "",
		target));
	check("dot file is not an extension", !findCgiTarget(location,
		"/cgi-bin/.py", "", target));
	check("extension in a directory only", findCgiTarget(location,
		"/cgi-bin/dir.py/", "", target) && target.pathInfo == "/");
	check("location without cgi_ext", !findCgiTarget(LocationConfig(),
		"/x.py", "", target));
}

static void	testJob(void)
{
	HttpRequest	request;
	CgiTarget	target;
	CgiJob		job;

	std::cout << "-- makeCgiJob" << std::endl;
	findCgiTarget(cgiLocation(), "/cgi-bin/hello.py/extra", "a=1&b=%20", target);
	feed(request, "POST /cgi-bin/hello.py/extra?a=1&b=%20 HTTP/1.1\r\n"
		"Host: Example.test:8080\r\nContent-Type: text/plain\r\n"
		"User-Agent: unit\r\nX-Multi-Word: yes\r\nProxy: evil\r\n"
		"Transfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n0\r\n\r\n");
	job = makeCgiJob(target, request, client());
	check("argv: interpreter, then script", job.argv.size() == 2
		&& job.argv[0] == "/usr/bin/python3");
	checkEqual("script relative to its dir", job.argv[1], "hello.py");
	checkEqual("runs in the script's dir", job.dir, "www/cgi-bin");
	checkEqual("GATEWAY_INTERFACE", env(job, "GATEWAY_INTERFACE"), "CGI/1.1");
	checkEqual("SERVER_PROTOCOL", env(job, "SERVER_PROTOCOL"), "HTTP/1.1");
	checkEqual("SERVER_NAME from Host, port stripped", env(job, "SERVER_NAME"),
		"Example.test");
	checkEqual("SERVER_PORT", env(job, "SERVER_PORT"), "8080");
	checkEqual("REQUEST_METHOD", env(job, "REQUEST_METHOD"), "POST");
	checkEqual("REQUEST_URI raw", env(job, "REQUEST_URI"),
		"/cgi-bin/hello.py/extra?a=1&b=%20");
	checkEqual("SCRIPT_NAME", env(job, "SCRIPT_NAME"), "/cgi-bin/hello.py");
	checkEqual("SCRIPT_FILENAME", env(job, "SCRIPT_FILENAME"), "hello.py");
	checkEqual("PATH_INFO", env(job, "PATH_INFO"), "/extra");
	checkEqual("QUERY_STRING still encoded", env(job, "QUERY_STRING"), "a=1&b=%20");
	checkEqual("REMOTE_ADDR without brackets", env(job, "REMOTE_ADDR"), "::1");
	checkEqual("REMOTE_PORT", env(job, "REMOTE_PORT"), "54321");
	checkEqual("REDIRECT_STATUS for php-cgi", env(job, "REDIRECT_STATUS"), "200");
	checkEqual("CONTENT_LENGTH of the de-chunked body", env(job, "CONTENT_LENGTH"),
		"5");
	checkEqual("CONTENT_TYPE", env(job, "CONTENT_TYPE"), "text/plain");
	checkEqual("HTTP_USER_AGENT", env(job, "HTTP_USER_AGENT"), "unit");
	checkEqual("dashes become underscores", env(job, "HTTP_X_MULTI_WORD"), "yes");
	checkEqual("HTTP_HOST", env(job, "HTTP_HOST"), "Example.test:8080");
	checkEqual("no HTTP_PROXY (httpoxy)", env(job, "HTTP_PROXY"), "<unset>");
	checkEqual("no HTTP_TRANSFER_ENCODING", env(job, "HTTP_TRANSFER_ENCODING"),
		"<unset>");
	checkEqual("no HTTP_CONTENT_TYPE", env(job, "HTTP_CONTENT_TYPE"), "<unset>");
}

static void	testJobGet(void)
{
	HttpRequest	request;
	CgiTarget	target;
	CgiJob		job;

	std::cout << "-- makeCgiJob: GET, no Host, absolute script" << std::endl;
	target.interpreter = "/usr/bin/python3";
	target.scriptPath = "/srv/cgi/run.py";
	target.scriptName = "/run.py";
	feed(request, "GET /run.py HTTP/1.0\r\n\r\n");
	job = makeCgiJob(target, request, client());
	checkEqual("absolute script kept", job.argv[1], "/srv/cgi/run.py");
	checkEqual("its dir", job.dir, "/srv/cgi");
	checkEqual("no body: no CONTENT_LENGTH", env(job, "CONTENT_LENGTH"), "<unset>");
	checkEqual("QUERY_STRING set even when empty", env(job, "QUERY_STRING"), "");
	checkEqual("no path info: PATH_INFO is the script's path (cgi_tester)",
		env(job, "PATH_INFO"), "/run.py");
	checkEqual("SERVER_NAME falls back to the address", env(job, "SERVER_NAME"),
		"127.0.0.1");
	checkEqual("HTTP/1.0", env(job, "SERVER_PROTOCOL"), "HTTP/1.0");
}

static std::string	parsed(const std::string &output)
{
	HttpResponse	response(200);

	if (!parseCgiOutput(output, response))
		return ("<invalid>");
	return (response.buffer());
}

static std::string	bodyOf(const std::string &response)
{
	std::size_t	end = response.find("\r\n\r\n");

	return (end == std::string::npos ? "" : response.substr(end + 4));
}

static void	testParse(void)
{
	std::string	out;

	std::cout << "-- parseCgiOutput" << std::endl;
	out = parsed("Content-Type: text/html\r\n\r\n<p>hi</p>");
	check("CRLF headers: 200", startsWith(out, "HTTP/1.1 200 OK\r\n"));
	check("Content-Type kept", contains(out, "\r\nContent-Type: text/html\r\n"));
	check("Content-Length computed", contains(out, "\r\nContent-Length: 9\r\n"));
	checkEqual("body to EOF", bodyOf(out), "<p>hi</p>");
	out = parsed("Content-type: text/plain\n\nline1\nline2\n");
	check("LF headers, any case", contains(out, "Content-Type: text/plain"));
	checkEqual("body keeps its newlines", bodyOf(out), "line1\nline2\n");
	out = parsed("Status: 404 Not Found\nContent-Type: text/plain\n\ngone");
	check("Status sets the code", startsWith(out, "HTTP/1.1 404 Not Found\r\n"));
	out = parsed("Status: 201\n\n");
	check("Status alone is enough", startsWith(out, "HTTP/1.1 201 "));
	out = parsed("Location: /elsewhere\n\n");
	check("Location alone: 302", startsWith(out, "HTTP/1.1 302 "));
	check("with the Location header", contains(out, "\r\nLocation: /elsewhere\r\n"));
	out = parsed("Status: 301\nLocation: /x\n\n");
	check("Location with Status keeps it", startsWith(out, "HTTP/1.1 301 "));
	out = parsed("Content-Type: text/plain\nX-Script: 1\nSet-Cookie: a=b\n\nok");
	check("other headers passed on", contains(out, "\r\nX-Script: 1\r\n")
		&& contains(out, "\r\nSet-Cookie: a=b\r\n"));
	out = parsed("Content-Type: text/plain\nContent-Length: 2\n\nokEXTRA");
	checkEqual("Content-Length cuts the body", bodyOf(out), "ok");
	out = parsed("Content-Type: text/plain\nConnection: close\nServer: evil\n\nx");
	check("Connection / Server are ours", !contains(out, "Server: evil")
		&& contains(out, "Connection: close"));
	checkEqual("no output", parsed(""), "<invalid>");
	checkEqual("no blank line", parsed("Content-Type: text/plain\nbody"), "<invalid>");
	checkEqual("body only", parsed("\nhello"), "<invalid>");
	checkEqual("none of Status / Content-Type / Location",
		parsed("X-Only: 1\n\nbody"), "<invalid>");
	checkEqual("line without colon", parsed("Content-Type: a\nbroken\n\n"),
		"<invalid>");
	checkEqual("space before the colon", parsed("Content-Type : a\n\n"),
		"<invalid>");
	checkEqual("bad Status", parsed("Status: abc\n\n"), "<invalid>");
	checkEqual("Status out of range", parsed("Status: 999\n\n"), "<invalid>");
	checkEqual("Content-Length beyond the output",
		parsed("Content-Type: a\nContent-Length: 10\n\nshort"), "<invalid>");
	checkEqual("Content-Length not a number",
		parsed("Content-Type: a\nContent-Length: x\n\nshort"), "<invalid>");
}

static HandlerResult	finish(const RequestHandler &handler, const std::string &raw,
							const std::string &output, CgiOutcome outcome)
{
	HttpRequest	request;
	Client		c;

	c.local = Listener("127.0.0.1", 8900);
	c.peer = Listener("127.0.0.1", 40000);
	feed(request, raw);
	return (handler.finishCgi(request, c, output, outcome));
}

static void	testFinish(const RequestHandler &handler)
{
	const std::string	get = "GET /x.py HTTP/1.1\r\nHost: big.test\r\n\r\n";
	HandlerResult		result;

	std::cout << "-- finishCgi" << std::endl;
	result = finish(handler, get, "Content-Type: text/plain\n\nhello", CgiExited);
	check("valid output: 200", startsWith(result.response, "HTTP/1.1 200 "));
	checkEqual("with the script's body", bodyOf(result.response), "hello");
	check("keep-alive kept", !result.close
		&& contains(result.response, "Connection: keep-alive"));
	result = finish(handler, get, "garbage", CgiExited);
	check("invalid output: 502", startsWith(result.response, "HTTP/1.1 502 "));
	result = finish(handler, get, "Content-Type: text/plain\n\nhello", CgiCrashed);
	check("crashed, even with output: 502",
		startsWith(result.response, "HTTP/1.1 502 "));
	result = finish(handler, get, "Content-Type: text/plain\n\npartial", CgiTimedOut);
	check("timed out: 504", startsWith(result.response, "HTTP/1.1 504 "));
	result = finish(handler, get, "", CgiNotStarted);
	check("not started: 500", startsWith(result.response, "HTTP/1.1 500 "));
	result = finish(handler, "GET /x.py HTTP/1.1\r\nHost: big.test\r\n"
		"Connection: close\r\n\r\n", "Status: 200\n\n", CgiExited);
	check("Connection: close obeyed", result.close);
	result = finish(handler, "HEAD /x.py HTTP/1.1\r\nHost: big.test\r\n\r\n",
		"Content-Type: text/plain\n\nhello", CgiExited);
	check("HEAD: headers, no body", contains(result.response, "Content-Length: 5")
		&& bodyOf(result.response).empty());
}

// handle() on a request to cgi.test (tests/configs/valid/cgi.conf).
static HandlerResult	handle(const RequestHandler &handler, const std::string &line)
{
	HttpRequest	request;
	Client		c;

	c.local = Listener("127.0.0.1", 8930);
	c.peer = Listener("127.0.0.1", 40000);
	feed(request, line + " HTTP/1.1\r\nHost: cgi.test\r\n\r\n");
	return (handler.handle(request, c));
}

// finishCgi() for a script of cgi.test that ran and wrote output.
static HandlerResult	finishCgiTest(const RequestHandler &handler,
							const std::string &line, const std::string &output)
{
	HttpRequest	request;
	Client		c;

	c.local = Listener("127.0.0.1", 8930);
	c.peer = Listener("127.0.0.1", 40000);
	feed(request, line + " HTTP/1.1\r\nHost: cgi.test\r\n\r\n");
	return (handler.finishCgi(request, c, output, CgiExited));
}

static void	testHandle(const RequestHandler &handler)
{
	HandlerResult	result;

	std::cout << "-- handle() starts a script" << std::endl;
	result = handle(handler, "GET /cgi-bin/echo.py/extra?a=1");
	check("CgiPending", result.kind == HandlerResult::CgiPending);
	check("argv: interpreter, then script", result.cgi.argv.size() == 2
		&& result.cgi.argv[0] == "/usr/bin/python3"
		&& result.cgi.argv[1] == "echo.py");
	checkEqual("runs in the script's dir", result.cgi.dir, "tests/cgi");
	checkEqual("SCRIPT_NAME", env(result.cgi, "SCRIPT_NAME"), "/cgi-bin/echo.py");
	checkEqual("PATH_INFO", env(result.cgi, "PATH_INFO"), "/extra");
	checkEqual("QUERY_STRING", env(result.cgi, "QUERY_STRING"), "a=1");
	result = handle(handler, "GET /cgi-bin/info.php");
	check("second interpreter, chosen by extension",
		result.kind == HandlerResult::CgiPending
		&& result.cgi.argv[0] == "/usr/bin/php-cgi"
		&& result.cgi.argv[1] == "info.php");
	checkEqual("php-cgi: SCRIPT_FILENAME", env(result.cgi, "SCRIPT_FILENAME"),
		"info.php");
	checkEqual("php-cgi: REDIRECT_STATUS", env(result.cgi, "REDIRECT_STATUS"), "200");
	result = handle(handler, "GET /cgi-bin/../cgi-bin/echo.py");
	check("path cleaned first", result.kind == HandlerResult::CgiPending
		&& env(result.cgi, "SCRIPT_NAME") == "/cgi-bin/echo.py");
	result = handle(handler, "GET /cgi-bin/missing.py");
	check("missing script: the interpreter still runs (cgi_tester answers any .bla)",
		result.kind == HandlerResult::CgiPending
		&& env(result.cgi, "SCRIPT_FILENAME") == "missing.py");
	result = finishCgiTest(handler, "GET /cgi-bin/missing.py", "");
	check("missing script, no valid answer: 404",
		startsWith(result.response, "HTTP/1.1 404 "));
	result = finishCgiTest(handler, "GET /cgi-bin/missing.py", "Status: 200\n\nok");
	check("missing script, valid answer: served",
		startsWith(result.response, "HTTP/1.1 200 "));
	result = finishCgiTest(handler, "GET /cgi-bin/bad.py", "");
	check("existing script, no valid answer: 502",
		startsWith(result.response, "HTTP/1.1 502 "));
	result = handle(handler, "GET /cgi-bin/dir.py/x");
	check("a directory is not a script: 403",
		startsWith(result.response, "HTTP/1.1 403 "));
	result = handle(handler, "GET /noroot/echo.py");
	check("location without root: 404",
		startsWith(result.response, "HTTP/1.1 404 "));
	result = handle(handler, "DELETE /cgi-bin/echo.py");
	check("method not allowed: 405 before the script",
		startsWith(result.response, "HTTP/1.1 405 "));
	result = handle(handler, "GET /cgi-bin/youpi.bla");
	check("extension without cgi_ext: not CGI",
		result.kind == HandlerResult::Respond);
}

int	main(void)
{
	Config	config;
	Config	cgiConfig;

	if (!config.load("tests/configs/valid/handler.conf")
		|| !cgiConfig.load("tests/configs/valid/cgi.conf"))
	{
		std::cout << "KO   load handler.conf / cgi.conf" << std::endl;
		return (1);
	}
	RequestHandler	handler(config);
	RequestHandler	cgiHandler(cgiConfig);

	testFindTarget();
	testJob();
	testJobGet();
	testParse();
	testFinish(handler);
	testHandle(cgiHandler);
	std::cout << "unit passed: " << g_passed << "   failed: " << g_failed
		<< std::endl;
	return (g_failed == 0 ? 0 : 1);
}
