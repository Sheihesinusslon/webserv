#ifndef SESSION_HPP
# define SESSION_HPP

# include <cstddef>
# include <ctime>
# include <map>
# include <string>

/*
** Server-side sessions. The browser holds only a random id, in the
** sid cookie; the values live here, in the server's memory, and are gone
** when the server stops. docs/ARCHITECTURE.md section 4, Sessions.
*/
struct Session
{
	std::string							id;
	std::time_t							lastSeen;
	std::map<std::string, std::string>	data;
};

class SessionStore
{
public:
	Session		*find(const std::string &id, std::time_t now);	// NULL: unknown or expired
	Session		*create(std::time_t now);						// NULL: no random id
	void		destroy(const std::string &id);
	std::size_t	size() const;

private:
	void	dropExpired(std::time_t now);
	void	dropOldest();

	std::map<std::string, Session>	_sessions;
};

// The value of the cookie called name in a Cookie header, "" when absent.
std::string	cookieValue(const std::string &header, const std::string &name);

#endif
