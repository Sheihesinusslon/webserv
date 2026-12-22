#include "config/LocationConfig.hpp"
#include "config/ServerConfig.hpp"
#include "http/Route.hpp"
#include "http/StaticFile.hpp"
#include "http/Uri.hpp"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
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

static bool	hasStatus(const std::string &raw, const std::string &status)
{
	return (raw.compare(0, 9 + status.size(), "HTTP/1.1 " + status) == 0);
}

static std::string	bodyOf(const std::string &raw)
{
	size_t	end = raw.find("\r\n\r\n");

	return (end == std::string::npos ? "" : raw.substr(end + 4));
}

static void	writeFile(const std::string &path, const std::string &content)
{
	std::ofstream	out(path.c_str(), std::ios::out | std::ios::binary);

	out << content;
}

// GET target on location "/" whose root is dir: routing as findRoute() does it
static std::string	get(const std::string &dir, const std::string &target,
						bool autoindex = false)
{
	ServerConfig	server;
	LocationConfig	location;
	Route			route;

	location.path = "/";
	location.root = dir;
	location.index = "index.html";
	location.autoindex = autoindex;
	route.server = &server;
	route.location = &location;
	if (!normalizeTarget(target, route.path, route.query))
		return ("bad target");
	if (!dir.empty())
		route.file = location.resolvePath(route.path);
	return (serveStatic(route).buffer());
}

static void	testMimeTypes(void)
{
	std::cout << "-- Content-Type from the extension" << std::endl;
	check(".html", mimeType("www/site/index.html") == "text/html");
	check(".css", mimeType("www/site/style.css") == "text/css");
	check(".svg, upper case", mimeType("logo.SVG") == "image/svg+xml");
	check(".jpeg", mimeType("a/photo.jpeg") == "image/jpeg");
	check(".txt", mimeType("one.txt") == "text/plain");
	check("unknown extension", mimeType("data.xyz") == "application/octet-stream");
	check("no extension", mimeType("README") == "application/octet-stream");
	check("dot only in a folder name", mimeType("v1.2/README") == "application/octet-stream");
	check("hidden file", mimeType("dir/.bashrc") == "application/octet-stream");
	check("last extension counts", mimeType("a.tar.gz") == "application/octet-stream");
	check("trailing dot", mimeType("file.") == "application/octet-stream");
}

static void	testEncodePath(void)
{
	std::cout << "-- encodePath, for Location" << std::endl;
	check("plain path unchanged", encodePath("/a/b-c_d.e~f/") == "/a/b-c_d.e~f/");
	check("space", encodePath("/my photos/") == "/my%20photos/");
	check("percent sign", encodePath("/100%/") == "/100%25/");
	check("? and # are not path characters", encodePath("/a?b#c") == "/a%3Fb%23c");
	check("byte >= 0x80", encodePath("/caf\xc3\xa9") == "/caf%C3%A9");
	check("sub-delims kept", encodePath("/a+b=c&d") == "/a+b=c&d");
}

static void	testFiles(const std::string &dir)
{
	std::string	raw;

	std::cout << "-- files" << std::endl;
	raw = get(dir, "/style.css");
	check("file: 200", hasStatus(raw, "200 "));
	check("with Content-Type text/css", contains(raw, "\r\nContent-Type: text/css\r\n"));
	check("with the file as body", bodyOf(raw) == "body { color: red; }\n");
	raw = get(dir, "/bin.dat");
	check("binary file: every byte, NUL included",
		bodyOf(raw) == std::string("a\0b\xff", 4)
		&& contains(raw, "\r\nContent-Length: 4\r\n"));
	check("missing file: 404", hasStatus(get(dir, "/nope.txt"), "404 "));
	check("missing folder on the way: 404", hasStatus(get(dir, "/no/such/file"), "404 "));
	check("file used as a folder: 404", hasStatus(get(dir, "/style.css/"), "404 "));
	check("percent-encoded name", hasStatus(get(dir, "/my%20file.txt"), "200 "));
	check("no root: 404", hasStatus(get("", "/style.css"), "404 "));
}

static void	testDirectories(const std::string &dir)
{
	std::string	raw;

	std::cout << "-- directories" << std::endl;
	raw = get(dir, "/");
	check("/ serves index.html", hasStatus(raw, "200 ") && bodyOf(raw) == "home\n");
	check("as text/html", contains(raw, "\r\nContent-Type: text/html\r\n"));
	raw = get(dir, "/docs/");
	check("index in a subfolder", hasStatus(raw, "200 ") && bodyOf(raw) == "docs\n");
	raw = get(dir, "/docs");
	check("no trailing slash: 301", hasStatus(raw, "301 "));
	check("to the slashed URL", contains(raw, "\r\nLocation: /docs/\r\n"));
	raw = get(dir, "/docs?page=2");
	check("query kept", contains(raw, "\r\nLocation: /docs/?page=2\r\n"));
	raw = get(dir, "/my%20photos");
	check("Location is encoded", contains(raw, "\r\nLocation: /my%20photos/\r\n"));
	check("no index, autoindex off: 403", hasStatus(get(dir, "/gallery/"), "403 "));
	check("an index that is a folder is not served",
		hasStatus(get(dir, "/odd/"), "403 "));
}

// Permissions do not stop root: these run as a normal user only (CI does).
static void	testPermissions(const std::string &dir)
{
	std::cout << "-- permissions" << std::endl;
	if (geteuid() == 0)
	{
		std::cout << "(skipped: running as root)" << std::endl;
		return ;
	}
	check("unreadable file: 403", hasStatus(get(dir, "/locked.txt"), "403 "));
	check("unreadable index: 403", hasStatus(get(dir, "/private/"), "403 "));
}

int	main(void)
{
	char		tmpl[] = "/tmp/webserv_static.XXXXXX";
	std::string	dir;

	if (mkdtemp(tmpl) == NULL)
	{
		std::cout << "KO   mkdtemp" << std::endl;
		return (1);
	}
	dir = tmpl;
	mkdir((dir + "/docs").c_str(), 0755);
	mkdir((dir + "/gallery").c_str(), 0755);
	mkdir((dir + "/my photos").c_str(), 0755);
	mkdir((dir + "/private").c_str(), 0755);
	mkdir((dir + "/odd").c_str(), 0755);
	mkdir((dir + "/odd/index.html").c_str(), 0755);
	writeFile(dir + "/index.html", "home\n");
	writeFile(dir + "/style.css", "body { color: red; }\n");
	writeFile(dir + "/bin.dat", std::string("a\0b\xff", 4));
	writeFile(dir + "/my file.txt", "spaces\n");
	writeFile(dir + "/docs/index.html", "docs\n");
	writeFile(dir + "/gallery/one.txt", "one\n");
	writeFile(dir + "/locked.txt", "secret\n");
	writeFile(dir + "/private/index.html", "secret\n");
	chmod((dir + "/locked.txt").c_str(), 0);
	chmod((dir + "/private/index.html").c_str(), 0);

	testMimeTypes();
	testEncodePath();
	testFiles(dir);
	testDirectories(dir);
	testPermissions(dir);

	std::system(("rm -rf '" + dir + "'").c_str());
	std::cout << "unit passed: " << g_passed << " failed: " << g_failed << std::endl;
	return (g_failed == 0 ? 0 : 1);
}
