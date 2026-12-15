#ifndef HTTPUTILS_HPP
# define HTTPUTILS_HPP

# include <string>

// Lowercase copy: header names and many header values ignore case.
std::string	toLower(std::string s);

// Without leading and trailing spaces and tabs (HTTP optional whitespace).
std::string	trim(const std::string &s);

// '0'-'9', 'a'-'f', 'A'-'F' -> 0..15, anything else -> -1
int	hexValue(char c);

#endif
