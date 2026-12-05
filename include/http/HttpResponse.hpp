#ifndef HTTPRESPONSE_HPP
# define HTTPRESPONSE_HPP

# include <string>
# include <utility>
# include <vector>

/*
** Builds one HTTP/1.1 response. Fill it in, then call buffer() for the bytes
** to send.
**
** buffer() writes Server, Date, Content-Type, Content-Length and Connection
** itself. addHeader() therefore treats Content-Type as the body type and
** ignores the others, so headers copied from a CGI script cannot appear twice.
*/
class HttpResponse
{
public:
	explicit HttpResponse(int status);

	void		setStatus(int status);
	void		addHeader(const std::string &name, const std::string &value);
	void		setBody(const std::string &body, const std::string &contentType);
	void		setClose(bool close);
	void		setHeadOnly(bool headOnly);	// HEAD: same headers, no body
	std::string	buffer() const;

private:
	int			_status;
	bool		_close;			// Connection: close or keep-alive
	bool		_headOnly;
	std::string	_contentType;	// empty: no Content-Type line
	std::string	_body;
	std::vector<std::pair<std::string, std::string> >	_headers;	// extras, e.g. Location
};

#endif
