#include "http/HttpRequest.hpp"
#include "http/HttpUtils.hpp"
#include "webserv.hpp"

#include <algorithm>
#include <cctype>

static const char *const	g_methods[] = {"GET", "HEAD", "POST", "PUT", "DELETE",
	"OPTIONS", "PATCH", "CONNECT", "TRACE", NULL};

static bool	isKnownMethod(const std::string &method)
{
	for (size_t i = 0; g_methods[i] != NULL; i++)
		if (method == g_methods[i])
			return (true);
	return (false);
}

// RFC 9110 "token": letters, digits and a few symbols. Spaces and ':' are not allowed.
static bool	isToken(const std::string &s)
{
	if (s.empty())
		return (false);
	for (size_t i = 0; i < s.size(); i++)
	{
		unsigned char	c = s[i];
		if (!std::isalnum(c) && std::string("!#$%&'*+-.^_`|~").find(c) == std::string::npos)
			return (false);
	}
	return (true);
}

static bool	hasBadByte(const std::string &s, bool allowTab)
{
	for (size_t i = 0; i < s.size(); i++)
	{
		unsigned char	c = s[i];
		if (c == '\t' && allowTab)
			continue ;
		if (c < 0x20 || c == 0x7f)
			return (true);
	}
	return (false);
}

// "HTTP/" digit "." digit
static bool	looksLikeVersion(const std::string &v)
{
	return (v.size() == 8 && v.compare(0, 5, "HTTP/") == 0
		&& std::isdigit(static_cast<unsigned char>(v[5])) && v[6] == '.'
		&& std::isdigit(static_cast<unsigned char>(v[7])));
}

// RFC 9112 section 3.2.2: a server must accept the absolute form too.
// "http://host:8080/a?b" -> target "/a?b", authority "host:8080".
static bool	splitAbsoluteForm(std::string &target, std::string &authority)
{
	const std::string	scheme = "http://";
	size_t				end;

	if (toLower(target.substr(0, scheme.size())) != scheme)
		return (true);
	end = target.find_first_of("/?", scheme.size());
	if (end == std::string::npos)
		end = target.size();
	authority = target.substr(scheme.size(), end - scheme.size());
	if (authority.empty() || authority.find('@') != std::string::npos)
		return (false);
	target.erase(0, end);
	if (target.empty() || target[0] == '?')
		target.insert(0, "/");
	return (true);
}

HttpRequest::HttpRequest()
	: _state(Incomplete), _step(RequestLine), _error(0),
	_maxBodySize(DEFAULT_CLIENT_MAX_BODY_SIZE), _headerBytes(0),
	_chunked(false), _bodyLeft(0)
{
}

HttpRequest::~HttpRequest()
{
}

bool	HttpRequest::fail(int status)
{
	_error = status;
	_state = Error;
	return (false);
}

HttpRequest::State	HttpRequest::feed(const char *data, size_t n)
{
	if (_state == Error || _state == Complete)
		return (_state);
	if (n > 0)
		_buf.append(data, n);
	if (_state == HeadersDone)
		_state = Incomplete;	// the caller set the body limit and resumed
	bool	progressed = true;
	while (progressed && _state == Incomplete)
	{
		// No default: on purpose. Every Step is listed, so adding a new one
		// without handling it here is a compile error (-Wall -Werror).
		switch (_step)
		{
			case RequestLine:	progressed = parseRequestLine();	break ;
			case Headers:		progressed = parseHeaderLine();		break ;
			case WaitLimit:		progressed = startBody();			break ;
			case FixedBody:		progressed = readFixedBody();		break ;
			case ChunkSize:		progressed = readChunkSize();		break ;
			case ChunkData:		progressed = readChunkData();		break ;
			case ChunkDataEnd:	progressed = readChunkDataEnd();	break ;
			case Trailers:		progressed = skipTrailers();		break ;
			case Done:			progressed = false;					break ;
		}
	}
	return (_state);
}

// RFC 9112 section 2.2: lines end with CRLF, and a bare LF is accepted too, as
// nginx does (nc sends one). Returns the line's length without its ending, or
// npos while no LF has arrived; next is where the following line starts.
static size_t	findLineEnd(const std::string &buf, size_t &next)
{
	size_t	lf = buf.find('\n');

	if (lf == std::string::npos)
		return (std::string::npos);
	next = lf + 1;
	if (lf > 0 && buf[lf - 1] == '\r')
		return (lf - 1);
	return (lf);
}

bool	HttpRequest::parseRequestLine()
{
	size_t	next;

	// RFC 9112 section 2.2: a server expecting a request line SHOULD ignore
	// at least one empty line before it. Some clients send an extra CRLF
	// after a previous POST body, so without this the next request on the
	// same connection would be refused with 400.
	while (findLineEnd(_buf, next) == 0)
		_buf.erase(0, next);

	size_t	end = findLineEnd(_buf, next);
	if (end == std::string::npos)
	{
		if (_buf.size() > MAX_REQUEST_LINE)
			return (fail(414));
		return (false);			// wait for more bytes
	}
	if (end > MAX_REQUEST_LINE)
		return (fail(414));
	std::string	line = _buf.substr(0, end);
	_buf.erase(0, next);

	// exactly: METHOD SP TARGET SP VERSION
	size_t	sp1 = line.find(' ');
	size_t	sp2 = (sp1 == std::string::npos) ? sp1 : line.find(' ', sp1 + 1);
	if (sp2 == std::string::npos || line.find(' ', sp2 + 1) != std::string::npos)
		return (fail(400));
	_method = line.substr(0, sp1);
	_target = line.substr(sp1 + 1, sp2 - sp1 - 1);
	_version = line.substr(sp2 + 1);

	if (!isToken(_method) || hasBadByte(_target, false)
		|| !splitAbsoluteForm(_target, _authority)
		|| _target.empty() || _target[0] != '/' || !looksLikeVersion(_version))
		return (fail(400));
	if (!isKnownMethod(_method))
		return (fail(501));
	if (_version != "HTTP/1.1" && _version != "HTTP/1.0")
		return (fail(505));
	_step = Headers;
	return (true);
}

bool	HttpRequest::parseHeaderLine()
{
	size_t	next;
	size_t	end = findLineEnd(_buf, next);
	if (end == std::string::npos)
	{
		if (_headerBytes + _buf.size() > MAX_HEADER_SIZE)
			return (fail(431));
		return (false);
	}
	_headerBytes += next;
	if (_headerBytes > MAX_HEADER_SIZE)
		return (fail(431));
	std::string	line = _buf.substr(0, end);
	_buf.erase(0, next);
	if (line.empty())
		return (finishHeaders());	// blank line: end of the headers
	return (storeHeader(line));
}

bool	HttpRequest::storeHeader(const std::string &line)
{
	if (line[0] == ' ' || line[0] == '\t')
		return (fail(400));			// obsolete line folding
	size_t	colon = line.find(':');
	if (colon == std::string::npos)
		return (fail(400));
	std::string	name = line.substr(0, colon);
	std::string	value = trim(line.substr(colon + 1));
	if (!isToken(name) || hasBadByte(value, true))	// "Name :" fails isToken
		return (fail(400));
	name = toLower(name);

	std::map<std::string, std::string>::iterator	it = _headers.find(name);
	if (it == _headers.end())
		_headers[name] = value;
	else if (name == "host" || name == "content-length")
		return (fail(400));			// duplicates are ambiguous
	else
		it->second += ", " + value;
	return (true);
}

bool	HttpRequest::finishHeaders()
{
	if (!_authority.empty())
		_headers["host"] = _authority;	// the target's host wins over Host
	if (_version == "HTTP/1.1" && !hasHeader("host"))
		return (fail(400));
	if (!checkBodyHeaders())
		return (false);
	_step = WaitLimit;
	_state = HeadersDone;
	return (true);
}

// Called from finishHeaders(), before the HeadersDone pause.
bool	HttpRequest::checkBodyHeaders()
{
	bool	hasLength = hasHeader("content-length");
	bool	hasEncoding = hasHeader("transfer-encoding");

	// RFC 9112 section 6.3: both together is a request-smuggling vector, refuse it.
	if (hasLength && hasEncoding)
		return (fail(400));
	if (hasEncoding)
	{
		if (toLower(header("transfer-encoding")) != "chunked")
			return (fail(501));
		_chunked = true;
	}
	if (hasLength)
	{
		const std::string	&raw = header("content-length");
		if (raw.empty() || raw.find_first_not_of("0123456789") != std::string::npos)
			return (fail(400));
		size_t		first = raw.find_first_not_of('0');
		std::string	digits = (first == std::string::npos) ? "0" : raw.substr(first);
		if (digits.size() > 9)		// >= 1 GB: also keeps size_t from overflowing on 32-bit
			return (fail(413));
		for (size_t i = 0; i < digits.size(); i++)
			_bodyLeft = _bodyLeft * 10 + (digits[i] - '0');
	}
	return (true);
}

// First step after the caller resumed: now the body limit is known.
bool	HttpRequest::startBody()
{
	if (_chunked)
	{
		_step = ChunkSize;
		return (true);
	}
	if (_bodyLeft > _maxBodySize)		// refused before reading a single body byte
		return (fail(413));
	if (_bodyLeft == 0)
		return (complete());			// no body (typical GET)
	_step = FixedBody;
	return (true);
}

// Move up to _bodyLeft bytes from the input buffer to the body.
bool	HttpRequest::moveBody()
{
	size_t	n = std::min(_buf.size(), _bodyLeft);
	if (n == 0)
		return (false);
	_body.append(_buf, 0, n);
	_buf.erase(0, n);
	_bodyLeft -= n;
	return (true);
}

bool	HttpRequest::readFixedBody()
{
	moveBody();
	if (_bodyLeft == 0)
		return (complete());
	return (false);					// buffer is empty: wait for more bytes
}

bool	HttpRequest::readChunkSize()
{
	size_t	next;
	size_t	end = findLineEnd(_buf, next);
	if (end == std::string::npos)
	{
		if (_buf.size() > MAX_CHUNK_LINE)
			return (fail(400));
		return (false);
	}
	std::string	line = _buf.substr(0, end);
	_buf.erase(0, next);
	if (line.find(';') != std::string::npos)
		line.erase(line.find(';'));		// chunk extensions are ignored
	if (line.empty())
		return (fail(400));
	size_t	size = 0;
	for (size_t i = 0; i < line.size(); i++)
	{
		int	digit = hexValue(line[i]);
		if (digit < 0)
			return (fail(400));
		if (size > (static_cast<size_t>(-1) >> 4))		// next *16 would overflow
			return (fail(413));
		size = size * 16 + digit;
	}
	if (size == 0)
	{
		_headerBytes = 0;					// trailers get their own size budget
		_step = Trailers;
		return (true);
	}
	// 413 as soon as the decoded body would pass the limit, not after buffering it
	if (size > _maxBodySize - _body.size())
		return (fail(413));
	_bodyLeft = size;
	_step = ChunkData;
	return (true);
}

bool	HttpRequest::readChunkData()
{
	moveBody();
	if (_bodyLeft > 0)
		return (false);
	_step = ChunkDataEnd;
	return (true);
}

bool	HttpRequest::readChunkDataEnd()
{
	size_t	next;
	size_t	end = findLineEnd(_buf, next);
	if (end == std::string::npos)
		return ((_buf.empty() || _buf == "\r") ? false : fail(400));
	if (end != 0)
		return (fail(400));			// more data than the chunk size said
	_buf.erase(0, next);
	_step = ChunkSize;
	return (true);
}

// After the last chunk: optional trailer lines, then a blank line. Trailers are discarded.
bool	HttpRequest::skipTrailers()
{
	size_t	next;
	size_t	end = findLineEnd(_buf, next);
	if (end == std::string::npos)
	{
		if (_headerBytes + _buf.size() > MAX_HEADER_SIZE)
			return (fail(431));
		return (false);
	}
	_headerBytes += next;
	if (_headerBytes > MAX_HEADER_SIZE)
		return (fail(431));
	_buf.erase(0, next);
	if (end == 0)
		return (complete());
	return (true);
}

bool	HttpRequest::complete()
{
	_step = Done;
	_state = Complete;
	return (true);
}

void	HttpRequest::setMaxBodySize(size_t limit)
{
	_maxBodySize = limit;
}

const std::string	&HttpRequest::method() const
{
	return (_method);
}

const std::string	&HttpRequest::target() const
{
	return (_target);
}

const std::string	&HttpRequest::version() const
{
	return (_version);
}

const std::map<std::string, std::string>	&HttpRequest::headers() const
{
	return (_headers);
}

bool	HttpRequest::hasHeader(const std::string &name) const
{
	return (_headers.find(toLower(name)) != _headers.end());
}

const std::string	&HttpRequest::header(const std::string &name) const
{
	static const std::string	empty;
	std::map<std::string, std::string>::const_iterator	it = _headers.find(toLower(name));
	return (it == _headers.end() ? empty : it->second);
}

const std::string	&HttpRequest::body() const
{
	return (_body);
}

int	HttpRequest::errorStatus() const
{
	return (_error);
}

std::string	HttpRequest::takeLeftover()
{
	std::string	rest;
	rest.swap(_buf);
	return (rest);
}

void	HttpRequest::reset()
{
	_buf.clear();
	_state = Incomplete;
	_step = RequestLine;
	_error = 0;
	_maxBodySize = DEFAULT_CLIENT_MAX_BODY_SIZE;
	_headerBytes = 0;
	_chunked = false;
	_method.clear();
	_target.clear();
	_authority.clear();
	_version.clear();
	_headers.clear();
	_body.clear();
	_bodyLeft = 0;
}
