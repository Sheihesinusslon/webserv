#include "http/Cgi.hpp"
#include "http/HttpUtils.hpp"
#include "webserv.hpp"

#include <cctype>
#include <cstdlib>
#include <sstream>

static std::string	extensionOf(const std::string &segment)
{
	std::size_t	dot = segment.rfind('.');

	if (dot == std::string::npos || dot == 0)
		return ("");
	return (segment.substr(dot));
}

bool	findCgiTarget(const LocationConfig &location, const std::string &path,
			const std::string &query, CgiTarget &target)
{
	std::size_t	start;
	std::size_t	end;
	std::string	interpreter;

	start = 0;
	while (start < path.size() && path[start] == '/')
	{
		end = path.find('/', start + 1);
		if (end == std::string::npos)
			end = path.size();
		interpreter = location.cgiInterpreter(
				extensionOf(path.substr(start + 1, end - start - 1)));
		if (!interpreter.empty())
		{
			target.interpreter = interpreter;
			target.scriptName = path.substr(0, end);
			target.pathInfo = path.substr(end);
			target.scriptPath = location.resolvePath(target.scriptName);
			target.query = query;
			return (true);
		}
		start = end;
	}
	return (false);
}

static std::string	baseName(const std::string &path)
{
	std::size_t	slash = path.rfind('/');

	return (slash == std::string::npos ? path : path.substr(slash + 1));
}

static std::string	dirName(const std::string &path)
{
	std::size_t	slash = path.rfind('/');

	if (slash == std::string::npos)
		return (".");
	if (slash == 0)
		return ("/");
	return (path.substr(0, slash));
}

static std::string	unbracket(const std::string &host)
{
	if (host.size() >= 2 && host[0] == '[' && host[host.size() - 1] == ']')
		return (host.substr(1, host.size() - 2));
	return (host);
}

// The Host header without its port, or the address the client reached.
static std::string	serverName(const HttpRequest &request, const Client &client)
{
	std::string	host = request.header("host");
	std::size_t	end;

	if (host.empty())
		return (unbracket(client.local.host));
	if (host[0] == '[')
		end = host.find(']') == std::string::npos ? host.size() : host.find(']') + 1;
	else
		end = host.find(':');
	return (unbracket(host.substr(0, end)));
}

static std::string	toString(std::size_t n)
{
	std::ostringstream	out;

	out << n;
	return (out.str());
}

static void	add(std::vector<std::string> &env, const std::string &name,
				const std::string &value)
{
	env.push_back(name + "=" + value);
}

static void	addHeaders(std::vector<std::string> &env, const HttpRequest &request)
{
	std::map<std::string, std::string>::const_iterator	it;
	std::string											name;
	std::size_t											i;

	for (it = request.headers().begin(); it != request.headers().end(); ++it)
	{
		// CONTENT_* carry these; the body is no longer chunked; HTTP_PROXY
		// would set the script's proxy (httpoxy).
		if (it->first == "content-length" || it->first == "content-type"
			|| it->first == "transfer-encoding" || it->first == "proxy")
			continue ;
		name = "HTTP_" + it->first;
		for (i = 0; i < name.size(); i++)
			name[i] = name[i] == '-' ? '_' : std::toupper(name[i]);
		add(env, name, it->second);
	}
}

CgiJob	makeCgiJob(const CgiTarget &target, const HttpRequest &request,
			const Client &client)
{
	CgiJob		job;
	std::string	script;

	script = target.scriptPath;
	if (script.empty() || script[0] != '/')
		script = baseName(script);	// the child runs in the script's directory
	job.argv.push_back(target.interpreter);
	job.argv.push_back(script);
	job.dir = dirName(target.scriptPath);
	add(job.env, "GATEWAY_INTERFACE", "CGI/1.1");
	add(job.env, "SERVER_SOFTWARE", WEBSERV_NAME);
	add(job.env, "SERVER_PROTOCOL", request.version());
	add(job.env, "SERVER_NAME", serverName(request, client));
	add(job.env, "SERVER_PORT", toString(client.local.port));
	add(job.env, "REQUEST_METHOD", request.method());
	add(job.env, "REQUEST_URI", request.target());
	add(job.env, "SCRIPT_NAME", target.scriptName);
	add(job.env, "SCRIPT_FILENAME", script);
	add(job.env, "PATH_INFO",
		target.pathInfo.empty() ? target.scriptName : target.pathInfo);
	add(job.env, "QUERY_STRING", target.query);
	add(job.env, "REMOTE_ADDR", unbracket(client.peer.host));
	add(job.env, "REMOTE_PORT", toString(client.peer.port));
	add(job.env, "REDIRECT_STATUS", "200");
	if (!request.body().empty() || request.hasHeader("content-length")
		|| request.hasHeader("transfer-encoding"))
		add(job.env, "CONTENT_LENGTH", toString(request.body().size()));
	if (request.hasHeader("content-type"))
		add(job.env, "CONTENT_TYPE", request.header("content-type"));
	addHeaders(job.env, request);
	return (job);
}

static bool	allDigits(const std::string &s)
{
	std::size_t	i;

	if (s.empty())
		return (false);
	for (i = 0; i < s.size(); i++)
	{
		if (!std::isdigit(static_cast<unsigned char>(s[i])))
			return (false);
	}
	return (true);
}

static int	statusCode(const std::string &value)
{
	int	code;

	if (value.size() < 3 || !allDigits(value.substr(0, 3))
		|| (value.size() > 3 && value[3] != ' '))
		return (0);
	code = std::atoi(value.substr(0, 3).c_str());
	return (code >= 100 && code <= 599 ? code : 0);
}

// Headers end at the first empty line, "\n\n" or "\r\n\r\n".
static bool	splitOutput(const std::string &output, std::string &head,
				std::string &body)
{
	std::size_t	lf = output.find("\n\n");
	std::size_t	crlf = output.find("\r\n\r\n");

	if (lf == std::string::npos && crlf == std::string::npos)
		return (false);
	if (lf != std::string::npos && (crlf == std::string::npos || lf < crlf))
	{
		head = output.substr(0, lf);
		body = output.substr(lf + 2);
	}
	else
	{
		head = output.substr(0, crlf);
		body = output.substr(crlf + 4);
	}
	return (true);
}

bool	parseCgiOutput(const std::string &output, HttpResponse &response)
{
	std::istringstream	lines;
	std::string			head;
	std::string			body;
	std::string			line;
	std::string			name;
	std::string			value;
	std::string			type;
	std::string			length;
	int					status;
	bool				location;
	std::size_t			colon;

	if (!splitOutput(output, head, body))
		return (false);
	status = 0;
	location = false;
	lines.str(head);
	while (std::getline(lines, line))
	{
		if (!line.empty() && line[line.size() - 1] == '\r')
			line.erase(line.size() - 1);
		colon = line.find(':');
		if (colon == std::string::npos || colon == 0
			|| line.find_first_of(" \t") < colon)
			return (false);
		name = toLower(line.substr(0, colon));
		value = trim(line.substr(colon + 1));
		if (name == "status")
		{
			status = statusCode(value);
			if (status == 0)
				return (false);
		}
		else if (name == "content-type")
			type = value;
		else if (name == "content-length")
			length = value;
		else
		{
			location = location || name == "location";
			response.addHeader(line.substr(0, colon), value);
		}
	}
	if (status == 0 && type.empty() && !location)
		return (false);		// RFC 3875 6.2: at least one of the three
	if (!length.empty())
	{
		if (!allDigits(length) || std::strtoul(length.c_str(), NULL, 10) > body.size())
			return (false);	// the script stopped before its own Content-Length
		body.resize(std::strtoul(length.c_str(), NULL, 10));
	}
	if (status == 0)
		status = location ? 302 : 200;
	response.setStatus(status);
	response.setBody(body, type);
	return (true);
}
