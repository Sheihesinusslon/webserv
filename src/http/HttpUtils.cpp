#include "http/HttpUtils.hpp"

#include <cctype>

std::string	toLower(std::string s)
{
	for (size_t i = 0; i < s.size(); i++)
		s[i] = std::tolower(static_cast<unsigned char>(s[i]));
	return (s);
}
