#ifndef FILEUTILS_HPP
# define FILEUTILS_HPP

# include <string>

/*
** Reads a whole regular file. Disk files only: the subject exempts them from
** poll(). Returns 0 and fills content on success. Otherwise content is left
** alone and the result is the HTTP status that fits: 404, 403 or 500.
*/
int	readFile(const std::string &path, std::string &content);

#endif
