#include "config/LocationConfig.hpp"
#include "config/ServerConfig.hpp"
#include "http/Delete.hpp"
#include "http/Route.hpp"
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

static bool	exists(const std::string &path)
{
	struct stat	info;

	return (stat(path.c_str(), &info) == 0);
}

static void	writeFile(const std::string &path, const std::string &content)
{
	std::ofstream	out(path.c_str(), std::ios::out | std::ios::binary);

	out << content;
}

// DELETE target on location "/" whose root is dir: routing as findRoute() does it
static std::string	del(const std::string &dir, const std::string &target)
{
	ServerConfig	server;
	LocationConfig	location;
	Route			route;

	location.path = "/";
	location.root = dir;
	route.server = &server;
	route.location = &location;
	if (!normalizeTarget(target, route.path, route.query))
		return ("bad target");
	if (!dir.empty())
		route.file = location.resolvePath(route.path);
	return (deleteFile(route).buffer());
}

static void	testFiles(const std::string &dir)
{
	std::string	raw;

	std::cout << "-- regular files" << std::endl;
	raw = del(dir, "/a.txt");
	check("a file: 204", hasStatus(raw, "204 "));
	check("and it is gone", !exists(dir + "/a.txt"));
	check("204 has no body and no Content-Length",
		raw.size() >= 4 && raw.compare(raw.size() - 4, 4, "\r\n\r\n") == 0
		&& !contains(raw, "Content-Length"));
	check("the same file again: 404", hasStatus(del(dir, "/a.txt"), "404 "));
	check("never there: 404", hasStatus(del(dir, "/missing.txt"), "404 "));
	check("in a sub-folder: 204", hasStatus(del(dir, "/sub/b.txt"), "204 ")
		&& !exists(dir + "/sub/b.txt"));
	check("percent-encoded name: 204", hasStatus(del(dir, "/my%20file.txt"), "204 ")
		&& !exists(dir + "/my file.txt"));
	check("query ignored: 204", hasStatus(del(dir, "/q.txt?x=1"), "204 ")
		&& !exists(dir + "/q.txt"));
	check("a file used as a folder: 404", hasStatus(del(dir, "/keep.txt/"), "404 ")
		&& exists(dir + "/keep.txt"));
	check("a path through a file: 404", hasStatus(del(dir, "/keep.txt/x"), "404 "));
	check("location without root: 404", hasStatus(del("", "/keep.txt"), "404 "));
}

static void	testDirectories(const std::string &dir)
{
	std::cout << "-- directories" << std::endl;
	check("a folder: 403", hasStatus(del(dir, "/sub/"), "403 ")
		&& exists(dir + "/sub"));
	check("a folder without slash: 403", hasStatus(del(dir, "/sub"), "403 "));
	check("the root itself: 403", hasStatus(del(dir, "/"), "403 ") && exists(dir));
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
	check("read-only folder: 403", hasStatus(del(dir, "/locked/c.txt"), "403 ")
		&& exists(dir + "/locked/c.txt"));
	check("unreadable file in a writable folder: 204 (the folder decides)",
		hasStatus(del(dir, "/secret.txt"), "204 ") && !exists(dir + "/secret.txt"));
}

int	main(void)
{
	char		tmpl[] = "/tmp/webserv_delete.XXXXXX";
	std::string	dir;

	if (mkdtemp(tmpl) == NULL)
	{
		std::cout << "KO   mkdtemp" << std::endl;
		return (1);
	}
	dir = tmpl;
	mkdir((dir + "/sub").c_str(), 0755);
	mkdir((dir + "/locked").c_str(), 0755);
	writeFile(dir + "/a.txt", "a\n");
	writeFile(dir + "/my file.txt", "spaces\n");
	writeFile(dir + "/q.txt", "q\n");
	writeFile(dir + "/keep.txt", "keep\n");
	writeFile(dir + "/secret.txt", "secret\n");
	writeFile(dir + "/sub/b.txt", "b\n");
	writeFile(dir + "/locked/c.txt", "c\n");
	chmod((dir + "/secret.txt").c_str(), 0);
	chmod((dir + "/locked").c_str(), 0555);

	testFiles(dir);
	testDirectories(dir);
	testPermissions(dir);

	chmod((dir + "/locked").c_str(), 0755);
	std::remove((dir + "/locked/c.txt").c_str());
	std::remove((dir + "/secret.txt").c_str());	// left there when run as root
	std::remove((dir + "/keep.txt").c_str());
	std::remove((dir + "/locked").c_str());
	std::remove((dir + "/sub").c_str());
	std::remove(dir.c_str());
	check("temp folder cleaned up", !exists(dir));
	std::cout << "unit passed: " << g_passed << " failed: " << g_failed << std::endl;
	return (g_failed == 0 ? 0 : 1);
}
