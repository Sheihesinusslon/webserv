#include "http/Uri.hpp"
#include "http/HttpUtils.hpp"

#include <vector>

// "%20" -> ' '. Fails on "%", "%4", "%G1" and on control bytes: %00 would cut
// a file name short in open(), %0D%0A would break a Location header.
static bool	percentDecode(const std::string &in, std::string &out)
{
	out.clear();
	for (size_t i = 0; i < in.size(); i++)
	{
		if (in[i] != '%')
		{
			out += in[i];
			continue ;
		}
		if (i + 2 >= in.size())
			return (false);				// not two characters left
		int	high = hexValue(in[i + 1]);
		int	low = hexValue(in[i + 2]);
		if (high < 0 || low < 0)
			return (false);				// not hex
		int	byte = high * 16 + low;
		if (byte < 0x20 || byte == 0x7f)
			return (false);				// control byte
		out += static_cast<char>(byte);
		i += 2;
	}
	return (true);
}

// "/a/./b/../c//d/" -> "/a/c/d/". Fails if ".." climbs above "/".
static bool	resolveDots(const std::string &in, std::string &out)
{
	std::vector<std::string>	parts;	// folders kept so far
	std::string					last;	// the final segment seen
	size_t						start = 1;

	if (in.empty() || in[0] != '/')
		return (false);
	while (start <= in.size())
	{
		size_t	slash = in.find('/', start);
		if (slash == std::string::npos)
			slash = in.size();
		std::string	segment = in.substr(start, slash - start);
		if (segment == "..")
		{
			if (parts.empty())
				return (false);
			parts.pop_back();
		}
		else if (!segment.empty() && segment != ".")
			parts.push_back(segment);
		last = segment;
		start = slash + 1;
	}
	out.clear();
	for (size_t i = 0; i < parts.size(); i++)
		out += "/" + parts[i];
	// "/a/", "/a/." and "/a/b/.." all name a folder: keep the slash
	if (out.empty() || last.empty() || last == "." || last == "..")
		out += "/";
	return (true);
}

bool	normalizeTarget(const std::string &target, std::string &path,
			std::string &query)
{
	size_t		mark = target.find('?');
	std::string	decoded;

	query = (mark == std::string::npos) ? "" : target.substr(mark + 1);
	if (!percentDecode(target.substr(0, mark), decoded))
		return (false);
	return (resolveDots(decoded, path));
}

// RFC 3986 pchar, plus "/": unreserved, sub-delims, ":" and "@"
static bool	keepAsIs(unsigned char c)
{
	if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
		return (true);
	return (std::string("-._~!$&'()*+,;=:@/").find(c) != std::string::npos);
}

std::string	encodePath(const std::string &path)
{
	static const char	hex[] = "0123456789ABCDEF";
	std::string			out;

	for (size_t i = 0; i < path.size(); i++)
	{
		unsigned char	c = static_cast<unsigned char>(path[i]);

		if (keepAsIs(c))
			out += path[i];
		else
		{
			out += '%';
			out += hex[c >> 4];
			out += hex[c & 0x0f];
		}
	}
	return (out);
}
