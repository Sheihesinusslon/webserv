#ifndef EVENTLOOP_HPP
# define EVENTLOOP_HPP

# include <cstddef>
# include <map>
# include <poll.h>
# include <string>
# include <vector>

# include "config/Config.hpp"
# include "http/RequestHandler.hpp"
# include "net/Connection.hpp"
# include "net/Socket.hpp"

class EventLoop
{
public:
	explicit EventLoop(const Config &config);
	EventLoop(const Config &config, const RequestHandler &handler);
	~EventLoop();

	bool	open();
	int		run();
	bool	runOnce(int timeoutMs);

	static void	installSignals();
	static void	requestStop();
	static bool	stopRequested();

	void		setIdleTimeout(int seconds);
	void		setRequestTimeout(int seconds);
	void		setCgiTimeout(int seconds);
	std::size_t	listenerCount() const;
	std::size_t	connectionCount() const;
	const std::string	&error() const;

private:
	EventLoop(const EventLoop &other);
	EventLoop	&operator=(const EventLoop &other);

	// What a poll entry belongs to: a listener or a client socket (cgi 0), or
	// a pipe of the script with that id, run for the client.
	struct PollOwner
	{
		int				client;
		unsigned long	cgi;
	};

	void	buildPollSet(std::vector<struct pollfd> &fds);
	void	addPollEntry(std::vector<struct pollfd> &fds, int fd, short events,
				int client, unsigned long cgi);
	void	dispatch(const std::vector<struct pollfd> &fds);
	void	handleEvent(const struct pollfd &event);
	void	onCgiEvent(const struct pollfd &event, const PollOwner &owner);
	void	acceptFrom(const Socket &socket);
	void	onReadable(Connection &connection);
	void	serveRequest(Connection &connection);
	void	queueResult(Connection &connection, const HandlerResult &result);
	void	finishRequest(Connection &connection);
	void	startCgi(Connection &connection, const CgiJob &job);
	void	endCgi(Connection &connection, CgiOutcome outcome);
	std::vector<int>	knownFds() const;
	void	reapOrphans();
	void	onWritable(Connection &connection);
	void	closeConnection(int fd);
	void	checkTimeouts();
	void	checkTimeout(Connection &connection);
	void	closeAll();
	const Socket	*listeningSocket(int fd) const;

	const Config					&_config;
	RequestHandler					_ownHandler;
	const RequestHandler			&_handler;
	std::vector<Socket *>			_sockets;
	std::map<int, Connection *>		_connections;
	std::vector<PollOwner>			_owners;	// one per entry of the poll set
	std::vector<CgiProcess *>		_orphans;	// answered, still to be reaped
	unsigned long					_lastCgiId;
	bool							_acceptPaused;
	int								_idleTimeout;
	int								_requestTimeout;
	int								_cgiTimeout;
	std::string						_error;
};

#endif
