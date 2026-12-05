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
