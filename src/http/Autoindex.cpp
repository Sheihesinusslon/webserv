#include "http/Autoindex.hpp"
#include "http/ErrorPage.hpp"

#include <algorithm>
#include <cerrno>
#include <ctime>
#include <dirent.h>
#include <iomanip>
#include <sstream>
#include <sys/stat.h>
#include <vector>

#define NAME_COLUMN 50		// nginx pads names to 50 characters
#define SIZE_COLUMN 20		// and right-aligns the size in 20

// What the page shows about one name in the folder.
struct Entry
{
	std::string	name;		// "one.txt", as on disk
	bool		folder;		// shown with a trailing "/"
	off_t		size;		// bytes; not shown for folders
	time_t		modified;	// last change, shown as a date
};

// The visible entries of dir. Returns 0, or the status that explains why
// the folder cannot be opened.
static int	readFolder(const std::string &dir, std::vector<Entry> &entries)
{
	DIR	*handle = opendir(dir.c_str());

	if (handle == NULL)
	{
		if (errno == ENOENT || errno == ENOTDIR)
			return (404);						// removed since serveStatic() saw it
		return (errno == EACCES ? 403 : 500);	// no permission / out of fds
	}
	struct dirent	*item;
	while ((item = readdir(handle)) != NULL)
	{
		std::string	name = item->d_name;
		struct stat	info;

		if (name[0] == '.')						// ".", "..", hidden files
			continue ;
		if (stat((dir + "/" + name).c_str(), &info) != 0)
			continue ;							// removed meanwhile, or a broken link
		Entry	entry;
		entry.name = name;
		entry.folder = S_ISDIR(info.st_mode);
		entry.size = info.st_size;
		entry.modified = info.st_mtime;
		entries.push_back(entry);
	}
	closedir(handle);
	return (0);
}

// Folders first, then by name, byte by byte (as nginx: "B" before "a").
static bool	listedBefore(const Entry &a, const Entry &b)
{
	if (a.folder != b.folder)
		return (a.folder);
	return (a.name < b.name);
}

// For href="...": every byte but letters, digits and "-._~" becomes %XX.
// So a name can never end the attribute (") or read as a scheme ("a:b").
static std::string	linkTo(const std::string &name)
{
	static const char	hex[] = "0123456789ABCDEF";
	std::string			out;

	for (size_t i = 0; i < name.size(); i++)
	{
		unsigned char	c = static_cast<unsigned char>(name[i]);

		if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
			|| (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_' || c == '~')
			out += static_cast<char>(c);
		else
		{
			out += '%';
			out += hex[c >> 4];
			out += hex[c & 0x0f];
		}
	}
	return (out);
}

// For text on the page: the five characters HTML gives a meaning.
static std::string	htmlEscape(const std::string &text)
{
	std::string	out;

	for (size_t i = 0; i < text.size(); i++)
	{
		if (text[i] == '&')
			out += "&amp;";
		else if (text[i] == '<')
			out += "&lt;";
		else if (text[i] == '>')
			out += "&gt;";
		else if (text[i] == '"')
			out += "&quot;";
		else if (text[i] == '\'')
			out += "&#39;";
		else
			out += text[i];
	}
	return (out);
}

// "27-Dec-2026 14:08", in GMT (nginx's default)
static std::string	modifiedDate(time_t when)
{
	char		text[32];
	std::tm		*utc = std::gmtime(&when);

	if (utc == NULL || std::strftime(text, sizeof(text), "%d-%b-%Y %H:%M", utc) == 0)
		return ("");
	return (text);
}

// <a href="one.txt">one.txt</a>      27-Dec-2026 14:08                   4
static std::string	listingLine(const Entry &entry)
{
	std::string			slash = entry.folder ? "/" : "";
	std::string			shown = entry.name + slash;
	std::ostringstream	size;
	std::ostringstream	line;

	if (entry.folder)
		size << "-";
	else
		size << entry.size;
	// the "/" goes after linkTo(): a real slash, not %2F
	line << "<a href=\"" << linkTo(entry.name) << slash << "\">"
		<< htmlEscape(shown) << "</a>";
	// padding counts what the reader sees: "&lt;" shows as one character
	if (shown.size() < NAME_COLUMN)
		line << std::string(NAME_COLUMN - shown.size(), ' ');
	line << " " << modifiedDate(entry.modified)
		<< std::setw(SIZE_COLUMN) << size.str() << "\r\n";
	return (line.str());
}

HttpResponse	directoryListing(const Route &route)
{
	std::vector<Entry>	entries;
	int					status = readFolder(route.file, entries);

	if (status != 0)
		return (errorResponse(status, route.server));
	std::sort(entries.begin(), entries.end(), listedBefore);

	// the URL, never route.file: the page must not reveal the disk layout
	std::string			title = "Index of " + htmlEscape(route.path);
	std::ostringstream	page;

	page << "<html>\r\n"
		<< "<head><title>" << title << "</title></head>\r\n"
		<< "<body>\r\n"
		<< "<h1>" << title << "</h1><hr><pre><a href=\"../\">../</a>\r\n";
	for (size_t i = 0; i < entries.size(); i++)
		page << listingLine(entries[i]);
	page << "</pre><hr></body>\r\n"
		<< "</html>\r\n";

	HttpResponse	response(200);
	response.setBody(page.str(), "text/html");
	return (response);
}
