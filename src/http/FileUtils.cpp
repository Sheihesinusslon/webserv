#include "http/FileUtils.hpp"

#include <cerrno>
#include <fstream>
#include <sys/stat.h>
#include <unistd.h>

int	checkFile(const std::string &path)
{
	struct stat	info;

	if (stat(path.c_str(), &info) != 0)
	{
		if (errno == ENOENT || errno == ENOTDIR)
			return (404);
		return (errno == EACCES ? 403 : 500);
	}
	// a directory is not a page, and opening a FIFO would block the server
	if (!S_ISREG(info.st_mode) || access(path.c_str(), R_OK) != 0)
		return (403);
	return (0);
}

int	readFile(const std::string &path, std::string &content)
{
	int	status = checkFile(path);

	if (status != 0)
		return (status);

	std::ifstream	file(path.c_str(), std::ios::in | std::ios::binary);
	if (!file)
		return (500);

	std::string	data;
	char		chunk[4096];
	while (file.read(chunk, sizeof(chunk)) || file.gcount() > 0)
		data.append(chunk, file.gcount());
	if (file.bad())
		return (500);
	content.swap(data);
	return (0);
}
