#include "net/Connection.hpp"

#include <fcntl.h>
#include <iostream>
#include <poll.h>
#include <string>
#include <sys/socket.h>
#include <unistd.h>

static int	g_passed = 0;
static int	g_failed = 0;

static void	check(const std::string &name, bool condition)
{
	std::cout << (condition ? "OK   " : "KO   ") << name << std::endl;
	if (condition)
		g_passed++;
	else
		g_failed++;
}

// A response much larger than the socket buffer: sent over many POLLOUTs, each
// sendSome() taking only what fits, with the reader draining in between.
static void	testLargeResponse(void)
{
	int				pair[2];
	int				size;
	std::string		response;
	std::string		received;
	char			buf[65536];
	struct pollfd	fds[2];
	int				writes;
	ssize_t			n;
	bool			ok;

	std::cout << "-- 12 MB response, socket buffer far smaller" << std::endl;
	if (socketpair(AF_UNIX, SOCK_STREAM, 0, pair) != 0)
	{
		check("socketpair", false);
		return ;
	}
	fcntl(pair[0], F_SETFL, O_NONBLOCK);	// as the loop does for every client
	size = 16384;
	setsockopt(pair[0], SOL_SOCKET, SO_SNDBUF, &size, sizeof(size));
	for (int i = 0; response.size() < 12u * 1024 * 1024; i++)
		response += static_cast<char>('a' + i % 26);
	{
		Connection	connection(pair[0], Client());

		connection.queue(response);
		check("output pending", connection.wantsWrite());
		check("back-pressure: no reading while an answer is pending",
			!connection.wantsRead());
		writes = 0;
		ok = true;
		while (ok && (connection.wantsWrite() || received.size() < response.size()))
		{
			fds[0].fd = pair[0];
			fds[0].events = connection.wantsWrite() ? POLLOUT : 0;
			fds[1].fd = pair[1];
			fds[1].events = POLLIN;
			if (poll(fds, 2, 2000) <= 0)
				ok = false;
			else
			{
				if ((fds[0].revents & POLLOUT) && connection.sendSome())
					writes++;
				if (fds[1].revents & POLLIN)
				{
					n = recv(pair[1], buf, sizeof(buf), 0);
					if (n > 0)
						received.append(buf, static_cast<std::size_t>(n));
					else
						ok = false;
				}
			}
		}
		check("every byte arrives, in order", ok && received == response);
		check("over many writes (> 100)", writes > 100);
		check("nothing left to send", !connection.wantsWrite());
		check("reading resumes once it is sent", connection.wantsRead());
		connection.queue("next");
		check("a new answer after a finished one is pending",
			connection.wantsWrite() && connection.sendSome()
			&& !connection.wantsWrite());
	}
	close(pair[1]);
}

static void	testFinished(void)
{
	int	pair[2];

	std::cout << "-- when a connection is finished" << std::endl;
	if (socketpair(AF_UNIX, SOCK_STREAM, 0, pair) != 0)
	{
		check("socketpair", false);
		return ;
	}
	{
		Connection	connection(pair[0], Client());

		check("fresh: not finished", !connection.finished());
		connection.queue("bye");
		connection.markClose();
		check("close asked, answer unsent: not finished", !connection.finished());
		check("sent", connection.sendSome());
		check("close asked, answer sent: finished", connection.finished());
	}
	{
		Connection	connection(pair[1], Client());

		connection.stopReading();
		check("half-closed with nothing owed: finished", connection.finished());
		check("half-closed: never read again", !connection.wantsRead());
	}
	check("the destructor closed both fds",
		write(pair[0], "x", 1) < 0 && write(pair[1], "x", 1) < 0);
}

int	main(void)
{
	testLargeResponse();
	testFinished();
	std::cout << "unit passed: " << g_passed << "   failed: " << g_failed
		<< std::endl;
	return (g_failed == 0 ? 0 : 1);
}
