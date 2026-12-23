#include "net/Connection.hpp"

#include <sys/socket.h>
#include <unistd.h>

Connection::Connection(int fd, const Client &client)
	: _fd(fd),
	  _client(client),
	  _in(""),
	  _out(""),
	  _sent(0),
	  _close(false),
	  _drain(false),
	  _readClosed(false),
	  _lastActivity(std::time(NULL)),
	  _requestStart(0),
	  _inBody(false),
	  _lingerStart(0),
	  _cgi(NULL)
{
}

Connection::~Connection()
{
	delete _cgi;	// kills and reaps the script, closes its pipes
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

void	Connection::queue(const std::string &bytes)
{
	_out.erase(0, _sent);
	_sent = 0;
	_out.append(bytes);
}

bool	Connection::sendSome()
{
	ssize_t	sent;

	sent = send(_fd, _out.data() + _sent, _out.size() - _sent, 0);
	if (sent <= 0)
		return (false);
	_sent += static_cast<std::size_t>(sent);
	if (_sent == _out.size())
	{
		_out.clear();
		_sent = 0;
		if (_close && _drain && _lingerStart == 0)
		{
			shutdown(_fd, SHUT_WR);
			_lingerStart = std::time(NULL);
		}
	}
	return (true);
}

bool	Connection::wantsWrite() const
{
	return (_sent < _out.size());
}

void	Connection::stopReading()
{
	_readClosed = true;
}

bool	Connection::wantsRead() const
{
	return (!_readClosed && !wantsWrite() && _cgi == NULL);
}

void	Connection::markClose()
{
	_close = true;
}

bool	Connection::shouldClose() const
{
	return (_close);
}

bool	Connection::finished() const
{
	return (!wantsWrite() && _cgi == NULL
		&& (_readClosed || (_close && !_drain)));
}

void	Connection::drainBeforeClose()
{
	_drain = true;
}

bool	Connection::lingering() const
{
	return (_lingerStart != 0);
}

bool	Connection::lingeringLongerThan(int seconds) const
{
	return (_lingerStart != 0 && std::time(NULL) - _lingerStart > seconds);
}

void	Connection::touch()
{
	_lastActivity = std::time(NULL);
}

bool	Connection::idleLongerThan(int seconds) const
{
	return (std::time(NULL) - _lastActivity > seconds);
}

void	Connection::beginRequest()
{
	if (_requestStart == 0)
		_requestStart = std::time(NULL);
}

// Body bytes arrived: restart the clock (nginx: client_body_timeout). A large
// upload that keeps moving is never cut off; one that stalls still gets 408.
void	Connection::bodyProgress()
{
	_requestStart = std::time(NULL);
	_inBody = true;
}

bool	Connection::inBody() const
{
	return (_inBody);
}

void	Connection::endRequest()
{
	_requestStart = 0;
	_inBody = false;
}

bool	Connection::requestLongerThan(int seconds) const
{
	return (_requestStart != 0 && std::time(NULL) - _requestStart > seconds);
}

void	Connection::setCgi(CgiProcess *cgi)
{
	delete _cgi;
	_cgi = cgi;
}

CgiProcess	*Connection::cgi() const
{
	return (_cgi);
}

CgiProcess	*Connection::releaseCgi()
{
	CgiProcess	*cgi;

	cgi = _cgi;
	_cgi = NULL;
	return (cgi);
}
