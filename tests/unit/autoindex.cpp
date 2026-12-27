#include "config/LocationConfig.hpp"
#include "config/ServerConfig.hpp"
#include "http/Route.hpp"
#include "http/StaticFile.hpp"
#include "http/Uri.hpp"

#include <cstdlib>
#include <ctime>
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

// where needle starts in s, or npos
static size_t	at(const std::string &s, const std::string &needle)
{
	return (s.find(needle));
}

static size_t	count(const std::string &s, const std::string &needle)
{
	size_t	n = 0;

	for (size_t pos = s.find(needle); pos != std::string::npos;
		pos = s.find(needle, pos + 1))
		n++;
	return (n);
}

static void	writeFile(const std::string &path, const std::string &content)
{
	std::ofstream	out(path.c_str(), std::ios::out | std::ios::binary);

	out << content;
}

// The date column for path, as the listing writes it.
static std::string	dateOf(const std::string &path)
{
	struct stat	info;
	char		text[32];

	if (stat(path.c_str(), &info) != 0)
		return ("no such file");
	std::strftime(text, sizeof(text), "%d-%b-%Y %H:%M", std::gmtime(&info.st_mtime));
	return (text);
}

// GET target on location "/" rooted at dir, routed as findRoute() does it
static std::string	get(const std::string &dir, const std::string &target,
						bool autoindex = true)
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
	route.file = location.resolvePath(route.path);
	return (serveStatic(route).buffer());
}

static void	testPage(const std::string &dir)
{
	std::string	raw = get(dir, "/list/");
	std::string	body = bodyOf(raw);

	std::cout << "-- the listing" << std::endl;
	check("autoindex on, no index: 200", hasStatus(raw, "200 "));
	check("as text/html", contains(raw, "\r\nContent-Type: text/html\r\n"));
	check("title is the URL", contains(body, "<title>Index of /list/</title>"));
	check("heading too", contains(body, "<h1>Index of /list/</h1>"));
	check("never the path on disk", !contains(body, dir));
	check("parent link first",
		contains(body, "<pre><a href=\"../\">../</a>\r\n"));
	check("folder linked and shown with /",
		contains(body, "<a href=\"sub/\">sub/</a>"));
	check("file linked by its name",
		contains(body, "<a href=\"a.txt\">a.txt</a>"));
	check("hidden file not listed", !contains(body, ".secret"));
	check("only . and .. skipped, not a name with a dot inside",
		contains(body, ">v1.2.txt</a>"));
	check("page ends like nginx's", contains(body, "</pre><hr></body>\r\n</html>\r\n"));
}

static void	testOrder(const std::string &dir)
{
	std::string	body = bodyOf(get(dir, "/list/"));

	std::cout << "-- order: folders first, then by name, byte by byte" << std::endl;
	check("Adir/ before sub/", at(body, ">Adir/<") < at(body, ">sub/<"));
	check("sub/ before zdir/", at(body, ">sub/<") < at(body, ">zdir/<"));
	check("last folder before first file", at(body, ">zdir/<") < at(body, ">B.txt<"));
	check("B.txt before a.txt (upper case sorts first)",
		at(body, ">B.txt<") < at(body, ">a.txt<"));
	check("a.txt before b.txt", at(body, ">a.txt<") < at(body, ">b.txt<"));
}

static void	testColumns(const std::string &dir)
{
	std::string	body = bodyOf(get(dir, "/list/"));
	std::string	date = dateOf(dir + "/list/a.txt");

	std::cout << "-- columns" << std::endl;
	// "a.txt" is 5 characters: 45 spaces to column 50, then one more
	check("name padded to 50, then the date",
		contains(body, "<a href=\"a.txt\">a.txt</a>" + std::string(46, ' ') + date));
	check("size right-aligned in 20",
		contains(body, date + std::string(19, ' ') + "5\r\n"));
	check("folder size is -",
		contains(body, dateOf(dir + "/list/sub") + std::string(19, ' ') + "-\r\n"));
	check("long name: one space, no cut",
		contains(body, ">" + std::string(60, 'n') + ".txt</a> "));
}

static void	testEscaping(const std::string &dir)
{
	std::string	body = bodyOf(get(dir, "/list/"));
	std::string	raw;

	std::cout << "-- names are escaped" << std::endl;
	check("space: %20 in the link, as is in the text",
		contains(body, "<a href=\"my%20file.txt\">my file.txt</a>"));
	check("colon: %3A, not read as a scheme",
		contains(body, "<a href=\"a%3Ab.txt\">a:b.txt</a>"));
	check("quote cannot end the href",
		contains(body, "<a href=\"q%22x.txt\">q&quot;x.txt</a>"));
	check("ampersand", contains(body, "<a href=\"a%26b.txt\">a&amp;b.txt</a>"));
	check("a tag in a name is shown, not run",
		contains(body, ">&lt;img src=x onerror=alert(1)&gt;.txt</a>")
		&& !contains(body, "<img"));
	check("its link is encoded too",
		contains(body, "href=\"%3Cimg%20src%3Dx%20onerror%3Dalert%281%29%3E.txt\""));
	raw = get(dir, "/%3Cb%3E/");
	check("folder named <b>: title escaped",
		hasStatus(raw, "200 ")
		&& contains(bodyOf(raw), "<title>Index of /&lt;b&gt;/</title>")
		&& !contains(bodyOf(raw), "<b>"));
}

static void	testRules(const std::string &dir)
{
	std::string	raw;

	std::cout << "-- when there is a listing" << std::endl;
	raw = get(dir, "/empty/");
	check("empty folder: only ../", hasStatus(raw, "200 ")
		&& count(bodyOf(raw), "<a href=") == 1);
	raw = get(dir, "/home/");
	check("index wins over autoindex",
		hasStatus(raw, "200 ") && bodyOf(raw) == "home page\n");
	check("autoindex off: 404 (the 42 tester's /directory/Yeah)",
		hasStatus(get(dir, "/list/", false), "404 "));
	raw = get(dir, "/list");
	check("no trailing slash: 301 first, as before",
		hasStatus(raw, "301 ") && contains(raw, "\r\nLocation: /list/\r\n"));
	if (geteuid() == 0)
	{
		std::cout << "(permission check skipped: running as root)" << std::endl;
		return ;
	}
	// 0300: can be entered (the index check says 404), cannot be read
	check("folder that cannot be read: 403", hasStatus(get(dir, "/noread/"), "403 "));
}

int	main(void)
{
	char		tmpl[] = "/tmp/webserv_autoindex.XXXXXX";
	std::string	dir;

	if (mkdtemp(tmpl) == NULL)
	{
		std::cout << "KO   mkdtemp" << std::endl;
		return (1);
	}
	dir = tmpl;
	std::string	list = dir + "/list";
	mkdir(list.c_str(), 0755);
	mkdir((list + "/sub").c_str(), 0755);
	mkdir((list + "/Adir").c_str(), 0755);
	mkdir((list + "/zdir").c_str(), 0755);
	writeFile(list + "/a.txt", "hello");
	writeFile(list + "/b.txt", "b\n");
	writeFile(list + "/B.txt", "B\n");
	writeFile(list + "/v1.2.txt", "v\n");
	writeFile(list + "/.secret", "hidden\n");
	writeFile(list + "/my file.txt", "x\n");
	writeFile(list + "/a:b.txt", "x\n");
	writeFile(list + "/q\"x.txt", "x\n");
	writeFile(list + "/a&b.txt", "x\n");
	writeFile(list + "/<img src=x onerror=alert(1)>.txt", "x\n");
	writeFile(list + "/" + std::string(60, 'n') + ".txt", "x\n");
	mkdir((dir + "/<b>").c_str(), 0755);
	mkdir((dir + "/empty").c_str(), 0755);
	mkdir((dir + "/home").c_str(), 0755);
	writeFile(dir + "/home/index.html", "home page\n");
	writeFile(dir + "/home/other.txt", "x\n");
	mkdir((dir + "/noread").c_str(), 0300);

	testPage(dir);
	testOrder(dir);
	testColumns(dir);
	testEscaping(dir);
	testRules(dir);

	chmod((dir + "/noread").c_str(), 0755);
	std::system(("rm -rf '" + dir + "'").c_str());
	std::cout << "unit passed: " << g_passed << " failed: " << g_failed << std::endl;
	return (g_failed == 0 ? 0 : 1);
}
