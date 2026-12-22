#ifndef CGIPROCESS_HPP
# define CGIPROCESS_HPP

# include <cstddef>
# include <ctime>
# include <string>
# include <sys/types.h>
# include <vector>

# include "http/RequestHandler.hpp"

/*
** One running CGI script: its pid and the parent's ends of its two pipes.
** The loop polls input() for POLLOUT and output() for POLLIN, then calls
** writeSome() / readSome(). Whatever is still open or running when the object
** is destroyed is killed, reaped and closed, so every path out of the loop
** (client gone, exception, shutdown) leaves no zombie and no fd behind.
*/
class CgiProcess
{
public:
	enum State
	{
		Running,
		Exited,		// exited on its own, whatever the exit code
		Crashed		// died from a signal
	};

	explicit CgiProcess(unsigned long id);
	~CgiProcess();

	// pipe + fork + execve. The child closes every fd in inherited (the
	// loop's), so the script holds nothing but its stdin, stdout and stderr.
	// Never returns in the child. false: pipe, fcntl or fork failed, and
	// nothing is left open.
	bool			start(const CgiJob &job, const std::vector<int> &inherited);

	unsigned long	id() const;
	int				input() const;	// -1 once closed
	int				output() const;	// -1 once closed

	// The next part of body to the script's stdin. Closes stdin after the
	// last byte, or when the script stopped reading.
	void			writeSome(const std::string &body);
	void			closeInput();

	// The next part of the script's stdout. false at EOF or on an error,
	// and stdout is closed.
	bool			readSome();
	std::string		&outputData();

	State			reap();		// waitpid without blocking
	// No byte written to stdin nor read from stdout for that long (nginx:
	// fastcgi_read/send_timeout): a script moving 100 MB is never cut off.
	bool			stalledLongerThan(int seconds) const;

private:
	CgiProcess(const CgiProcess &other);
	CgiProcess	&operator=(const CgiProcess &other);

	void			closeOutput();
	void			execChild(const CgiJob &job, const std::vector<int> &inherited,
						int stdinPipe[2], int stdoutPipe[2],
						std::vector<char *> &argv, std::vector<char *> &envp);

	unsigned long	_id;
	pid_t			_pid;		// -1 before start and once reaped
	State			_state;
	int				_input;
	int				_output;
	std::size_t		_written;
	std::string		_out;
	std::time_t		_lastProgress;	// start, then each byte moved
};

#endif
