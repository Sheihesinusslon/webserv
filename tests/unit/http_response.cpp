#include "http/ErrorPage.hpp"
#include "http/FileUtils.hpp"
#include "http/HttpResponse.hpp"
#include "http/HttpStatus.hpp"

#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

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

static size_t	count(const std::string &s, const std::string &needle)
{
	size_t	n = 0;
	size_t	at = s.find(needle);

	while (at != std::string::npos)
	{
		n++;
		at = s.find(needle, at + needle.size());
	}
	return (n);
}

static std::string	bodyOf(const std::string &raw)
{
	size_t	end = raw.find("\r\n\r\n");

	return (end == std::string::npos ? "" : raw.substr(end + 4));
}

// Header names in the order they appear, "Server,Date,..."
static std::string	headerNames(const std::string &raw)
{
	std::istringstream	in(raw.substr(0, raw.find("\r\n\r\n")));
	std::string			line;
	std::string			names;

	std::getline(in, line);		// status line
	while (std::getline(in, line))
	{
		if (!names.empty())
			names += ",";
		names += line.substr(0, line.find(':'));
	}
	return (names);
}

// "Date: Thu, 03 Dec 2026 22:56:09 GMT"
static bool	hasHttpDate(const std::string &raw)
{
	size_t	at = raw.find("\r\nDate: ");

	if (at == std::string::npos)
		return (false);
	std::string	date = raw.substr(at + 8, raw.find("\r\n", at + 2) - at - 8);
	return (date.size() == 29 && date.compare(3, 2, ", ") == 0
		&& date[19] == ':' && date[22] == ':' && date.compare(25, 4, " GMT") == 0);
}

static void	writeFile(const std::string &path, const std::string &content)
{
	std::ofstream	file(path.c_str(), std::ios::out | std::ios::binary);

	file << content;
}

static void	testStatus(void)
{
	std::cout << "-- reason phrases" << std::endl;
	check("200", reasonPhrase(200) == "OK");
	check("404", reasonPhrase(404) == "Not Found");
	check("408", reasonPhrase(408) == "Request Timeout");
	check("505", reasonPhrase(505) == "HTTP Version Not Supported");
	check("unlisted code", reasonPhrase(599) == "Unknown");
}

static void	testSerialization(void)
{
	HttpResponse	response(200);
	std::string		raw;

	std::cout << "-- serialization" << std::endl;
	raw = response.buffer();
	check("status line", raw.compare(0, 17, "HTTP/1.1 200 OK\r\n") == 0);
	check("closes by default", contains(raw, "\r\nConnection: close\r\n"));
	check("empty body has length 0", contains(raw, "\r\nContent-Length: 0\r\n"));
	check("no type when there is none", !contains(raw, "Content-Type"));

	response.setStatus(404);
	response.setBody("hello", "text/html");
	response.setClose(false);
	raw = response.buffer();
	check("setStatus changes the status line",
		raw.compare(0, 24, "HTTP/1.1 404 Not Found\r\n") == 0);
	check("headers in nginx's order", headerNames(raw)
		== "Server,Date,Content-Type,Content-Length,Connection");
	check("Server", contains(raw, "\r\nServer: webserv\r\n"));
	check("Date in HTTP format", hasHttpDate(raw));
	check("Content-Length is the body size", contains(raw, "\r\nContent-Length: 5\r\n"));
	check("keep-alive", contains(raw, "\r\nConnection: keep-alive\r\n"));
	check("body after the blank line", bodyOf(raw) == "hello");

	response.setBody(std::string("a\0b", 3), "application/octet-stream");
	check("binary body kept whole", bodyOf(response.buffer()) == std::string("a\0b", 3));
}

static void	testHeaders(void)
{
	HttpResponse	response(200);
	std::string		raw;

	std::cout << "-- extra headers" << std::endl;
	response.setBody("hi", "text/plain");
	response.addHeader("content-TYPE", "text/css");
	response.addHeader("Content-Length", "999");
	response.addHeader("CONNECTION", "upgrade");
	response.addHeader("Transfer-Encoding", "chunked");
	response.addHeader("Server", "other");
	response.addHeader("date", "yesterday");
	response.addHeader("Set-Cookie", "a=1");
	response.addHeader("Set-Cookie", "b=2");
	raw = response.buffer();
	check("Content-Type replaces the body type",
		contains(raw, "\r\nContent-Type: text/css\r\n") && !contains(raw, "text/plain"));
	check("headers written by buffer() are ignored", headerNames(raw)
		== "Server,Date,Content-Type,Content-Length,Connection,Set-Cookie,Set-Cookie");
	check("with their own values", !contains(raw, "999") && !contains(raw, "upgrade")
		&& !contains(raw, "chunked") && !contains(raw, "other")
		&& !contains(raw, "yesterday"));
	check("repeated header kept", count(raw, "Set-Cookie: ") == 2);

	response.addHeader("Location", "/x\r\nInjected: yes");
	response.addHeader("X-Bad\nInjected", "yes");
	response.addHeader("", "nameless");
	raw = response.buffer();
	check("CR/LF cannot add a header",
		!contains(raw, "Injected") && !contains(raw, "Location"));
	check("empty name dropped", !contains(raw, "nameless"));
}

static void	testNoBody(void)
{
	HttpResponse	head(405);
	HttpResponse	deleted(204);
	std::string		raw;

	std::cout << "-- responses without a body" << std::endl;
	head.setBody("0123456789", "text/html");
	head.setHeadOnly(true);
	raw = head.buffer();
	check("HEAD keeps Content-Length", contains(raw, "\r\nContent-Length: 10\r\n"));
	check("HEAD sends no body", bodyOf(raw).empty());

	deleted.setBody("ignored", "text/plain");
	raw = deleted.buffer();
	check("204 has no Content-Length or Content-Type",
		!contains(raw, "Content-Length") && !contains(raw, "Content-Type"));
	check("204 sends no body", bodyOf(raw).empty());
}

static void	testReadFile(const std::string &dir)
{
	std::string	data(10000, 'x');
	std::string	content = "untouched";

	std::cout << "-- readFile" << std::endl;
	writeFile(dir + "/big", data);
	check("a file larger than one chunk",
		readFile(dir + "/big", content) == 0 && content == data);
	writeFile(dir + "/empty", "");
	check("an empty file", readFile(dir + "/empty", content) == 0 && content.empty());
	content = "untouched";
	check("missing file: 404", readFile(dir + "/missing", content) == 404);
	check("empty path: 404", readFile("", content) == 404);
	check("file used as a directory: 404", readFile(dir + "/big/x", content) == 404);
	check("a directory: 403", readFile(dir, content) == 403);
	check("content untouched on failure", content == "untouched");
	writeFile(dir + "/locked", "secret");
	chmod((dir + "/locked").c_str(), 0);
	if (geteuid() != 0)		// root may read anything
		check("no permission: 403", readFile(dir + "/locked", content) == 403);
	std::remove((dir + "/big").c_str());
	std::remove((dir + "/empty").c_str());
	std::remove((dir + "/locked").c_str());
}

static void	testErrorPages(const std::string &dir)
{
	ServerConfig	server;
	std::string		raw;

	std::cout << "-- error pages" << std::endl;
	writeFile(dir + "/404.html", "<p>custom</p>\n");
	server.errorPages[404] = dir + "/404.html";
	server.errorPages[500] = dir + "/missing.html";

	raw = errorResponse(404, &server).buffer();
	check("configured page is the body", bodyOf(raw) == "<p>custom</p>\n");
	check("as text/html", contains(raw, "\r\nContent-Type: text/html\r\n"));
	check("with the error status", contains(raw, "HTTP/1.1 404 Not Found\r\n"));

	raw = errorResponse(500, &server).buffer();
	check("unreadable page keeps the status",
		contains(raw, "HTTP/1.1 500 Internal Server Error\r\n"));
	check("and gets the generated page",
		contains(bodyOf(raw), "<h1>500 Internal Server Error</h1>"));

	raw = errorResponse(403, &server).buffer();
	check("code without error_page: generated page",
		contains(bodyOf(raw), "<title>403 Forbidden</title>"));
	check("no server: generated page",
		contains(bodyOf(errorResponse(404, NULL).buffer()), "<h1>404 Not Found</h1>"));

	HttpResponse	moved = errorResponse(301, NULL);
	moved.addHeader("Location", "/");
	check("headers can still be added",
		contains(moved.buffer(), "\r\nLocation: /\r\n"));
	std::remove((dir + "/404.html").c_str());
}

int	main(void)
{
	std::ostringstream	dir;

	dir << "/tmp/webserv_response." << getpid();
	if (mkdir(dir.str().c_str(), 0700) != 0)
	{
		std::cout << "KO   cannot create " << dir.str() << std::endl;
		return (1);
	}
	testStatus();
	testSerialization();
	testHeaders();
	testNoBody();
	testReadFile(dir.str());
	testErrorPages(dir.str());
	std::remove(dir.str().c_str());		// empty by now: remove() takes folders too
	std::cout << "unit passed: " << g_passed << "   failed: " << g_failed
		<< std::endl;
	return (g_failed == 0 ? 0 : 1);
}
