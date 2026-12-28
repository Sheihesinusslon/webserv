#include "http/Upload.hpp"
#include "http/ErrorPage.hpp"
#include "http/HttpUtils.hpp"

#include <cctype>
#include <cstdio>
#include <ctime>
#include <fcntl.h>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

#define MAX_FILE_NAME 255	// NAME_MAX on Linux and macOS
#define MAX_RENAMES 1000	// "a.txt" taken: "a-1.txt" .. "a-1000.txt", then 409
#define MAX_BOUNDARY 70		// RFC 2046

struct UploadFile
{
	UploadFile(const std::string &n, size_t s, size_t l) : name(n), start(s), length(l) {}

	std::string	name;
	size_t		start;
	size_t		length;
};

// "multipart/form-data; boundary=x" -> "multipart/form-data"
static std::string	mediaType(const std::string &contentType)
{
	return (toLower(trim(contentType.substr(0, contentType.find(';')))));
}

// ("multipart/form-data; boundary=x", "boundary")         -> "x"
// ("form-data; name=\"f\"; filename=\"a;b.txt\"", "filename") -> "a;b.txt"
// ("form-data; filename=\"C:\x\a.txt\"", "filename")         -> "C:\x\a.txt"
static bool	headerParam(const std::string &value, const std::string &name,
				std::string &out)
{
	size_t	i = value.find(';');

	while (i != std::string::npos)
	{
		size_t	eq = value.find_first_of("=;", i + 1);
		if (eq == std::string::npos || value[eq] == ';')
		{
			i = eq;
			continue ;
		}
		std::string	key = toLower(trim(value.substr(i + 1, eq - i - 1)));
		std::string	found;
		i = eq + 1;
		while (i < value.size() && (value[i] == ' ' || value[i] == '\t'))
			i++;
		if (i < value.size() && value[i] == '"')
		{
			size_t	close = value.find('"', i + 1);
			found = value.substr(i + 1, close == std::string::npos
					? std::string::npos : close - i - 1);
			i = (close == std::string::npos ? close : value.find(';', close));
		}
		else
		{
			size_t	end = value.find(';', i);
			found = trim(value.substr(i, end == std::string::npos
					? std::string::npos : end - i));
			i = end;
		}
		if (key == name)
		{
			out = found;
			return (true);
		}
	}
	return (false);
}

// "C:\docs\a.txt" or "../../a.txt" -> "a.txt"
static std::string	baseName(const std::string &path)
{
	size_t	slash = path.find_last_of("/\\");

	return (slash == std::string::npos ? path : path.substr(slash + 1));
}

// "Content-Disposition: form-data; name=\"f\"; filename=\"a.txt\"\r\n" -> "a.txt"
// no filename (a plain field), or filename="" (no file chosen)     -> false
static bool	partFileName(const std::string &headers, std::string &name)
{
	size_t	start = 0;

	while (start < headers.size())
	{
		size_t	end = headers.find("\r\n", start);
		if (end == std::string::npos)
			end = headers.size();
		std::string	line = headers.substr(start, end - start);
		size_t		colon = line.find(':');
		std::string	filename;
		if (colon != std::string::npos
			&& toLower(trim(line.substr(0, colon))) == "content-disposition"
			&& headerParam(line.substr(colon + 1), "filename", filename))
		{
			name = baseName(filename);
			return (!name.empty());
		}
		start = end + 2;
	}
	return (false);
}

/*
**   --x\r\n
**   Content-Disposition: form-data; name="f"; filename="a.txt"\r\n
**   \r\n
**   hello\r\n
**   --x--\r\n              -> { "a.txt", offset of "hello", 5 }
**
*/
static bool	parseMultipart(const std::string &body, const std::string &boundary,
				std::vector<UploadFile> &files)
{
	const std::string	delimiter = "--" + boundary;
	const std::string	next = "\r\n" + delimiter;
	size_t				pos;

	if (body.compare(0, delimiter.size(), delimiter) == 0)
		pos = 0;
	else if ((pos = body.find(next)) != std::string::npos)
		pos += 2;					// a preamble before the first part is ignored
	else
		return (false);
	while (true)
	{
		pos += delimiter.size();
		if (body.compare(pos, 2, "--") == 0)
			return (true);			// what follows the last delimiter is ignored
		while (pos < body.size() && (body[pos] == ' ' || body[pos] == '\t'))
			pos++;
		if (body.compare(pos, 2, "\r\n") != 0)
			return (false);
		size_t	headersEnd = body.find("\r\n\r\n", pos);
		size_t	end = body.find(next, pos);
		if (headersEnd == std::string::npos || end == std::string::npos
			|| headersEnd + 4 > end)
			return (false);
		std::string	name;
		if (partFileName(body.substr(pos + 2, headersEnd - pos), name))
			files.push_back(UploadFile(name, headersEnd + 4, end - headersEnd - 4));
		pos = end + 2;
	}
}

// /uploads/a.txt -> "a.txt"
// /uploads        -> "upload-1797509162"
// /uploads/sub/a  -> 403 (the store is flat)
static int	nameFromUrl(const Route &route, std::string &name)
{
	const std::string	&prefix = route.location->path;
	std::string			rest;

	if (route.path.size() > prefix.size())
		rest = route.path.substr(prefix.size());
	if (!rest.empty() && rest[0] == '/')
		rest.erase(0, 1);
	if (rest.find('/') != std::string::npos)
		return (403);
	if (rest.empty())
	{
		std::ostringstream	generated;
		generated << "upload-" << std::time(NULL);
		rest = generated.str();
	}
	name = rest;
	return (0);
}

// "a b.txt" -> true
// ".htaccess", "..", "a/b", "a\tb", 256 bytes -> false
static bool	safeName(const std::string &name)
{
	if (name.empty() || name[0] == '.' || name.size() > MAX_FILE_NAME)
		return (false);
	for (size_t i = 0; i < name.size(); i++)
	{
		unsigned char	c = name[i];
		if (c < 0x20 || c == 0x7F || c == '/' || c == '\\')
			return (false);
	}
	return (true);
}

// multipart -> one entry per file part, any other body -> one entry named by
// the URL. Nothing is written yet. 0, 400 or 403.
static int	collectFiles(const HttpRequest &request, const Route &route,
				std::vector<UploadFile> &files)
{
	const std::string	&contentType = request.header("content-type");
	std::string			boundary;
	std::string			name;

	if (mediaType(contentType) == "multipart/form-data")
	{
		if (!headerParam(contentType, "boundary", boundary) || boundary.empty()
			|| boundary.size() > MAX_BOUNDARY
			|| !parseMultipart(request.body(), boundary, files) || files.empty())
			return (400);
	}
	else
	{
		int	status = nameFromUrl(route, name);
		if (status != 0)
			return (status);
		files.push_back(UploadFile(name, 0, request.body().size()));
	}
	for (size_t i = 0; i < files.size(); i++)
		if (!safeName(files[i].name))
			return (400);
	return (0);
}

// "a.txt" -> "a-2.txt"
static std::string	withSuffix(const std::string &name, int n)
{
	std::ostringstream	out;
	size_t				dot = name.rfind('.');

	if (dot == std::string::npos)
		dot = name.size();
	out << name.substr(0, dot) << "-" << n << name.substr(dot);
	return (out.str());
}

// "a.txt" free  -> writes a.txt,   saved = "a.txt"
// "a.txt" taken -> writes a-1.txt, saved = "a-1.txt" (O_EXCL: never overwrites)
static int	createFile(const std::string &dir, const std::string &name,
				const char *data, size_t size, std::string &saved)
{
	struct stat	info;
	std::string	path;
	int			fd = -1;
	size_t		done = 0;

	for (int n = 0; n <= MAX_RENAMES && fd < 0; n++)
	{
		saved = (n == 0 ? name : withSuffix(name, n));
		path = dir + "/" + saved;
		fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0644);
		if (fd < 0 && stat(path.c_str(), &info) != 0)
			return (500);			// not a taken name: the store itself fails
	}
	if (fd < 0)
		return (409);
	while (done < size)
	{
		ssize_t	written = write(fd, data + done, size - done);
		if (written <= 0)
			break ;
		done += written;
	}
	if (close(fd) != 0 || done < size)
	{
		std::remove(path.c_str());	// no half-written file
		return (500);
	}
	return (0);
}

// store all or nothing
static int	storeAll(const std::string &body, const std::string &dir,
				std::vector<UploadFile> &files)
{
	for (size_t i = 0; i < files.size(); i++)
	{
		std::string	saved;
		int			status = createFile(dir, files[i].name,
						body.data() + files[i].start, files[i].length, saved);
		if (status != 0)
		{
			while (i-- > 0)
				std::remove((dir + "/" + files[i].name).c_str());
			return (status);
		}
		files[i].name = saved;
	}
	return (0);
}

static bool	isWritableDir(const std::string &dir)
{
	struct stat	info;

	return (stat(dir.c_str(), &info) == 0 && S_ISDIR(info.st_mode)
		&& access(dir.c_str(), W_OK | X_OK) == 0);
}

// "two words.txt" -> "two%20words.txt"
static std::string	urlEncode(const std::string &name)
{
	static const char	hex[] = "0123456789ABCDEF";
	std::string			out;

	for (size_t i = 0; i < name.size(); i++)
	{
		unsigned char	c = name[i];
		if (std::isalnum(c) || c == '-' || c == '.' || c == '_' || c == '~')
			out += c;
		else
		{
			out += '%';
			out += hex[c >> 4];
			out += hex[c & 15];
		}
	}
	return (out);
}

// "a.txt" -> "/uploads/a.txt" when GET finds it there (root = upload_store)
// "a.txt" -> ""                when root is elsewhere: no URL leads to it
static std::string	urlOf(const Route &route, const std::string &dir,
						const std::string &name)
{
	std::string	prefix = route.location->path;
	std::string	served;
	struct stat	a;
	struct stat	b;

	if (!prefix.empty() && prefix[prefix.size() - 1] == '/')
		prefix.erase(prefix.size() - 1);
	served = route.location->resolvePath(prefix + "/" + name);
	if (served.empty() || stat(served.c_str(), &a) != 0
		|| stat((dir + "/" + name).c_str(), &b) != 0
		|| a.st_dev != b.st_dev || a.st_ino != b.st_ino)
		return ("");
	return (prefix + "/" + urlEncode(name));
}

HttpResponse	storeUpload(const HttpRequest &request, const Route &route)
{
	const std::string		&dir = route.location->uploadStore;
	std::vector<UploadFile>	files;
	int						status;

	if (!route.location->uploadsAllowed())
		return (errorResponse(403, route.server));
	if (!isWritableDir(dir))
		return (errorResponse(500, route.server));	// -t warns about it at load
	status = collectFiles(request, route, files);
	if (status == 0)
		status = storeAll(request.body(), dir, files);
	if (status != 0)
		return (errorResponse(status, route.server));

	HttpResponse	response(201);
	std::string		text;
	for (size_t i = 0; i < files.size(); i++)
	{
		std::string	url = urlOf(route, dir, files[i].name);
		if (i == 0 && !url.empty())
			response.addHeader("Location", url);
		text += "created " + (url.empty() ? files[i].name : url) + "\n";
	}
	response.setBody(text, "text/plain");
	return (response);
}
