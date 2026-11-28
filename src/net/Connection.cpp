#include "net/Connection.hpp"

#include <unistd.h>

Connection::Connection(int fd, const Client &client)
	: _fd(fd),
	  _client(client),
	  _in(""),
	  _out(""),
	  _close(false),
	  _readClosed(false),
	  _lastActivity(std::time(NULL))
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

void	Connection::touch()
{
	_lastActivity = std::time(NULL);
}

bool	Connection::idleLongerThan(int seconds) const
{
	return (std::time(NULL) - _lastActivity > seconds);
}
