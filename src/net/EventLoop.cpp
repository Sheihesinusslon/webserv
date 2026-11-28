#include "net/EventLoop.hpp"
#include "webserv.hpp"

#include <csignal>
#include <exception>
#include <fcntl.h>
#include <iostream>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

static volatile sig_atomic_t	g_stop = 0;

static void	onSignal(int signum)
{
	(void)signum;
	g_stop = 1;
}

EventLoop::EventLoop(const Config &config)
	: _config(config), _handler(config), _idleTimeout(CLIENT_TIMEOUT_SEC),
	  _requestTimeout(REQUEST_TIMEOUT_SEC)
{
}

EventLoop::~EventLoop()
{
	closeAll();
}

void	EventLoop::installSignals()
{
	signal(SIGINT, onSignal);
	signal(SIGTERM, onSignal);
	signal(SIGPIPE, SIG_IGN);
}

void	EventLoop::requestStop()
{
	g_stop = 1;
}

bool	EventLoop::stopRequested()
{
	return (g_stop != 0);
}

void	EventLoop::setIdleTimeout(int seconds)
{
	_idleTimeout = seconds;
}

void	EventLoop::setRequestTimeout(int seconds)
{
	_requestTimeout = seconds;
}

std::size_t	EventLoop::listenerCount() const
{
	return (_sockets.size());
}

std::size_t	EventLoop::connectionCount() const
{
	return (_connections.size());
}

const std::string	&EventLoop::error() const
{
	return (_error);
}

bool	EventLoop::open()
{
	std::size_t	i;

	closeAll();
	for (i = 0; i < _config.listeners().size(); i++)
	{
		_sockets.push_back(new Socket(_config.listeners()[i]));
		if (!_sockets.back()->open())
		{
			_error = _sockets.back()->error();
			closeAll();
			return (false);
		}
	}
	return (true);
}

int	EventLoop::run()
{
	while (!stopRequested())
	{
		try
		{
			if (!runOnce(POLL_INTERVAL_MS))
				break ;
		}
		catch (const std::exception &e)
		{
			std::cerr << WEBSERV_NAME << ": " << e.what() << std::endl;
		}
	}
	closeAll();
	return (0);
}

bool	EventLoop::runOnce(int timeoutMs)
{
	std::vector<struct pollfd>	fds;
	int							ready;

	buildPollSet(fds);
	ready = poll(&fds[0], fds.size(), timeoutMs);
	if (ready < 0)
		return (stopRequested() ? false : true);
	if (ready > 0)
		dispatch(fds);
	checkTimeouts();
	return (true);
}

void	EventLoop::buildPollSet(std::vector<struct pollfd> &fds) const
{
	std::map<int, Connection *>::const_iterator	it;
	struct pollfd								entry;
	std::size_t									i;

	fds.clear();
	for (i = 0; i < _sockets.size(); i++)
	{
		entry.fd = _sockets[i]->fd();
		entry.events = POLLIN;
		entry.revents = 0;
		fds.push_back(entry);
	}
	for (it = _connections.begin(); it != _connections.end(); ++it)
	{
		entry.fd = it->first;
		entry.events = 0;
		if (it->second->wantsRead())
			entry.events |= POLLIN;
		if (it->second->wantsWrite())
			entry.events |= POLLOUT;
		entry.revents = 0;
		fds.push_back(entry);
	}
}

void	EventLoop::dispatch(const std::vector<struct pollfd> &fds)
{
	std::size_t	i;

	for (i = 0; i < fds.size(); i++)
	{
		if (fds[i].revents == 0)
			continue;
		try
		{
			handleEvent(fds[i]);
		}
		catch (const std::exception &e)
		{
			closeConnection(fds[i].fd);
			std::cerr << WEBSERV_NAME << ": fd " << fds[i].fd << ": "
				<< e.what() << std::endl;
		}
	}
}

void	EventLoop::handleEvent(const struct pollfd &event)
{
	std::map<int, Connection *>::iterator	found;
	const Socket							*socket;

	socket = listeningSocket(event.fd);
	if (socket != NULL)
	{
		if (event.revents & POLLIN)
			acceptFrom(*socket);
		return ;
	}
	found = _connections.find(event.fd);
	if (found == _connections.end())
		return ;
	if (event.revents & (POLLERR | POLLHUP | POLLNVAL))
	{
		closeConnection(event.fd);
		return ;
	}
	if (event.revents & POLLIN)
		onReadable(*found->second);
	found = _connections.find(event.fd);
	if (found != _connections.end() && (event.revents & POLLOUT))
		onWritable(*found->second);
}

const Socket	*EventLoop::listeningSocket(int fd) const
{
	std::size_t	i;

	for (i = 0; i < _sockets.size(); i++)
	{
		if (_sockets[i]->fd() == fd)
			return (_sockets[i]);
	}
	return (NULL);
}

// Both ends of an accepted socket: local from getsockname, falling back to the
// listener's address; peer from what accept() filled in.
static Client	clientOf(int fd, const struct sockaddr *peer,
					const Listener &fallback)
{
	Client	client;

	if (!Listener::fromSocket(fd, client.local))
		client.local = fallback;
	Listener::fromAddress(peer, client.peer);
	return (client);
}

void	EventLoop::acceptFrom(const Socket &socket)
{
	struct sockaddr_storage	peer;
	socklen_t				peerLength;
	Connection				*connection;
	int						fd;

	peerLength = sizeof(peer);
	fd = accept(socket.fd(), reinterpret_cast<struct sockaddr *>(&peer),
			&peerLength);
	if (fd < 0)
		return ;
	if (fcntl(fd, F_SETFL, O_NONBLOCK) < 0)
	{
		::close(fd);
		return ;
	}
	connection = NULL;
	try
	{
		connection = new Connection(fd, clientOf(fd,
					reinterpret_cast<struct sockaddr *>(&peer),
					socket.listener()));
		_connections[fd] = connection;
	}
	catch (const std::exception &)
	{
		if (connection == NULL)
			::close(fd);
		else
			delete connection;
	}
}

void	EventLoop::onReadable(Connection &connection)
{
	char	chunk[RECV_CHUNK_SIZE];
	ssize_t	received;

	received = recv(connection.fd(), chunk, sizeof(chunk), 0);
	if (received < 0)
	{
		closeConnection(connection.fd());
		return ;
	}
	if (received == 0)
	{
		// half-close: the client is done sending but may still read what it
		// is owed; stop polling for input, it would fire forever
		connection.stopReading();
	}
	else
	{
		connection.touch();
		connection.inBuffer().append(chunk, static_cast<std::size_t>(received));
		serveRequest(connection);
	}
	if (connection.finished())
		closeConnection(connection.fd());
}

// Move the received bytes into the parser. Once the request is whole, or the
// parser refused it, the handler answers it. One request at a time: while a
// response is still being sent, new bytes wait in _in, so responses go out in
// order and only one is ever buffered.
void	EventLoop::serveRequest(Connection &connection)
{
	HttpRequest			&request = connection.request();
	std::string			&in = connection.inBuffer();
	HttpRequest::State	state;

	if (connection.shouldClose())
	{
		in.clear();		// the last response is already decided
		return ;
	}
	if (connection.wantsWrite() || in.empty())
		return ;
	connection.beginRequest();
	state = request.feed(in.data(), in.size());
	in.clear();
	if (state == HttpRequest::HeadersDone)
	{
		request.setMaxBodySize(_handler.bodyLimit(request, connection.client()));
		state = request.feed(NULL, 0);
	}
	if (state == HttpRequest::Incomplete)
		return ;
	queueResult(connection, _handler.handle(request, connection.client()));
	connection.endRequest();
	in = request.takeLeftover();	// the start of a pipelined next request
	request.reset();
}

// From the moment handle() returns CgiPending the loop owns the script: its
// fds must not leak and the process must be reaped.
static void	stopCgi(const CgiProcess &cgi)
{
	if (cgi.input >= 0)
		::close(cgi.input);
	if (cgi.output >= 0)
		::close(cgi.output);
	if (cgi.pid > 0)
	{
		kill(cgi.pid, SIGKILL);
		waitpid(cgi.pid, NULL, 0);
	}
}

void	EventLoop::queueResult(Connection &connection, const HandlerResult &result)
{
	if (result.kind == HandlerResult::CgiPending)
	{
		// CGI pipes are not in the poll set yet (#18): stop the script and
		// answer as if it wrote nothing. finishCgi() always returns Respond.
		stopCgi(result.cgi);
		queueResult(connection, _handler.finishCgi(connection.request(),
				connection.client(), "", false));
		return ;
	}
	connection.outBuffer().append(result.response);
	if (result.close)
		connection.markClose();
}

void	EventLoop::onWritable(Connection &connection)
{
	std::string	&out = connection.outBuffer();
	ssize_t		sent;

	if (out.empty())
		return ;
	sent = send(connection.fd(), out.data(), out.size(), 0);
	if (sent <= 0)
	{
		closeConnection(connection.fd());
		return ;
	}
	connection.touch();
	out.erase(0, static_cast<std::size_t>(sent));
	if (out.empty())
		serveRequest(connection);	// the next request may already be in _in
	if (connection.finished())
		closeConnection(connection.fd());
}

void	EventLoop::closeConnection(int fd)
{
	std::map<int, Connection *>::iterator	it;

	it = _connections.find(fd);
	if (it == _connections.end())
		return ;
	delete it->second;
	_connections.erase(it);
}

void	EventLoop::checkTimeouts()
{
	std::map<int, Connection *>::iterator	it;
	std::map<int, Connection *>::iterator	next;
	int										fd;

	it = _connections.begin();
	while (it != _connections.end())
	{
		next = it;
		++next;
		fd = it->first;
		try
		{
			checkTimeout(*it->second);
		}
		catch (const std::exception &e)
		{
			closeConnection(fd);
			std::cerr << WEBSERV_NAME << ": fd " << fd << ": " << e.what()
				<< std::endl;
		}
		it = next;
	}
}

// Two clocks. A request not received in full within the deadline is answered
// 408 and the connection closes once that is sent - this also catches a client
// trickling one byte at a time, which keeps the idle timer fresh. A connection
// silent for longer than the idle timeout, with no request in progress (between
// keep-alive requests, or a stalled reader), is closed without an answer.
void	EventLoop::checkTimeout(Connection &connection)
{
	if (connection.requestLongerThan(_requestTimeout))
	{
		connection.endRequest();
		queueResult(connection,
			_handler.timeout(connection.request(), connection.client()));
	}
	else if (connection.idleLongerThan(_idleTimeout))
		closeConnection(connection.fd());
}

void	EventLoop::closeAll()
{
	std::map<int, Connection *>::iterator	it;
	std::size_t								i;

	for (it = _connections.begin(); it != _connections.end(); ++it)
		delete it->second;
	_connections.clear();
	for (i = 0; i < _sockets.size(); i++)
		delete _sockets[i];
	_sockets.clear();
}
