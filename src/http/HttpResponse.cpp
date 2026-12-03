#include "http/HttpResponse.hpp"
#include "http/HttpStatus.hpp"
#include "http/HttpUtils.hpp"
#include "webserv.hpp"

#include <ctime>
#include <sstream>

// "Wed, 02 Dec 2026 10:15:00 GMT". Day and month names are English because the
// program never changes the locale.
static std::string	httpDate()
{
	char		text[64];
	std::time_t	now = std::time(NULL);
	std::tm		*utc = std::gmtime(&now);

	if (utc == NULL
		|| std::strftime(text, sizeof(text), "%a, %d %b %Y %H:%M:%S GMT", utc) == 0)
		return ("");
	return (text);
}

// Headers whose value only buffer() can get right.
static bool	isWrittenByBuffer(const std::string &lowerName)
{
	return (lowerName == "server" || lowerName == "date"
		|| lowerName == "content-length" || lowerName == "connection"
		|| lowerName == "transfer-encoding");
}

HttpResponse::HttpResponse(int status)
	: _status(status), _close(true), _headOnly(false)
{
}

void	HttpResponse::setStatus(int status)
{
	_status = status;
}

void	HttpResponse::addHeader(const std::string &name, const std::string &value)
{
	// A CR or LF would let the value start new header lines (response
	// splitting), so such a header is dropped.
	if (name.empty() || name.find_first_of("\r\n") != std::string::npos
		|| value.find_first_of("\r\n") != std::string::npos)
		return ;
	std::string	lower = toLower(name);
	if (lower == "content-type")
		_contentType = value;
	else if (!isWrittenByBuffer(lower))
		_headers.push_back(std::make_pair(name, value));
}

void	HttpResponse::setBody(const std::string &body, const std::string &contentType)
{
	_body = body;
	_contentType = contentType;
}

void	HttpResponse::setClose(bool close)
{
	_close = close;
}

void	HttpResponse::setHeadOnly(bool headOnly)
{
	_headOnly = headOnly;
}

std::string	HttpResponse::buffer() const
{
	std::ostringstream	out;
	bool				hasBody = (_status != 204 && _status != 304);

	out << "HTTP/1.1 " << _status << " " << reasonPhrase(_status) << "\r\n"
		<< "Server: " << WEBSERV_NAME << "\r\n"
		<< "Date: " << httpDate() << "\r\n";
	if (hasBody)
	{
		if (!_contentType.empty())
			out << "Content-Type: " << _contentType << "\r\n";
		out << "Content-Length: " << _body.size() << "\r\n";
	}
	out << "Connection: " << (_close ? "close" : "keep-alive") << "\r\n";
	for (size_t i = 0; i < _headers.size(); i++)
		out << _headers[i].first << ": " << _headers[i].second << "\r\n";
	out << "\r\n";
	if (hasBody && !_headOnly)
		out << _body;
	return (out.str());
}
