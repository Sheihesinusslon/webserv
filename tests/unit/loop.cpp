#include "webserv.hpp"
#include "config/Config.hpp"
#include "net/EventLoop.hpp"

#include <algorithm>
#include <arpa/inet.h>
#include <cerrno>
#include <csignal>
#include <dirent.h>
#include <fcntl.h>
#include <fstream>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <netinet/in.h>
#include <sstream>
#include <string>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include <vector>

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

static void	checkCount(const std::string &name, std::size_t got, std::size_t want)
{
	if (got == want)
		check(name, true);
	else
	{
		std::cout << "KO   " << name << " (want " << want << ", got " << got
			<< ")" << std::endl;
		g_failed++;
	}
}

static int	connectTo(int port)
{
	struct sockaddr_in	addr;
	struct timeval		timeout;
	int					fd;

	fd = socket(AF_INET, SOCK_STREAM, 0);
	if (fd < 0)
		return (-1);
	timeout.tv_sec = 2;
	timeout.tv_usec = 0;
	setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
	std::memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_port = htons(port);
	addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	if (connect(fd, reinterpret_cast<struct sockaddr *>(&addr), sizeof(addr)) < 0)
	{
		close(fd);
		return (-1);
	}
	return (fd);
}

static void	spin(EventLoop &loop, int times)
{
	while (times-- > 0)
		loop.runOnce(50);
}

static std::string	readAll(int fd)
{
	std::string	out;
	char		buf[4096];
	ssize_t		n;

	while ((n = recv(fd, buf, sizeof(buf), 0)) > 0)
		out.append(buf, static_cast<std::size_t>(n));
	return (out);
}

static bool	sendAll(int fd, const std::string &data)
{
	return (send(fd, data.data(), data.size(), 0)
		== static_cast<ssize_t>(data.size()));
}

static std::string	readNow(int fd)
{
	std::string	out;
	char		buf[4096];
	ssize_t		n;

	while ((n = recv(fd, buf, sizeof(buf), MSG_DONTWAIT)) > 0)
		out.append(buf, static_cast<std::size_t>(n));
	return (out);
}

// Cut a byte stream into whole responses, framed by Content-Length.
static std::vector<std::string>	splitResponses(std::string stream)
{
	std::vector<std::string>	responses;
	std::size_t					headersEnd;
	std::size_t					field;
	std::size_t					length;

	while ((headersEnd = stream.find("\r\n\r\n")) != std::string::npos)
	{
		field = stream.find("Content-Length: ");
		if (field == std::string::npos || field > headersEnd)
			break ;
		length = std::strtoul(stream.c_str() + field + 16, NULL, 10);
		if (stream.size() < headersEnd + 4 + length)
			break ;
		responses.push_back(stream.substr(0, headersEnd + 4 + length));
		stream.erase(0, headersEnd + 4 + length);
	}
	return (responses);
}

static bool	hasStatus(const std::string &response, const std::string &status)
{
	return (response.compare(0, 9 + status.size(), "HTTP/1.1 " + status) == 0);
}

static bool	hasHeader(const std::string &response, const std::string &line)
{
	return (response.find("\r\n" + line + "\r\n") != std::string::npos);
}

static void	testOpen(const Config &config)
{
	EventLoop	loop(config);
	EventLoop	second(config);

	std::cout << "-- open" << std::endl;
	check("open() succeeds", loop.open());
	checkCount("one socket per listener", loop.listenerCount(), 2);
	checkCount("no connections yet", loop.connectionCount(), 0);
	check("idle runOnce returns true", loop.runOnce(10));
	check("second loop on the same ports fails", !second.open());
	check("failure names the reason",
		second.error().find("Address already in use") != std::string::npos);
	checkCount("failed open leaves no sockets", second.listenerCount(), 0);
}

static void	testAcceptAndClose(const Config &config)
{
	EventLoop	loop(config);
	int			client;

	std::cout << "-- accept and disconnect" << std::endl;
	loop.open();
	client = connectTo(8800);
	check("client connected", client >= 0);
	spin(loop, 2);
	checkCount("connection accepted", loop.connectionCount(), 1);
	close(client);
	spin(loop, 2);
	checkCount("hang-up removes the connection", loop.connectionCount(), 0);
	check("loop still alive after disconnect", loop.runOnce(10));
}

static void	testRequestResponse(const Config &config)
{
	EventLoop	loop(config);
	std::string	reply;
	int			client;

	std::cout << "-- request / response" << std::endl;
	loop.open();
	client = connectTo(8801);
	spin(loop, 2);
	check("client on the loopback-only listener accepted",
		loop.connectionCount() == 1);
	check("request sent", sendAll(client,
			"GET / HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n"));
	spin(loop, 4);
	reply = readAll(client);
	check("status line", hasStatus(reply, "200 OK\r\n"));
	checkCount("one whole response, Content-Length matches the body",
		splitResponses(reply).size(), 1);
	check("answer says it closes", hasHeader(reply, "Connection: close"));
	checkCount("server closed after Connection: close", loop.connectionCount(), 0);
	close(client);
}

static void	testHalfClose(const Config &config)
{
	EventLoop	loop(config);
	std::string	reply;
	int			client;

	std::cout << "-- client half-closes after the request" << std::endl;
	loop.open();
	client = connectTo(8800);
	spin(loop, 2);
	sendAll(client, "GET / HTTP/1.0\r\n\r\n");
	shutdown(client, SHUT_WR);
	spin(loop, 4);
	reply = readAll(client);
	check("response still delivered", hasStatus(reply, "200"));
	checkCount("closed once the response is sent", loop.connectionCount(), 0);
	close(client);
}

static void	testPartialRequest(const Config &config)
{
	EventLoop	loop(config);
	std::string	reply;
	char		probe;
	int			client;

	std::cout << "-- request arriving in pieces" << std::endl;
	loop.open();
	client = connectTo(8800);
	spin(loop, 2);
	sendAll(client, "GET / HTT");
	spin(loop, 3);
	checkCount("half a request line: connection kept", loop.connectionCount(), 1);
	check("half a request line: nothing sent back",
		recv(client, &probe, 1, MSG_DONTWAIT) < 0);
	sendAll(client, "P/1.1\r\nHost: x\r\n");
	spin(loop, 3);
	checkCount("headers not finished: still waiting", loop.connectionCount(), 1);
	sendAll(client, "\r\n");
	spin(loop, 4);
	reply = readNow(client);
	check("final CRLF completes the request", hasStatus(reply, "200"));
	close(client);
}

static void	testManyClients(const Config &config)
{
	EventLoop	loop(config);
	int			clients[6];
	int			served;
	int			i;

	std::cout << "-- several clients at once" << std::endl;
	loop.open();
	for (i = 0; i < 6; i++)
		clients[i] = connectTo(i % 2 ? 8800 : 8801);
	spin(loop, 4);
	checkCount("all six accepted", loop.connectionCount(), 6);
	for (i = 0; i < 6; i++)
		sendAll(clients[i],
			"GET / HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n");
	spin(loop, 8);
	served = 0;
	for (i = 0; i < 6; i++)
	{
		if (hasStatus(readAll(clients[i]), "200"))
			served++;
		close(clients[i]);
	}
	checkCount("all six served", served, 6);
	spin(loop, 2);
	checkCount("all six closed", loop.connectionCount(), 0);
}

static void	testIdleTimeout(const Config &config)
{
	EventLoop	loop(config);
	int			client;

	std::cout << "-- idle timeout" << std::endl;
	loop.open();
	client = connectTo(8800);
	spin(loop, 2);
	checkCount("silent client accepted", loop.connectionCount(), 1);
	loop.setIdleTimeout(0);
	usleep(1100000);
	spin(loop, 1);
	checkCount("silent client dropped after the timeout", loop.connectionCount(), 0);
	close(client);
}

static void	testStop(const Config &config)
{
	EventLoop	loop(config);

	std::cout << "-- stop" << std::endl;
	loop.open();
	check("not stopped initially", !EventLoop::stopRequested());
	EventLoop::requestStop();
	check("stop flag visible", EventLoop::stopRequested());
	check("run() returns 0 once stop is requested", loop.run() == 0);
	checkCount("run() released the sockets", loop.listenerCount(), 0);
}

static void	testOverlap(void)
{
	Config		config;
	std::string	reply;
	int			client;

	std::cout << "-- wildcard and specific address on one port" << std::endl;
	if (!config.load("tests/configs/valid/listen_overlap.conf"))
	{
		check("load listen_overlap.conf", false);
		return ;
	}
	EventLoop	loop(config);
	check("open() succeeds", loop.open());
	checkCount("one socket for the shared port, one for the other",
		loop.listenerCount(), 2);
	client = connectTo(8710);
	check("loopback client reaches the wildcard socket", client >= 0);
	sendAll(client,
		"GET / HTTP/1.1\r\nHost: b.test\r\nConnection: close\r\n\r\n");
	spin(loop, 4);
	reply = readAll(client);
	check("and is answered", hasStatus(reply, "200"));
	close(client);
}

static void	testKeepAlive(const Config &config)
{
	EventLoop					loop(config);
	std::vector<std::string>	replies;
	int							client;

	std::cout << "-- keep-alive: several requests on one connection" << std::endl;
	loop.open();
	client = connectTo(8800);
	spin(loop, 2);
	sendAll(client, "GET /a HTTP/1.1\r\nHost: x\r\n\r\n");
	spin(loop, 4);
	replies = splitResponses(readNow(client));
	checkCount("first request answered", replies.size(), 1);
	check("HTTP/1.1 stays open by default",
		!replies.empty() && hasHeader(replies[0], "Connection: keep-alive"));
	checkCount("connection kept", loop.connectionCount(), 1);
	sendAll(client, "GET /b HTTP/1.1\r\nHost: x\r\n\r\n");
	spin(loop, 4);
	checkCount("second request on the same connection answered",
		splitResponses(readNow(client)).size(), 1);
	sendAll(client, "GET /c HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n");
	spin(loop, 4);
	checkCount("Connection: close answered", splitResponses(readNow(client)).size(), 1);
	checkCount("and then closed", loop.connectionCount(), 0);
	close(client);
}

static void	testPipelined(const Config &config)
{
	EventLoop					loop(config);
	std::vector<std::string>	replies;
	int							client;

	std::cout << "-- pipelining: three requests in one write" << std::endl;
	loop.open();
	client = connectTo(8800);
	spin(loop, 2);
	sendAll(client, "GET /1 HTTP/1.1\r\nHost: x\r\n\r\n"
		"GET /2 HTTP/1.1\r\nHost: x\r\n\r\n"
		"GET /3 HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n");
	spin(loop, 10);
	replies = splitResponses(readAll(client));
	checkCount("three answers", replies.size(), 3);
	check("in order: the last one closes", replies.size() == 3
		&& hasHeader(replies[0], "Connection: keep-alive")
		&& hasHeader(replies[1], "Connection: keep-alive")
		&& hasHeader(replies[2], "Connection: close"));
	checkCount("closed after the last", loop.connectionCount(), 0);
	close(client);
}

static void	testHttp10(const Config &config)
{
	EventLoop	loop(config);
	std::string	reply;
	int			client;

	std::cout << "-- HTTP/1.0 closes unless asked to stay" << std::endl;
	loop.open();
	client = connectTo(8800);
	spin(loop, 2);
	sendAll(client, "GET / HTTP/1.0\r\n\r\n");
	spin(loop, 4);
	reply = readAll(client);
	check("HTTP/1.0 answered", hasStatus(reply, "200"));
	check("HTTP/1.0 answer says close", hasHeader(reply, "Connection: close"));
	checkCount("HTTP/1.0 connection closed", loop.connectionCount(), 0);
	close(client);
	client = connectTo(8800);
	spin(loop, 2);
	sendAll(client, "GET / HTTP/1.0\r\nConnection: keep-alive\r\n\r\n");
	spin(loop, 4);
	reply = readNow(client);
	check("HTTP/1.0 keep-alive answered",
		hasHeader(reply, "Connection: keep-alive"));
	checkCount("HTTP/1.0 keep-alive connection kept", loop.connectionCount(), 1);
	close(client);
}

static void	testRefused(const Config &config)
{
	EventLoop					loop(config);
	std::vector<std::string>	replies;
	int							client;

	std::cout << "-- refused requests close the connection" << std::endl;
	loop.open();
	client = connectTo(8800);
	spin(loop, 2);
	sendAll(client, "GET / HTTP/1.1\r\n\r\n"
		"GET / HTTP/1.1\r\nHost: x\r\n\r\n");
	spin(loop, 6);
	replies = splitResponses(readAll(client));
	check("HTTP/1.1 without Host: 400",
		!replies.empty() && hasStatus(replies[0], "400"));
	checkCount("what followed it is not answered", replies.size(), 1);
	checkCount("400 closes", loop.connectionCount(), 0);
	close(client);
	client = connectTo(8800);
	spin(loop, 2);
	sendAll(client, "POST / HTTP/1.1\r\nHost: x\r\nContent-Length: 2000000\r\n\r\n");
	spin(loop, 4);
	check("body over client_max_body_size: 413 before the body is sent",
		hasStatus(readAll(client), "413"));
	checkCount("413 closes", loop.connectionCount(), 0);
	close(client);
}

static void	testRequestDeadline(const Config &config)
{
	EventLoop	loop(config);
	std::string	request;
	std::string	reply;
	std::size_t	i;
	int			client;

	std::cout << "-- request deadline: 408 for a client too slow to finish"
		<< std::endl;
	loop.open();
	loop.setRequestTimeout(0);
	client = connectTo(8800);
	spin(loop, 2);
	request = "GET / HTTP/1.1\r\nHost: x\r\nX-Slow: aaaaaaaaaaaaaaaaaaaaaaaa\r\n";
	for (i = 0; i < request.size() && reply.empty(); i++)
	{
		sendAll(client, request.substr(i, 1));
		usleep(100000);
		spin(loop, 2);
		reply = readNow(client);
	}
	check("trickling client gets 408 before it finishes",
		i < request.size() && hasStatus(reply, "408"));
	check("408 says it closes", hasHeader(reply, "Connection: close"));
	checkCount("and is closed", loop.connectionCount(), 0);
	close(client);
}

static void	testIdleKeepAlive(const Config &config)
{
	EventLoop	loop(config);
	int			client;

	std::cout << "-- idle keep-alive connection: closed without an answer"
		<< std::endl;
	loop.open();
	loop.setRequestTimeout(0);
	client = connectTo(8800);
	spin(loop, 2);
	sendAll(client, "GET / HTTP/1.1\r\nHost: x\r\n\r\n");
	spin(loop, 4);
	checkCount("request answered", splitResponses(readNow(client)).size(), 1);
	loop.setIdleTimeout(0);
	usleep(1100000);
	spin(loop, 1);
	checkCount("silent after its answer: dropped", loop.connectionCount(), 0);
	check("no 408 for a request never started", readAll(client).empty());
	close(client);
}

static void	testHalfClosePipelined(const Config &config)
{
	EventLoop	loop(config);
	int			client;

	std::cout << "-- half-close after pipelined or unfinished requests" << std::endl;
	loop.open();
	client = connectTo(8800);
	spin(loop, 2);
	sendAll(client, "GET /1 HTTP/1.1\r\nHost: x\r\n\r\n"
		"GET /2 HTTP/1.1\r\nHost: x\r\n\r\n");
	shutdown(client, SHUT_WR);
	spin(loop, 8);
	checkCount("both pipelined requests answered",
		splitResponses(readAll(client)).size(), 2);
	checkCount("then closed", loop.connectionCount(), 0);
	close(client);
	client = connectTo(8800);
	spin(loop, 2);
	sendAll(client, "GET / HTT");
	shutdown(client, SHUT_WR);
	spin(loop, 4);
	checkCount("unfinished request can never complete: closed",
		loop.connectionCount(), 0);
	check("without an answer", readAll(client).empty());
	close(client);
}

// ---- resilience (#16) -------------------------------------------------------

static std::size_t	openFds(void)
{
	std::size_t	count;
	DIR			*dir;

	count = 0;
	dir = opendir("/proc/self/fd");
	if (dir == NULL)
		return (0);
	while (readdir(dir) != NULL)
		count++;
	closedir(dir);
	return (count);
}

static std::size_t	residentKb(void)
{
	std::ifstream	statm("/proc/self/statm");
	std::size_t		size;
	std::size_t		resident;

	if (!(statm >> size >> resident))
		return (0);
	return (resident * (sysconf(_SC_PAGESIZE) / 1024));
}

static double	nowMs(void)
{
	struct timeval	now;

	gettimeofday(&now, NULL);
	return (now.tv_sec * 1000.0 + now.tv_usec / 1000.0);
}

// Push data from a non-blocking client while the loop runs, the way a real
// client and server run side by side. Stops when everything is sent, when the
// server stopped taking bytes for a while, or when send() fails (the server
// closed), or after 5 s so that a regression fails instead of hanging.
// Returns the bytes the kernel accepted.
static std::size_t	pump(EventLoop &loop, int fd, const std::string &block,
						std::size_t limit, bool &failed)
{
	std::size_t	total;
	double		deadline;
	int			stalled;
	ssize_t		n;

	total = 0;
	stalled = 0;
	failed = false;
	deadline = nowMs() + 5000;
	fcntl(fd, F_SETFL, O_NONBLOCK);
	while (total < limit && stalled < 200 && nowMs() < deadline)
	{
		n = send(fd, block.data(), std::min(block.size(), limit - total),
				MSG_DONTWAIT | MSG_NOSIGNAL);
		if (n > 0)
		{
			total += static_cast<std::size_t>(n);
			stalled = 0;
		}
		else if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK)
		{
			failed = true;
			break ;
		}
		else
			stalled++;
		loop.runOnce(0);
	}
	fcntl(fd, F_SETFL, 0);
	return (total);
}

static void	testLargeUpload(const Config &config)
{
	EventLoop	loop(config);
	std::size_t	size;
	std::size_t	sent;
	bool		failed;
	int			client;

	std::cout << "-- 12 MB upload across many reads" << std::endl;
	loop.open();
	client = connectTo(8800);
	spin(loop, 2);
	size = 12 * 1024 * 1024;
	std::ostringstream	head;
	head << "POST /upload HTTP/1.1\r\nHost: x\r\nConnection: close\r\n"
		<< "Content-Length: " << size << "\r\n\r\n";
	sendAll(client, head.str());
	sent = pump(loop, client, std::string(65536, 'u'), size, failed);
	checkCount("whole body taken", sent, size);
	for (int i = 0; i < 2000 && loop.connectionCount() > 0; i++)
		loop.runOnce(10);		// what is still in the socket buffers
	check("answered 200", hasStatus(readAll(client), "200"));
	checkCount("then closed", loop.connectionCount(), 0);
	close(client);
}

static void	testBackPressure(const Config &config)
{
	EventLoop	loop(config);
	std::string	block;
	std::size_t	before;
	std::size_t	sent;
	bool		failed;
	int			client;

	std::cout << "-- back-pressure: pipelining without reading the answers"
		<< std::endl;
	loop.open();
	client = connectTo(8800);
	spin(loop, 2);
	while (block.size() < 65536)
		block += "GET / HTTP/1.1\r\nHost: x\r\n\r\n";
	before = residentKb();
	sent = pump(loop, client, block, 256u * 1024 * 1024, failed);
	check("the server stops reading (client blocked well before 256 MB)",
		!failed && sent < 64u * 1024 * 1024);
	check("server memory stays flat (< 16 MB growth)",
		residentKb() < before + 16 * 1024);
	checkCount("the client is kept, it did nothing wrong",
		loop.connectionCount(), 1);
	check("its answers are there to read",
		hasStatus(readNow(client), "200"));
	close(client);
	spin(loop, 4);
	checkCount("closed once the client goes", loop.connectionCount(), 0);
}

static void	testEndlessHeader(const Config &config)
{
	EventLoop	loop(config);
	std::size_t	before;
	std::size_t	sent;
	bool		failed;
	int			client;

	std::cout << "-- a header that never ends: dropped, memory flat" << std::endl;
	loop.open();
	client = connectTo(8800);
	spin(loop, 2);
	sendAll(client, "GET / HTTP/1.1\r\nHost: x\r\nX-Endless: ");
	before = residentKb();
	sent = pump(loop, client, std::string(65536, 'a'), 1024u * 1024 * 1024,
			failed);
	spin(loop, 2);
	check("dropped long before 1 GB", sent < 64u * 1024 * 1024);
	check("server memory stays flat (< 16 MB growth)",
		residentKb() < before + 16 * 1024);
	checkCount("connection closed", loop.connectionCount(), 0);
	close(client);
}

static void	testOutOfFds(const Config &config)
{
	EventLoop			loop(config);
	std::vector<int>	fillers;
	struct rlimit		saved;
	struct rlimit		low;
	std::string			reply;
	double				start;
	int					first;
	int					waiting;
	int					fd;

	std::cout << "-- out of fds: accept() fails, the server keeps serving"
		<< std::endl;
	loop.open();
	first = connectTo(8800);
	spin(loop, 2);
	getrlimit(RLIMIT_NOFILE, &saved);
	low = saved;
	low.rlim_cur = openFds() + 16;
	setrlimit(RLIMIT_NOFILE, &low);
	while ((fd = dup(0)) >= 0)
		fillers.push_back(fd);
	close(fillers.back());
	fillers.pop_back();
	waiting = connectTo(8800);		// takes the last fd; the server has none left
	check("table full, a client waits in the backlog", waiting >= 0);
	spin(loop, 2);
	start = nowMs();
	spin(loop, 4);
	check("no busy loop on the readable listener (accept retried once per quiet poll)",
		nowMs() - start >= 90);
	sendAll(first, "GET / HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n");
	spin(loop, 4);
	check("the client already in is still served",
		hasStatus(readAll(first), "200"));
	close(first);
	spin(loop, 2);
	checkCount("its fd went to the waiting client", loop.connectionCount(), 1);
	sendAll(waiting, "GET / HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n");
	spin(loop, 4);
	check("which is served too", hasStatus(readAll(waiting), "200"));
	close(waiting);
	for (std::size_t i = 0; i < fillers.size(); i++)
		close(fillers[i]);
	setrlimit(RLIMIT_NOFILE, &saved);
	spin(loop, 2);
	checkCount("all closed", loop.connectionCount(), 0);
}

static void	testBurstNoLeaks(const Config &config)
{
	EventLoop	loop(config);
	std::string	flood;
	std::size_t	before;
	int			client;
	int			i;

	std::cout << "-- burst of clients leaving at every stage: no fd leak"
		<< std::endl;
	loop.open();
	before = openFds();
	while (flood.size() < 200000)
		flood += "GET / HTTP/1.1\r\nHost: x\r\n\r\n";
	for (i = 0; i < 200; i++)
	{
		client = connectTo(i % 2 ? 8800 : 8801);
		spin(loop, 1);
		if (i % 4 == 1)
			sendAll(client, "GET / HT");				// mid-request
		else if (i % 4 == 2)
		{
			fcntl(client, F_SETFL, O_NONBLOCK);		// mid-response: many
			send(client, flood.data(), flood.size(), MSG_NOSIGNAL);	// answers, none read
			spin(loop, 3);
		}
		else if (i % 4 == 3)
		{
			sendAll(client, "GET / HTTP/1.1\r\nHost: x\r\n\r\n");
			spin(loop, 2);
			readNow(client);
		}
		close(client);
	}
	for (i = 0; i < 40 && loop.connectionCount() > 0; i++)
		loop.runOnce(10);
	checkCount("every connection closed", loop.connectionCount(), 0);
	checkCount("fd count back to where it was", openFds(), before);
}

int	main(void)
{
	Config	config;

	signal(SIGPIPE, SIG_IGN);
	if (!config.load("tests/configs/valid/loop.conf"))
	{
		std::cout << "KO   load loop.conf: " << config.error() << std::endl;
		return (1);
	}
	testOpen(config);
	testAcceptAndClose(config);
	testRequestResponse(config);
	testHalfClose(config);
	testPartialRequest(config);
	testManyClients(config);
	testIdleTimeout(config);
	testStop(config);
	testOverlap();
	testKeepAlive(config);
	testPipelined(config);
	testHttp10(config);
	testRefused(config);
	testRequestDeadline(config);
	testIdleKeepAlive(config);
	testHalfClosePipelined(config);
	testLargeUpload(config);
	testBackPressure(config);
	testEndlessHeader(config);
	testOutOfFds(config);
	testBurstNoLeaks(config);
	std::cout << "unit passed: " << g_passed << "   failed: " << g_failed
		<< std::endl;
	return (g_failed == 0 ? 0 : 1);
}
