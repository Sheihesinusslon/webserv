#include "config/Config.hpp"
#include "config/ConfigParser.hpp"
#include "config/ConfigTokenizer.hpp"
#include "webserv.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>

static std::string	toLower(const std::string &text)
{
	std::string	out;
	std::size_t	i;

	out = text;
	for (i = 0; i < out.size(); i++)
		out[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(out[i])));
	return (out);
}

static std::string	stripPort(const std::string &hostHeader)
{
	std::string	host;
	std::size_t	colon;

	host = hostHeader;
	if (!host.empty() && host[0] == '[')
	{
		colon = host.find(']');
		if (colon == std::string::npos)
			return (host);
		colon++;
		if (colon < host.size() && host[colon] == ':')
			host.erase(colon);
		return (host);
	}
	colon = host.rfind(':');
	if (colon != std::string::npos)
		host.erase(colon);
	return (host);
}

static std::string	toString(int value)
{
	std::ostringstream	out;

	out << value;
	return (out.str());
}

static std::string	pathProblem(const std::string &path, bool directory,
						int mode, const std::string &denied)
{
	struct stat	info;

	if (path.empty())
		return ("");
	if (stat(path.c_str(), &info) != 0)
		return ("not found");
	if (directory && !S_ISDIR(info.st_mode))
		return ("is not a directory");
	if (!directory && !S_ISREG(info.st_mode))
		return ("is not a regular file");
	if (access(path.c_str(), mode) != 0)
		return (denied);
	return ("");
}

static std::string	serverLabel(const ServerConfig &server)
{
	if (!server.serverNames.empty())
		return (server.serverNames[0]);
	return (server.listens[0].key());
}

Config::Config()
{
}

const std::vector<ServerConfig>	&Config::servers() const
{
	return (_servers);
}

const std::vector<Listener>	&Config::listeners() const
{
	return (_listeners);
}

const std::string	&Config::error() const
{
	return (_error);
}

const std::vector<std::string>	&Config::warnings() const
{
	return (_warnings);
}

bool	Config::load(const std::string &path)
{
	ConfigTokenizer	tokenizer;
	ConfigParser	parser;

	_servers.clear();
	_listeners.clear();
	_error.clear();
	_warnings.clear();
	if (!tokenizer.tokenize(path))
	{
		_error = tokenizer.error();
		return (false);
	}
	if (!parser.parse(tokenizer.tokens(), _servers))
	{
		_error = path + ": " + parser.error();
		return (false);
	}
	normalizeNames();
	if (!resolveListens(path) || !validate(path))
		return (false);
	inherit();
	collectListeners();
	checkPaths(path);
	return (true);
}

bool	Config::resolveListens(const std::string &path)
{
	std::vector<Listener>	unique;
	std::string				error;
	std::size_t				i;
	std::size_t				j;

	for (i = 0; i < _servers.size(); i++)
	{
		unique.clear();
		for (j = 0; j < _servers[i].listens.size(); j++)
		{
			Listener	listener = _servers[i].listens[j];

			if (!listener.resolve(error))
			{
				_error = path + ": " + error;
				return (false);
			}
			if (std::find(unique.begin(), unique.end(), listener) == unique.end())
				unique.push_back(listener);
		}
		_servers[i].listens = unique;
	}
	return (true);
}

bool	Config::validate(const std::string &path)
{
	std::size_t	i;
	std::size_t	j;
	std::size_t	k;

	for (i = 0; i < _servers.size(); i++)
	{
		if (_servers[i].listens.empty())
		{
			_error = path + ": server block has no 'listen' directive";
			return (false);
		}
		for (j = 0; j < _servers[i].locations.size(); j++)
		{
			for (k = j + 1; k < _servers[i].locations.size(); k++)
			{
				if (_servers[i].locations[j].path
					== _servers[i].locations[k].path)
				{
					_error = path + ": duplicate location '"
						+ _servers[i].locations[j].path + "'";
					return (false);
				}
			}
		}
	}
	return (checkServerCollisions(path));
}

bool	Config::checkServerCollisions(const std::string &path)
{
	std::size_t	i;
	std::size_t	j;
	std::size_t	l;
	std::size_t	n;

	for (i = 0; i < _servers.size(); i++)
	{
		for (j = i + 1; j < _servers.size(); j++)
		{
			for (l = 0; l < _servers[i].listens.size(); l++)
			{
				if (!_servers[j].listensOn(_servers[i].listens[l]))
					continue;
				if (_servers[i].serverNames.empty()
					&& _servers[j].serverNames.empty())
				{
					_error = path + ": two server blocks without 'server_name'"
						" on listener " + _servers[i].listens[l].key();
					return (false);
				}
				for (n = 0; n < _servers[i].serverNames.size(); n++)
				{
					if (!_servers[j].hasServerName(_servers[i].serverNames[n]))
						continue;
					_error = path + ": duplicate server_name '"
						+ _servers[i].serverNames[n] + "' on listener "
						+ _servers[i].listens[l].key();
					return (false);
				}
			}
		}
	}
	return (true);
}

void	Config::normalizeNames()
{
	std::size_t	i;
	std::size_t	j;

	for (i = 0; i < _servers.size(); i++)
	{
		for (j = 0; j < _servers[i].serverNames.size(); j++)
			_servers[i].serverNames[j] = toLower(_servers[i].serverNames[j]);
	}
}

void	Config::inherit()
{
	std::size_t	i;
	std::size_t	j;

	for (i = 0; i < _servers.size(); i++)
	{
		if (_servers[i].index.empty())
			_servers[i].index = DEFAULT_INDEX;
		for (j = 0; j < _servers[i].locations.size(); j++)
		{
			LocationConfig	&location = _servers[i].locations[j];

			if (!location.hasRoot)
				location.root = _servers[i].root;
			if (!location.hasIndex)
				location.index = _servers[i].index;
			if (!location.hasAutoindex)
				location.autoindex = _servers[i].autoindex;
			if (!location.hasClientMaxBodySize)
				location.clientMaxBodySize = _servers[i].clientMaxBodySize;
		}
	}
}

void	Config::collectListeners()
{
	std::size_t	i;
	std::size_t	j;

	for (i = 0; i < _servers.size(); i++)
	{
		for (j = 0; j < _servers[i].listens.size(); j++)
		{
			const Listener	&listener = _servers[i].listens[j];

			if (!listener.isWildcard() && hasServerOn(listener.wildcard()))
				continue;
			if (std::find(_listeners.begin(), _listeners.end(), listener)
				== _listeners.end())
				_listeners.push_back(listener);
		}
	}
}

void	Config::checkPaths(const std::string &path)
{
	std::map<int, std::string>::const_iterator			page;
	std::map<std::string, std::string>::const_iterator	cgi;
	std::string											where;
	std::string											at;
	std::size_t											i;
	std::size_t											j;

	for (i = 0; i < _servers.size(); i++)
	{
		const ServerConfig	&server = _servers[i];

		where = path + ": server " + serverLabel(server);
		warnPath(where, "root", server.root, pathProblem(server.root, true,
			R_OK | X_OK, "is not readable"));
		for (page = server.errorPages.begin();
			page != server.errorPages.end(); ++page)
			warnPath(where, "error_page " + toString(page->first), page->second,
				pathProblem(page->second, false, R_OK, "is not readable"));
		for (j = 0; j < server.locations.size(); j++)
		{
			const LocationConfig	&location = server.locations[j];

			at = where + ", location " + location.path;
			if (location.hasRoot)
				warnPath(at, "root", location.root, pathProblem(location.root,
					true, R_OK | X_OK, "is not readable"));
			warnPath(at, "upload_store", location.uploadStore,
				pathProblem(location.uploadStore, true, W_OK | X_OK,
					"is not writable"));
			for (cgi = location.cgiExt.begin();
				cgi != location.cgiExt.end(); ++cgi)
				warnPath(at, "cgi_ext " + cgi->first, cgi->second,
					pathProblem(cgi->second, false, X_OK, "is not executable"));
		}
	}
}

void	Config::warnPath(const std::string &where, const std::string &directive,
			const std::string &value, const std::string &problem)
{
	if (problem.empty())
		return ;
	_warnings.push_back(where + ": " + directive + " '" + value + "' "
		+ problem);
}

bool	Config::hasServerOn(const Listener &listener) const
{
	std::size_t	i;

	for (i = 0; i < _servers.size(); i++)
	{
		if (_servers[i].listensOn(listener))
			return (true);
	}
	return (false);
}

const ServerConfig	*Config::matchServer(const Listener &local,
						const std::string &hostHeader) const
{
	const ServerConfig	*firstDeclared;
	const ServerConfig	*nameless;
	Listener			listener;
	std::string			host;
	std::size_t			i;

	listener = local;
	if (!hasServerOn(listener))
		listener = local.wildcard();
	host = toLower(stripPort(hostHeader));
	firstDeclared = NULL;
	nameless = NULL;
	for (i = 0; i < _servers.size(); i++)
	{
		if (!_servers[i].listensOn(listener))
			continue;
		if (_servers[i].hasServerName(host))
			return (&_servers[i]);
		if (firstDeclared == NULL)
			firstDeclared = &_servers[i];
		if (nameless == NULL && _servers[i].serverNames.empty())
			nameless = &_servers[i];
	}
	if (nameless != NULL)
		return (nameless);
	return (firstDeclared);
}
