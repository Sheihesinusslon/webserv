#include "net/Connection.hpp"

#include <unistd.h>

Connection::Connection(int fd, const Client &client)
	: _fd(fd),
	  _client(client),
	  _in(""),
	  _out(""),
	  _close(false),
	  _readClosed(false),
	  _lastActivity(std::time(NULL)),
	  _requestStart(0)
{
}

Connection::~Connection()
{
	if (_fd >= 0)
		::close(_fd);
}

int	Connection::fd() const
{
	return (_fd);
}

const Client	&Connection::client() const
{
	return (_client);
}

HttpRequest	&Connection::request()
{
	return (_request);
}

std::string	&Connection::inBuffer()
{
	return (_in);
}

std::string	&Connection::outBuffer()
{
	return (_out);
}

bool	Connection::wantsWrite() const
{
	return (!_out.empty());
}

void	Connection::stopReading()
{
	_readClosed = true;
}

bool	Connection::wantsRead() const
{
	return (!_readClosed);
}

void	Connection::markClose()
{
	_close = true;
}

bool	Connection::shouldClose() const
{
	return (_close);
}

// Nothing left to send, and nothing more will be answered: either the last
// response asked to close, or the client stopped sending (half-close) and
// what it sent is not a request it can still complete.
bool	Connection::finished() const
{
	return (_out.empty() && (_close || _readClosed));
}

void	Connection::touch()
{
	_lastActivity = std::time(NULL);
}

bool	Connection::idleLongerThan(int seconds) const
{
	return (std::time(NULL) - _lastActivity > seconds);
}

// The request deadline: from the first byte of a request reaching the parser
// to its answer. Unlike the idle timer it is not reset by new bytes.
void	Connection::beginRequest()
{
	if (_requestStart == 0)
		_requestStart = std::time(NULL);
}

void	Connection::endRequest()
{
	_requestStart = 0;
}

bool	Connection::requestLongerThan(int seconds) const
{
	return (_requestStart != 0 && std::time(NULL) - _requestStart > seconds);
}
