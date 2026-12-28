#ifndef URI_HPP
# define URI_HPP

# include <string>

/*
** Splits a request target into path and query, then cleans the path:
** percent-decodes it, resolves "." and "..", and merges repeated slashes.
** Must run before any location matching (docs/HTTP_MODULE.md, "Routing rules").
**
**   "/a/../b%20c/?x=1"  ->  path "/b c/", query "x=1"
**
** Returns false (answer 400) for a bad %-escape, an escaped control byte
** (%00-%1F, %7F), or a ".." that would climb above "/". A trailing slash is
** kept: it tells a folder from a file. The query is left encoded, as CGI
** expects it (QUERY_STRING).
*/
bool	normalizeTarget(const std::string &target, std::string &path,
			std::string &query);

/*
** The way back, for a Location header: percent-encodes every byte that may
** not appear in a URL path as is (RFC 3986 section 3.3). "/" stays.
**
**   "/my photos/"  ->  "/my%20photos/"
*/
std::string	encodePath(const std::string &path);

#endif
