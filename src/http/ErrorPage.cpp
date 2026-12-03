#include "http/ErrorPage.hpp"
#include "http/FileUtils.hpp"
#include "http/HttpStatus.hpp"
#include "webserv.hpp"

#include <sstream>

// Same layout as nginx's built-in pages.
static std::string	defaultPage(int code)
{
	std::ostringstream	title;
	std::ostringstream	page;

	title << code << " " << reasonPhrase(code);
	page << "<html>\r\n"
		<< "<head><title>" << title.str() << "</title></head>\r\n"
		<< "<body>\r\n"
		<< "<center><h1>" << title.str() << "</h1></center>\r\n"
		<< "<hr><center>" << WEBSERV_NAME << "</center>\r\n"
		<< "</body>\r\n"
		<< "</html>\r\n";
	return (page.str());
}

HttpResponse	errorResponse(int code, const ServerConfig *server)
{
	HttpResponse	response(code);
	std::string		path;
	std::string		page;

	if (server != NULL)
		path = server->errorPage(code);
	// a broken error_page must not change the status the client gets
	if (path.empty() || readFile(path, page) != 0)
		page = defaultPage(code);
	response.setBody(page, "text/html");
	return (response);
}
