#include "http/Delete.hpp"
#include "http/ErrorPage.hpp"

#include <cerrno>
#include <cstdio>
#include <sys/stat.h>
#include <unistd.h>

// "www/uploads/a.txt" -> "www/uploads", "/a.txt" -> "/", "a.txt" -> "."
static std::string	parentDir(const std::string &path)
{
	size_t	slash = path.rfind('/');

	if (slash == std::string::npos)
		return (".");
	if (slash == 0)
		return ("/");
	return (path.substr(0, slash));
}

static bool	endsWithSlash(const std::string &path)
{
	return (!path.empty() && path[path.size() - 1] == '/');
}

// 0 when file is a regular file
// status: 404 (missing), 403 (not a regular file, read-only folder), 500.
static int	checkDeletable(const std::string &file)
{
	struct stat	info;

	if (stat(file.c_str(), &info) != 0)
	{
		if (errno == ENOENT || errno == ENOTDIR)
			return (404);
		return (errno == EACCES ? 403 : 500);
	}
	if (!S_ISREG(info.st_mode))
		return (403);
	// removing a name changes the folder that holds it: the folder's
	// permissions decide, not the file's
	if (access(parentDir(file).c_str(), W_OK | X_OK) != 0)
		return (403);
	return (0);
}

HttpResponse	deleteFile(const Route &route)
{
	int	status;

	if (route.file.empty())					// location without root: no files
		return (errorResponse(404, route.server));
	status = checkDeletable(route.file);
	// resolvePath() drops the trailing slash: the URL still has it
	if (status == 0 && endsWithSlash(route.path))	// "/a.txt/"
		status = 404;
	if (status != 0)
		return (errorResponse(status, route.server));
	if (std::remove(route.file.c_str()) != 0)
		return (errorResponse(500, route.server));
	return (HttpResponse(204));
}
