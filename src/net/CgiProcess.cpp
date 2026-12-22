#include "net/CgiProcess.hpp"
#include "webserv.hpp"

#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <iostream>
#include <sys/wait.h>
#include <unistd.h>

static void	closeIfOpen(int fd)
{
	if (fd >= 0)
		::close(fd);
}

static void	closePipes(int stdinPipe[2], int stdoutPipe[2])
{
	closeIfOpen(stdinPipe[0]);
	closeIfOpen(stdinPipe[1]);
	closeIfOpen(stdoutPipe[0]);
	closeIfOpen(stdoutPipe[1]);
}

static void	toArray(const std::vector<std::string> &strings,
				std::vector<char *> &array)
{
	std::size_t	i;

	for (i = 0; i < strings.size(); i++)
		array.push_back(const_cast<char *>(strings[i].c_str()));
	array.push_back(NULL);
}

CgiProcess::CgiProcess(unsigned long id)
	: _id(id),
	  _pid(-1),
	  _state(Running),
	  _input(-1),
	  _output(-1),
	  _written(0),
	  _out(""),
	  _lastProgress(0)
{
}

CgiProcess::~CgiProcess()
{
	closeInput();
	closeOutput();
	if (_pid > 0)
	{
		kill(_pid, SIGKILL);
		waitpid(_pid, NULL, 0);
	}
}

bool	CgiProcess::start(const CgiJob &job, const std::vector<int> &inherited)
{
	std::vector<char *>	argv;
	std::vector<char *>	envp;
	int					stdinPipe[2];
	int					stdoutPipe[2];

	if (job.argv.empty() || _pid != -1)
		return (false);

	toArray(job.argv, argv);
	toArray(job.env, envp);
	stdinPipe[0] = -1;
	stdinPipe[1] = -1;
	stdoutPipe[0] = -1;
	stdoutPipe[1] = -1;
	if (pipe(stdinPipe) < 0 || pipe(stdoutPipe) < 0
		|| fcntl(stdinPipe[1], F_SETFL, O_NONBLOCK) < 0
		|| fcntl(stdoutPipe[0], F_SETFL, O_NONBLOCK) < 0)
	{
		closePipes(stdinPipe, stdoutPipe);
		return (false);
	}
	std::cout.flush();	// or the child's exit would print it a second time
	_pid = fork();
	if (_pid < 0)
	{
		_pid = -1;
		closePipes(stdinPipe, stdoutPipe);
		return (false);
	}
	if (_pid == 0)
		execChild(job, inherited, stdinPipe, stdoutPipe, argv, envp);
	::close(stdinPipe[0]);
	::close(stdoutPipe[1]);
	_input = stdinPipe[1];
	_output = stdoutPipe[0];
	_lastProgress = std::time(NULL);
	return (true);
}

void	CgiProcess::execChild(const CgiJob &job, const std::vector<int> &inherited,
			int stdinPipe[2], int stdoutPipe[2],
			std::vector<char *> &argv, std::vector<char *> &envp)
{
	std::size_t	i;

	if (dup2(stdinPipe[0], STDIN_FILENO) < 0
		|| dup2(stdoutPipe[1], STDOUT_FILENO) < 0)
		std::exit(1);
	for (i = 0; i < 2; i++)
	{
		if (stdinPipe[i] > STDERR_FILENO)
			::close(stdinPipe[i]);
		if (stdoutPipe[i] > STDERR_FILENO)
			::close(stdoutPipe[i]);
	}
	for (i = 0; i < inherited.size(); i++)
	{
		if (inherited[i] > STDERR_FILENO)
			::close(inherited[i]);
	}
	signal(SIGPIPE, SIG_DFL);
	if (!job.dir.empty() && chdir(job.dir.c_str()) < 0)
		std::exit(1);
	execve(argv[0], &argv[0], &envp[0]);
	std::exit(1);
}

unsigned long	CgiProcess::id() const
{
	return (_id);
}

int	CgiProcess::input() const
{
	return (_input);
}

int	CgiProcess::output() const
{
	return (_output);
}

void	CgiProcess::writeSome(const std::string &body)
{
	ssize_t	written;

	if (_input < 0)
		return ;
	if (_written < body.size())
	{
		written = write(_input, body.data() + _written, body.size() - _written);
		if (written <= 0)
		{
			closeInput();
			return ;
		}
		_written += static_cast<std::size_t>(written);
		_lastProgress = std::time(NULL);
	}
	if (_written >= body.size())
		closeInput();
}

void	CgiProcess::closeInput()
{
	closeIfOpen(_input);
	_input = -1;
}

bool	CgiProcess::readSome()
{
	char	chunk[CGI_CHUNK_SIZE];
	ssize_t	received;

	if (_output < 0)
		return (false);
	received = read(_output, chunk, sizeof(chunk));
	if (received <= 0)
	{
		closeOutput();
		return (false);
	}
	_out.append(chunk, static_cast<std::size_t>(received));
	_lastProgress = std::time(NULL);
	return (true);
}

void	CgiProcess::closeOutput()
{
	closeIfOpen(_output);
	_output = -1;
}

std::string	&CgiProcess::outputData()
{
	return (_out);
}

CgiProcess::State	CgiProcess::reap()
{
	int		status;
	pid_t	done;

	if (_pid <= 0)
		return (_state);
	status = 0;
	done = waitpid(_pid, &status, WNOHANG);
	if (done == 0)
		return (Running);
	_pid = -1;
	if (done > 0 && WIFSIGNALED(status))
		_state = Crashed;
	else
		_state = Exited;
	return (_state);
}

bool	CgiProcess::stalledLongerThan(int seconds) const
{
	return (_pid > 0 && std::time(NULL) - _lastProgress > seconds);
}
