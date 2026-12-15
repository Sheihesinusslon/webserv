#include "http/Uri.hpp"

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

// True when target cleans to the expected path and query.
static bool	cleans(const std::string &target, const std::string &path,
				const std::string &query)
{
	std::string	gotPath;
	std::string	gotQuery;

	return (normalizeTarget(target, gotPath, gotQuery)
		&& gotPath == path && gotQuery == query);
}

static bool	refused(const std::string &target)
{
	std::string	path;
	std::string	query;

	return (!normalizeTarget(target, path, query));
}

static void	testSplit(void)
{
	std::cout << "-- path and query" << std::endl;
	check("no query", cleans("/a/b", "/a/b", ""));
	check("query split off", cleans("/a?x=1", "/a", "x=1"));
	check("empty query", cleans("/a?", "/a", ""));
	check("only the first ? splits", cleans("/a?x=?y", "/a", "x=?y"));
	check("query left encoded", cleans("/a?n=%20%25", "/a", "n=%20%25"));
	check("query not checked", cleans("/a?%zz", "/a", "%zz"));
	check("dots in the query untouched", cleans("/a?p=../..", "/a", "p=../.."));
}

static void	testDecode(void)
{
	std::cout << "-- percent-decoding" << std::endl;
	check("%20 is a space", cleans("/a%20b.html", "/a b.html", ""));
	check("upper and lower case hex", cleans("/%41%6a", "/Aj", ""));
	check("%25 is a literal %", cleans("/100%25", "/100%", ""));
	check("%3F is part of the path", cleans("/a%3Fb", "/a?b", ""));
	check("%2F is a slash", cleans("/a%2Fb", "/a/b", ""));
	check("byte above 127 kept", cleans("/caf%C3%A9", "/caf\xC3\xA9", ""));
	check("lone % refused", refused("/a%"));
	check("one hex digit refused", refused("/a%4"));
	check("non-hex refused", refused("/a%G1"));
	check("%00 refused", refused("/a%00.html"));
	check("CR LF refused", refused("/a%0D%0Ab"));
	check("DEL refused", refused("/a%7F"));
}

static void	testDots(void)
{
	std::cout << "-- dot segments and slashes" << std::endl;
	check("root", cleans("/", "/", ""));
	check("single dot removed", cleans("/./a/./b", "/a/b", ""));
	check("dot-dot goes up", cleans("/a/../b", "/b", ""));
	check("example from the issue walkthrough",
		cleans("/cgi-bin/../cgi-bin/hello%20world.py?name=ana",
			"/cgi-bin/hello world.py", "name=ana"));
	check("repeated slashes merged", cleans("//a///b", "/a/b", ""));
	check("three dots is a name", cleans("/a/...", "/a/...", ""));
	check("dots inside a name kept", cleans("/a..b/.c", "/a..b/.c", ""));
}

static void	testTrailingSlash(void)
{
	std::cout << "-- trailing slash" << std::endl;
	check("kept", cleans("/a/", "/a/", ""));
	check("not added", cleans("/a", "/a", ""));
	check("ending in /. is a folder", cleans("/a/.", "/a/", ""));
	check("ending in /.. is a folder", cleans("/a/b/..", "/a/", ""));
	check("up to the root", cleans("/a/..", "/", ""));
	check("slash before the query kept", cleans("/a/?x", "/a/", "x"));
}

static void	testClimbing(void)
{
	std::cout << "-- climbing above the root" << std::endl;
	check("/..", refused("/.."));
	check("/../x", refused("/../x"));
	check("issue #10 example", refused("/uploads/../../etc/passwd"));
	check("hidden as %2e%2e", refused("/%2e%2e/etc/passwd"));
	check("hidden as %2E%2E%2F", refused("/a/..%2F..%2Fb"));
	check("one level up is fine", cleans("/uploads/../etc", "/etc", ""));
	check("path must start with /", refused("a/b"));
}

int	main(void)
{
	testSplit();
	testDecode();
	testDots();
	testTrailingSlash();
	testClimbing();
	std::cout << "unit passed: " << g_passed << "   failed: " << g_failed
		<< std::endl;
	return (g_failed == 0 ? 0 : 1);
}
