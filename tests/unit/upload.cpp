#include "http/RequestHandler.hpp"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <sys/stat.h>

#define STORE "/tmp/webserv_unit_uploads"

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

static void	emptyStore(void)
{
	if (std::system("rm -rf " STORE " && mkdir -p " STORE) != 0)
		std::cout << "KO   cannot reset " STORE << std::endl;
}

static bool	exists(const std::string &name)
{
	struct stat	info;

	return (stat((std::string(STORE) + "/" + name).c_str(), &info) == 0);
}

static bool	storeEmpty(void)
{
	return (std::system("test -z \"$(ls -A " STORE ")\"") == 0);
}

static std::string	content(const std::string &name)
{
	std::ifstream		file((std::string(STORE) + "/" + name).c_str(),
							std::ios::in | std::ios::binary);
	std::ostringstream	out;

	out << file.rdbuf();
	return (out.str());
}

// Parse, body limit at HeadersDone, then handle(), as the event loop does.
static HandlerResult	post(const RequestHandler &handler, const std::string &path,
						const std::string &contentType, const std::string &body)
{
	std::ostringstream	raw;
	HttpRequest			request;
	Client				client;

	client.local = Listener("127.0.0.1", 8940);
	client.peer = Listener("127.0.0.1", 54321);
	raw << "POST " << path << " HTTP/1.1\r\nHost: upload.test\r\n";
	if (!contentType.empty())
		raw << "Content-Type: " << contentType << "\r\n";
	raw << "Content-Length: " << body.size() << "\r\n\r\n" << body;
	std::string	bytes = raw.str();
	if (request.feed(bytes.data(), bytes.size()) == HttpRequest::HeadersDone)
	{
		request.setMaxBodySize(handler.bodyLimit(request, client));
		request.feed(NULL, 0);
	}
	return (handler.handle(request, client));
}

static const std::string	FORM = "multipart/form-data; boundary=XyZ";

// One part of a FORM body. filename empty: a plain field.
static std::string	part(const std::string &name, const std::string &filename,
						const std::string &data)
{
	std::string	disposition = "form-data; name=\"" + name + "\"";

	if (!filename.empty())
		disposition += "; filename=\"" + filename + "\"";
	return ("--XyZ\r\nContent-Disposition: " + disposition
		+ "\r\nContent-Type: application/octet-stream\r\n\r\n" + data + "\r\n");
}

static void	testMultipart(const RequestHandler &handler)
{
	HandlerResult	result;
	std::string		binary("a\r\n--XyY\r\n\0b", 12);	// almost the boundary

	std::cout << "-- multipart/form-data" << std::endl;
	emptyStore();
	result = post(handler, "/up", FORM, part("f", "a.txt", "hello") + "--XyZ--\r\n");
	check("one file: 201", hasStatus(result, "201 "));
	check("stored with its bytes", content("a.txt") == "hello");
	check("Location points at it", contains(result.response, "\r\nLocation: /up/a.txt\r\n"));
	check("the body names it", contains(result.response, "created /up/a.txt\n"));

	result = post(handler, "/up", FORM, part("f", "a.txt", "again") + "--XyZ--\r\n");
	check("same name: not overwritten", content("a.txt") == "hello");
	check("stored as a-1.txt", content("a-1.txt") == "again");
	check("Location says so", contains(result.response, "\r\nLocation: /up/a-1.txt\r\n"));

	emptyStore();
	result = post(handler, "/up", FORM, "preamble\r\n" + part("note", "", "just text")
		+ part("f1", "one.bin", binary) + part("f2", "two words.txt", "")
		+ "--XyZ--\r\nepilogue");
	check("two files and a field: 201", hasStatus(result, "201 "));
	check("binary part kept exactly", content("one.bin") == binary);
	check("empty file stored", exists("two words.txt") && content("two words.txt").empty());
	check("plain field not stored", !exists("note"));
	check("space encoded in the URL", contains(result.response, "/up/two%20words.txt"));

	emptyStore();
	post(handler, "/up", "Multipart/Form-Data; charset=x; boundary=\"XyZ\"",
		part("f", "q.txt", "quoted") + "--XyZ--\r\n");
	check("quoted boundary, any case", content("q.txt") == "quoted");
}

static void	testNames(const RequestHandler &handler)
{
	std::cout << "-- file names stay in the store" << std::endl;
	emptyStore();
	check("../ dropped: 201", hasStatus(post(handler, "/up", FORM,
		part("f", "../../escape.txt", "x") + "--XyZ--\r\n"), "201 "));
	check("stored in the store", exists("escape.txt"));
	post(handler, "/up", FORM, part("f", "C:\\Users\\ana\\win.txt", "x") + "--XyZ--\r\n");
	check("Windows path dropped", exists("win.txt"));
	check("hidden name: 400", hasStatus(post(handler, "/up", FORM,
		part("f", ".htaccess", "x") + "--XyZ--\r\n"), "400 "));
	check("name '..': 400", hasStatus(post(handler, "/up", FORM,
		part("f", "..", "x") + "--XyZ--\r\n"), "400 "));
	check("control byte: 400", hasStatus(post(handler, "/up", FORM,
		part("f", "a\tb", "x") + "--XyZ--\r\n"), "400 "));
	check("name too long: 400", hasStatus(post(handler, "/up", FORM,
		part("f", std::string(256, 'n'), "x") + "--XyZ--\r\n"), "400 "));
	check("folder in the URL: 403",
		hasStatus(post(handler, "/up/sub/x.txt", "", "x"), "403 "));
}

static void	testRefused(const RequestHandler &handler)
{
	std::cout << "-- refused: nothing is written" << std::endl;
	emptyStore();
	check("no boundary: 400", hasStatus(post(handler, "/up", "multipart/form-data",
		part("f", "a.txt", "x") + "--XyZ--\r\n"), "400 "));
	check("no closing delimiter: 400", hasStatus(post(handler, "/up", FORM,
		part("f", "a.txt", "x")), "400 "));
	check("part without blank line: 400", hasStatus(post(handler, "/up", FORM,
		"--XyZ\r\nContent-Disposition: form-data; filename=\"a.txt\"\r\n--XyZ--\r\n"),
		"400 "));
	check("no file in the form: 400", hasStatus(post(handler, "/up", FORM,
		part("note", "", "x") + part("f", "", "") + "--XyZ--\r\n"), "400 "));
	check("store still empty", storeEmpty());
	check("no upload_store: 403", hasStatus(post(handler, "/closed/a", "", "x"), "403 "));
	check("store missing on disk: 500", hasStatus(post(handler, "/gone/a", "", "x"), "500 "));
}

static void	testRawBody(const RequestHandler &handler)
{
	HandlerResult	result;

	std::cout << "-- any other body is one file" << std::endl;
	emptyStore();
	result = post(handler, "/up/notes.txt", "text/plain", "raw body");
	check("named by the URL: 201", hasStatus(result, "201 "));
	check("stored as notes.txt", content("notes.txt") == "raw body");
	result = post(handler, "/up/", "", "anon");
	check("no name in the URL: 201", hasStatus(result, "201 "));
	check("gets upload-<time>", contains(result.response, "created /up/upload-"));
	result = post(handler, "/hidden/h.txt", "", "x");
	check("root is not the store: 201", hasStatus(result, "201 "));
	check("stored", exists("h.txt"));
	check("no Location then", !contains(result.response, "Location:"));
	check("body gives the name", contains(result.response, "created h.txt\n"));
}

int	main(void)
{
	Config	config;

	if (!config.load("tests/configs/valid/upload.conf"))
	{
		std::cout << "KO   upload.conf: " << config.error() << std::endl;
		return (1);
	}
	RequestHandler	handler(config);
	testMultipart(handler);
	testNames(handler);
	testRefused(handler);
	testRawBody(handler);
	std::system("rm -rf " STORE);
	std::cout << "unit passed: " << g_passed << "   failed: " << g_failed
		<< std::endl;
	return (g_failed == 0 ? 0 : 1);
}
