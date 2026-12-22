#ifndef CONNECTION_HPP
# define CONNECTION_HPP

# include <cstddef>
# include <ctime>
# include <string>

# include "http/RequestHandler.hpp"
# include "net/CgiProcess.hpp"

class Connection
{
public:
	Connection(int fd, const Client &client);
	~Connection();

	int				fd() const;
	const Client	&client() const;
	HttpRequest		&request();

	std::string		&inBuffer();
	void			queue(const std::string &bytes);
	bool			sendSome();
	bool			wantsWrite() const;

	void			stopReading();
	bool			wantsRead() const;

	void			markClose();
	bool			shouldClose() const;
	bool			finished() const;

	// Lingering close: a client may still send a refused body.
	void			drainBeforeClose();
	bool			lingering() const;
	bool			lingeringLongerThan(int seconds) const;

	void			touch();
	bool			idleLongerThan(int seconds) const;

	// The request clock: headers have a fixed deadline from the first byte;
	// a body only has to keep moving, each part of it restarts the clock.
	void			beginRequest();
	void			bodyProgress();
	bool			inBody() const;
	void			endRequest();
	bool			requestLongerThan(int seconds) const;

	// A running script, owned by the connection until released. While it runs
	// the connection is busy: no reading (back-pressure), no closing on a
	// half-close or the idle timer.
	void			setCgi(CgiProcess *cgi);
	CgiProcess		*cgi() const;
	CgiProcess		*releaseCgi();

private:
	Connection(const Connection &other);
	Connection	&operator=(const Connection &other);

	int			_fd;
	Client		_client;
	HttpRequest	_request;
	std::string	_in;
	std::string	_out;
	std::size_t	_sent;
	bool		_close;
	bool		_drain;
	bool		_readClosed;
	std::time_t	_lastActivity;
	std::time_t	_requestStart;	// 0: no request in progress
	bool		_inBody;		// headers done, body being received
	std::time_t	_lingerStart;	// 0: not lingering
	CgiProcess	*_cgi;			// NULL: no script running
};

#endif
