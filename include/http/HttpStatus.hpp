#ifndef HTTPSTATUS_HPP
# define HTTPSTATUS_HPP

# include <string>

// The text that follows the code on the status line (RFC 9110 names).
// An unlisted code gives "Unknown".
std::string	reasonPhrase(int code);

#endif
