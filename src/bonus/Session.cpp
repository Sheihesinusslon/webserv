#include "bonus/Session.hpp"
#include "bonus/webserv_bonus.hpp"
#include "http/HttpUtils.hpp"

#include <fstream>

// 128 bits from the kernel as 32 hex digits.
static bool	randomId(std::string &id)
{
	static const char	hex[] = "0123456789abcdef";
	std::ifstream		random("/dev/urandom", std::ios::in | std::ios::binary);
	unsigned char		bytes[16];

	if (!random.read(reinterpret_cast<char *>(bytes), sizeof(bytes)))
		return (false);
	id.clear();
	for (std::size_t i = 0; i < sizeof(bytes); i++)
	{
		id += hex[bytes[i] >> 4];
		id += hex[bytes[i] & 0x0f];
	}
	return (true);
}

Session	*SessionStore::find(const std::string &id, std::time_t now)
{
	std::map<std::string, Session>::iterator	it = _sessions.find(id);

	if (it == _sessions.end())
		return (NULL);
	if (now - it->second.lastSeen > SESSION_TIMEOUT_SEC)
	{
		_sessions.erase(it);
		return (NULL);
	}
	it->second.lastSeen = now;
	return (&it->second);
}

Session	*SessionStore::create(std::time_t now)
{
	std::string	id;

	if (!randomId(id) || _sessions.count(id) != 0)
		return (NULL);
	dropExpired(now);
	if (_sessions.size() >= MAX_SESSIONS)
		dropOldest();
	Session	&session = _sessions[id];
	session.id = id;
	session.lastSeen = now;
	return (&session);
}

void	SessionStore::destroy(const std::string &id)
{
	_sessions.erase(id);
}

std::size_t	SessionStore::size() const
{
	return (_sessions.size());
}

void	SessionStore::dropExpired(std::time_t now)
{
	std::map<std::string, Session>::iterator	it = _sessions.begin();

	while (it != _sessions.end())
	{
		if (now - it->second.lastSeen > SESSION_TIMEOUT_SEC)
			_sessions.erase(it++);
		else
			++it;
	}
}

void	SessionStore::dropOldest()
{
	std::map<std::string, Session>::iterator	oldest = _sessions.begin();
	std::map<std::string, Session>::iterator	it;

	for (it = _sessions.begin(); it != _sessions.end(); ++it)
	{
		if (it->second.lastSeen < oldest->second.lastSeen)
			oldest = it;
	}
	if (oldest != _sessions.end())
		_sessions.erase(oldest);
}

// "a=1; sid=4f..; b=2". The parser joins a repeated header with ", ", so a
// comma ends a pair too; neither can appear in a cookie value (RFC 6265 4.1.1).
std::string	cookieValue(const std::string &header, const std::string &name)
{
	std::size_t	start = 0;
	std::size_t	end;
	std::size_t	equal;
	std::string	pair;

	while (start < header.size())
	{
		end = header.find_first_of(";,", start);
		if (end == std::string::npos)
			end = header.size();
		pair = header.substr(start, end - start);
		equal = pair.find('=');
		if (equal != std::string::npos && trim(pair.substr(0, equal)) == name)
			return (trim(pair.substr(equal + 1)));
		start = end + 1;
	}
	return ("");
}
