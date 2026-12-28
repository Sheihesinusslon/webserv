#include "http/StaticFile.hpp"
#include "http/Autoindex.hpp"
#include "http/ErrorPage.hpp"
#include "http/FileUtils.hpp"
#include "http/HttpUtils.hpp"
#include "http/Uri.hpp"

#include <sys/stat.h>

struct MimeEntry
{
	const char	*extension;
	const char	*type;
};

static const MimeEntry	g_mimeTypes[] = {
	{"html", "text/html"},
	{"htm", "text/html"},
	{"css", "text/css"},
	{"js", "text/javascript"},
	{"txt", "text/plain"},
	{"csv", "text/csv"},
	{"xml", "application/xml"},
	{"json", "application/json"},
	{"pdf", "application/pdf"},
	{"zip", "application/zip"},
	{"svg", "image/svg+xml"},
	{"png", "image/png"},
	{"jpg", "image/jpeg"},
	{"jpeg", "image/jpeg"},
	{"gif", "image/gif"},
	{"ico", "image/x-icon"},
	{"webp", "image/webp"},
	{"mp3", "audio/mpeg"},
	{"mp4", "video/mp4"},
	{"woff", "font/woff"},
	{"woff2", "font/woff2"}
};

std::string	mimeType(const std::string &path)
{
	size_t	slash = path.rfind('/');
	size_t	start = (slash == std::string::npos) ? 0 : slash + 1;
	size_t	dot = path.rfind('.');

	// the dot must be in the file name, and not its first character
	// (".bashrc" has no extension, "v1.2/README" neither)
	if (dot == std::string::npos || dot <= start)
		return ("application/octet-stream");
	std::string	extension = toLower(path.substr(dot + 1));
	for (size_t i = 0; i < sizeof(g_mimeTypes) / sizeof(g_mimeTypes[0]); i++)
	{
		if (extension == g_mimeTypes[i].extension)
			return (g_mimeTypes[i].type);
	}
	return ("application/octet-stream");
}

static bool	isDirectory(const std::string &path)
{
	struct stat	info;

	return (stat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode));
}

static bool	endsWithSlash(const std::string &path)
{
	return (!path.empty() && path[path.size() - 1] == '/');
}

// 200 with the file, or the error readFile() reports: 404, 403, 500
static HttpResponse	fileResponse(const std::string &file,
						const ServerConfig *server)
{
	std::string	body;
	int			status = readFile(file, body);

	if (status != 0)
		return (errorResponse(status, server));
	HttpResponse	response(200);
	response.setBody(body, mimeType(file));
	return (response);
}

// "/gallery" names a directory: send the browser to "/gallery/", or the
// relative links inside it would resolve against "/". Query kept.
static HttpResponse	addSlash(const Route &route)
{
	HttpResponse	response = errorResponse(301, route.server);
	std::string		target = encodePath(route.path + "/");

	if (!route.query.empty())
		target += "?" + route.query;
	response.addHeader("Location", target);
	return (response);
}

static HttpResponse	directory(const Route &route)
{
	if (!endsWithSlash(route.path))
		return (addSlash(route));
	if (!route.location->index.empty())
	{
		std::string	index = route.file + "/" + route.location->index;
		int			status = checkFile(index);

		if (status == 0)
			return (fileResponse(index, route.server));
		if (status != 404)					// there, but not readable
			return (errorResponse(status, route.server));
	}
	if (route.location->autoindex)
		return (directoryListing(route));
	// nginx says 403 here; the 42 tester expects 404 (GET /directory/Yeah)
	return (errorResponse(404, route.server));
}

HttpResponse	serveStatic(const Route &route)
{
	if (route.file.empty())					// location without root: no files
		return (errorResponse(404, route.server));
	if (isDirectory(route.file))
		return (directory(route));
	// resolvePath() drops the trailing slash: the URL still has it
	if (endsWithSlash(route.path))			// "/style.css/"
		return (errorResponse(404, route.server));
	return (fileResponse(route.file, route.server));
}
