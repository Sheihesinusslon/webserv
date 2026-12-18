#include "http/HttpUtils.hpp"

#include <cctype>

std::string	toLower(std::string s)
{
	for (size_t i = 0; i < s.size(); i++)
		s[i] = std::tolower(static_cast<unsigned char>(s[i]));
	return (s);
}

std::string	trim(const std::string &s)
{
	size_t	begin = s.find_first_not_of(" \t");
	if (begin == std::string::npos)
		return ("");
	return (s.substr(begin, s.find_last_not_of(" \t") - begin + 1));
}

int	hexValue(char c)
{
	if (c >= '0' && c <= '9')
		return (c - '0');
	if (c >= 'a' && c <= 'f')
		return (c - 'a' + 10);
	if (c >= 'A' && c <= 'F')
		return (c - 'A' + 10);
	return (-1);
}
