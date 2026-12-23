#include "net/EventLoop.hpp"
#include "webserv.hpp"

#include <cerrno>
#include <csignal>
#include <exception>
#include <fcntl.h>
#include <iostream>
#include <memory>
#include <sys/socket.h>
#include <unistd.h>

static volatile sig_atomic_t	g_stop = 0;

static void	onSignal(int signum)
{
	(void)signum;
	g_stop = 1;
}

EventLoop::EventLoop(const Config &config)
	: _config(config), _ownHandler(config), _handler(_ownHandler),
	  _lastCgiId(0), _acceptPaused(false), _idleTimeout(CLIENT_TIMEOUT_SEC),
	  _requestTimeout(REQUEST_TIMEOUT_SEC), _cgiTimeout(CGI_TIMEOUT_SEC)
{
}

EventLoop::EventLoop(const Config &config, const RequestHandler &handler)
	: _config(config), _ownHandler(config), _handler(handler),
	  _lastCgiId(0), _acceptPaused(false), _idleTimeout(CLIENT_TIMEOUT_SEC),
	  _requestTimeout(REQUEST_TIMEOUT_SEC), _cgiTimeout(CGI_TIMEOUT_SEC)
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

void	EventLoop::setCgiTimeout(int seconds)
{
	_cgiTimeout = seconds;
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
	else
		_acceptPaused = false;
	checkTimeouts();
	return (true);
}

void	EventLoop::buildPollSet(std::vector<struct pollfd> &fds)
{
	std::map<int, Connection *>::const_iterator	it;
	const CgiProcess							*cgi;
	short										events;
	std::size_t									i;

	fds.clear();
	_owners.clear();
	for (i = 0; i < _sockets.size(); i++)
		addPollEntry(fds, _sockets[i]->fd(), _acceptPaused ? 0 : POLLIN,
			_sockets[i]->fd(), 0);
	for (it = _connections.begin(); it != _connections.end(); ++it)
	{
		events = 0;
		if (it->second->wantsRead())
			events |= POLLIN;
		if (it->second->wantsWrite())
			events |= POLLOUT;
		addPollEntry(fds, it->first, events, it->first, 0);
		cgi = it->second->cgi();
		if (cgi == NULL)
			continue ;
		if (cgi->input() >= 0)
			addPollEntry(fds, cgi->input(), POLLOUT, it->first, cgi->id());
		if (cgi->output() >= 0)
			addPollEntry(fds, cgi->output(), POLLIN, it->first, cgi->id());
	}
}

void	EventLoop::addPollEntry(std::vector<struct pollfd> &fds, int fd,
			short events, int client, unsigned long cgi)
{
	struct pollfd	entry;
	PollOwner		owner;

	entry.fd = fd;
	entry.events = events;
	entry.revents = 0;
	owner.client = client;
	owner.cgi = cgi;
	fds.push_back(entry);
	_owners.push_back(owner);
}

void	EventLoop::dispatch(const std::vector<struct pollfd> &fds)
{
	PollOwner	owner;
	std::size_t	i;

	for (i = 0; i < fds.size(); i++)
	{
		if (fds[i].revents == 0)
			continue;
		owner = _owners[i];
		try
		{
			if (owner.cgi != 0)
				onCgiEvent(fds[i], owner);
			else
				handleEvent(fds[i]);
		}
		catch (const std::exception &e)
		{
			closeConnection(owner.client);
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
	{
		// Out of fds: the pending client stays in the backlog and the listener
		// stays readable, so polling it would spin. Wait for a close instead.
		if (errno == EMFILE || errno == ENFILE)
			_acceptPaused = true;
		return ;
	}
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
		// half-close: the client is done sending but still reading, so finish
		// the response first; stop polling for input, it would fire forever
		connection.stopReading();
	}
	else
	{
		connection.touch();
		connection.inBuffer().append(chunk, static_cast<std::size_t>(received));
		if (connection.inBuffer().size() > MAX_INPUT_BUFFER)
		{
			closeConnection(connection.fd());
			return ;
		}
		serveRequest(connection);
	}
	if (connection.finished())
		closeConnection(connection.fd());
}

// A refused request with a body: the client may still be sending it.
static bool	announcesBody(const HttpRequest &request)
{
	return (request.hasHeader("content-length")
		|| request.hasHeader("transfer-encoding"));
}

void	EventLoop::serveRequest(Connection &connection)
{
	HttpRequest			&request = connection.request();
	std::string			&in = connection.inBuffer();
	HttpRequest::State	state;
	HandlerResult		result;

	if (connection.shouldClose())
	{
		in.clear();		// the last response is already decided
		return ;
	}
	if (connection.wantsWrite() || connection.cgi() != NULL || in.empty())
		return ;
	connection.beginRequest();
	state = request.feed(in.data(), in.size());
	in.clear();
	if (state == HttpRequest::HeadersDone)
	{
		request.setMaxBodySize(_handler.bodyLimit(request, connection.client()));
		state = request.feed(NULL, 0);
		connection.bodyProgress();		// the headers met their deadline
	}
	else if (connection.inBody())
		connection.bodyProgress();
	if (state == HttpRequest::Incomplete)
		return ;
	result = _handler.handle(request, connection.client());
	connection.endRequest();
	if (request.errorStatus() != 0 && announcesBody(request))
		connection.drainBeforeClose();
	if (result.kind == HandlerResult::CgiPending)
	{
		startCgi(connection, result.cgi);
		return ;
	}
	queueResult(connection, result);
	finishRequest(connection);
}

void	EventLoop::queueResult(Connection &connection, const HandlerResult &result)
{
	connection.queue(result.response);
	if (result.close)
		connection.markClose();
}

void	EventLoop::finishRequest(Connection &connection)
{
	connection.inBuffer() = connection.request().takeLeftover();
	connection.request().reset();
}

// ---- CGI -------------------------------------------------------------------

void	EventLoop::startCgi(Connection &connection, const CgiJob &job)
{
	CgiProcess	*cgi;

	cgi = new CgiProcess(++_lastCgiId);
	connection.setCgi(cgi);
	if (!cgi->start(job, knownFds()))
	{
		endCgi(connection, CgiNotStarted);
		return ;
	}
	if (connection.request().body().empty())
		cgi->closeInput();	// EOF at once
}

void	EventLoop::onCgiEvent(const struct pollfd &event, const PollOwner &owner)
{
	std::map<int, Connection *>::iterator	found;
	CgiProcess								*cgi;

	found = _connections.find(owner.client);
	if (found == _connections.end())
		return ;
	cgi = found->second->cgi();
	if (cgi == NULL || cgi->id() != owner.cgi)
		return ;	// that script is over, and its fd number may be reused
	if (event.fd == cgi->input())
		cgi->writeSome(found->second->request().body());
	else if (event.fd == cgi->output() && !cgi->readSome())
		endCgi(*found->second, CgiExited);
}

// The script is over for the client: stdout reached EOF, the script timed out,
// or it never started. A script still running after closing its stdout is
// answered anyway and reaped later (reapOrphans).
void	EventLoop::endCgi(Connection &connection, CgiOutcome outcome)
{
	std::auto_ptr<CgiProcess>	cgi(connection.releaseCgi());
	std::string					output;
	CgiProcess::State			state;

	output.swap(cgi->outputData());
	cgi->closeInput();
	if (outcome == CgiExited)
	{
		state = cgi->reap();
		if (state == CgiProcess::Crashed)
			outcome = CgiCrashed;
		else if (state == CgiProcess::Running)
		{
			_orphans.push_back(NULL);	// may throw: cgi still owns the script
			_orphans.back() = cgi.release();
		}
	}
	cgi.reset();	// a timed-out script is killed and reaped
	connection.touch();
	queueResult(connection, _handler.finishCgi(connection.request(),
			connection.client(), output, outcome));
	finishRequest(connection);
}

std::vector<int>	EventLoop::knownFds() const
{
	std::map<int, Connection *>::const_iterator	it;
	std::vector<int>							fds;
	std::size_t									i;

	for (i = 0; i < _sockets.size(); i++)
		fds.push_back(_sockets[i]->fd());
	for (it = _connections.begin(); it != _connections.end(); ++it)
	{
		fds.push_back(it->first);
		if (it->second->cgi() == NULL)
			continue ;
		if (it->second->cgi()->input() >= 0)
			fds.push_back(it->second->cgi()->input());
		if (it->second->cgi()->output() >= 0)
			fds.push_back(it->second->cgi()->output());
	}
	return (fds);
}

void	EventLoop::reapOrphans()
{
	std::size_t	i;

	i = 0;
	while (i < _orphans.size())
	{
		if (_orphans[i]->reap() == CgiProcess::Running
			&& !_orphans[i]->stalledLongerThan(_cgiTimeout))
		{
			i++;
			continue ;
		}
		delete _orphans[i];		// killed first if still running
		_orphans.erase(_orphans.begin() + i);
	}
}

void	EventLoop::onWritable(Connection &connection)
{
	if (!connection.wantsWrite())
		return ;
	if (!connection.sendSome())
	{
		closeConnection(connection.fd());
		return ;
	}
	connection.touch();
	if (!connection.wantsWrite())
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
	_acceptPaused = false;
}

void	EventLoop::checkTimeouts()
{
	std::map<int, Connection *>::iterator	it;
	std::map<int, Connection *>::iterator	next;
	int										fd;

	reapOrphans();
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

// Two clocks. Headers not received in full within the deadline, or a body that
// stops moving for that long, are answered 408 and the connection closes once
// that is sent - this also catches a client trickling header bytes one at a
// time, which keeps the idle timer fresh. A connection
// silent for longer than the idle timeout, with no request in progress (between
// keep-alive requests, or a stalled reader), is closed without an answer.
void	EventLoop::checkTimeout(Connection &connection)
{
	if (connection.cgi() != NULL)
	{
		if (connection.cgi()->stalledLongerThan(_cgiTimeout))
			endCgi(connection, CgiTimedOut);
		return ;
	}
	if (connection.lingering())
	{
		if (connection.idleLongerThan(LINGER_TIMEOUT_SEC)
			|| connection.lingeringLongerThan(LINGER_TIME_SEC))
			closeConnection(connection.fd());
		return ;
	}
	if (connection.requestLongerThan(_requestTimeout))
	{
		connection.endRequest();
		if (announcesBody(connection.request()))
			connection.drainBeforeClose();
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
	for (i = 0; i < _orphans.size(); i++)
		delete _orphans[i];
	_orphans.clear();
	for (i = 0; i < _sockets.size(); i++)
		delete _sockets[i];
	_sockets.clear();
}
