// CONFIG (part A): parsing the config file, routing a request to a server and a location.
QUIZ_BANK.config = [

	/* ---------------- basic ---------------- */

	{ mode: "basic", type: "single",
		q: "What does the config module produce?",
		options: [
			"A read-only in-memory model (`Config`) that the other modules query for the whole run",
			"A list of open listening sockets",
			"Parsed HTTP requests",
			"A copy of the config file with the comments removed"
		], answer: 0,
		hint: "Module A never touches a socket.",
		explain: "A turns the file into an immutable `Config` object tree and answers routing questions. B and C only read it." },

	{ mode: "basic", type: "single",
		q: "The config file has a typo in it. What happens when you start the server?",
		options: [
			"It refuses to start: it prints what is wrong and on which line, and exits with an error",
			"It starts anyway with default values",
			"It crashes",
			"It skips the broken line silently"
		], answer: 0,
		hint: "Would you rather find out at startup or in the middle of the evaluation?",
		explain: "A bad config is reported clearly (`line 3: unknown directive 'autoindeks'`) and the program exits 1. It never crashes and never guesses." },

	{ mode: "basic", type: "single",
		q: "Several `location` blocks could match a request path. Which one wins?",
		options: [
			"The longest matching prefix; the order in the file does not matter",
			"The first one declared in the file",
			"The last one declared in the file",
			"The one with the most directives"
		], answer: 0,
		hint: "nginx does the same for plain prefix locations.",
		explain: "Longest prefix wins. `/a/b/c` with locations `/`, `/a` and `/a/b` goes to `/a/b`, whatever the order in the file." },

	{ mode: "basic", type: "single",
		q: "Where is URL `/kapouet/pouic/toto/pouet` looked for on disk?",
		code: "location /kapouet {\n\troot /tmp/www;\n}",
		options: [
			"`/tmp/www/pouic/toto/pouet`",
			"`/tmp/www/kapouet/pouic/toto/pouet`",
			"`/kapouet/tmp/www/pouic/toto/pouet`",
			"`/tmp/www/pouet`"
		], answer: 0,
		hint: "This exact example is in the subject. It is not how nginx's `root` works.",
		explain: "The location prefix is stripped, then `root` is put in front (nginx calls that `alias`). The subject's example requires it." },

	{ mode: "basic", type: "single",
		q: "Server `root www/site;` and a `location /assets { }` that sets no root. Where does `/assets/logo.png` come from?",
		options: [
			"`www/site/logo.png`",
			"`www/site/assets/logo.png`",
			"`www/assets/logo.png`",
			"404: the location has no root"
		], answer: 0,
		hint: "The location inherits the server's root, and the prefix is still stripped.",
		explain: "The prefix always disappears: `www/site/logo.png`. To serve a folder named assets, write `root www/site/assets;` in the location." },

	{ mode: "basic", type: "single",
		q: "A request for `/kapouet/../../etc/passwd` would end up outside the location's `root`. What does the client get?",
		options: ["403 Forbidden", "404 Not Found", "the file", "400 Bad Request"],
		answer: 0,
		hint: "The server checks that the final path is still inside the root folder.",
		explain: "A path that climbs out of `root` with `..` is refused with 403. Otherwise any file on the machine could be read." },

	{ mode: "basic", type: "match",
		q: "Match each directive to what it does.",
		left: "DIRECTIVE", right: "MEANING",
		pairs: [
			["`allow_methods`", "Methods accepted for the route (others: 405)"],
			["`return 301 /new`", "HTTP redirection"],
			["`autoindex on`", "Directory listing when there is no index file"],
			["`index`", "Default file for a directory"],
			["`upload_store`", "Uploads are allowed, and stored there"],
			["`cgi_ext .py /usr/bin/python3`", "Run files with this extension through this interpreter"]
		],
		hint: "Each line of the subject's 'rules on a route' has a directive.",
		explain: "These six cover the subject's route rules. `root` (where the files are) is the seventh." },

	{ mode: "basic", type: "single",
		q: "A location does not set `root`, `index`, `autoindex` or `client_max_body_size`. What does it use?",
		options: [
			"The values of its `server` block (inheritance)",
			"Built-in defaults, ignoring the server block",
			"The values of the `/` location",
			"Nothing: the config is rejected"
		], answer: 0,
		hint: "nginx works the same way for these directives.",
		explain: "Locations inherit server-level directives unless they override them." },

	{ mode: "basic", type: "single",
		q: "How do you allow uploads in a location?",
		options: [
			"Set `upload_store <dir>`: its presence is the authorisation",
			"`upload on;` plus `upload_store <dir>`",
			"Add POST to `allow_methods`, nothing else",
			"Uploads are always allowed"
		], answer: 0,
		hint: "We kept it to one directive.",
		explain: "Presence of `upload_store` means uploads are authorised and says where they go. There is no separate on/off switch." },

	{ mode: "basic", type: "single",
		q: "How do you write a 10 MB body limit?",
		options: ["`client_max_body_size 10485760;`", "`client_max_body_size 10M;`", "`client_max_body_size 10mb;`", "`client_max_body_size 10;`"],
		answer: 0,
		hint: "We chose not to support unit suffixes.",
		explain: "Plain bytes only, no `k`/`M` suffix (unlike nginx). The default is 1 MB (1048576), as in nginx." },

	{ mode: "basic", type: "single",
		q: "Does `location ~ \\.php$` (regex) work?",
		options: [
			"No: the subject requires no regex, so only plain prefix locations exist",
			"Yes, like in nginx",
			"Only for CGI locations",
			"Yes, but only with `^~`"
		], answer: 0,
		hint: "Re-read the subject's 'rules on a URL/route' line.",
		explain: "No regex required, so nginx's `=`, `^~`, `~` and `~*` modifiers are out. CGI is chosen by `cgi_ext` instead." },

	{ mode: "basic", type: "single",
		q: "`error_page 404 www/errors/404.html;` What if the server block has no `error_page` for a code?",
		options: [
			"A built-in default page is generated",
			"The response has no body",
			"The server answers 500 instead",
			"The config is rejected"
		], answer: 0,
		hint: "The subject asks for default error pages.",
		explain: "Configured page if set and readable, otherwise a generated one. Note: one code per `error_page` directive in our grammar." },

	{ mode: "basic", type: "single",
		q: "`location /old-site { return 301 /; }` What does a GET `/old-site/page` get?",
		options: [
			"301 with `Location: /`",
			"The file `/page` from the root",
			"404",
			"302 with `Location: /old-site`"
		], answer: 0,
		hint: "`return` is the redirect directive.",
		explain: "The location's redirect wins: 301 and `Location: /`, the browser follows it." },

	{ mode: "basic", type: "single",
		q: "With `default.conf`, a client POSTs 5 MB to `/uploads` (limit 10 MB there) and 5 MB to `/cgi-bin/x.py` (no limit set there, server says 1 MB). Results?",
		options: [
			"`/uploads` accepts it; `/cgi-bin` answers 413",
			"Both answer 413: the server limit applies everywhere",
			"Both accept it: the largest limit wins",
			"`/uploads` answers 413, `/cgi-bin` accepts it"
		], answer: 0,
		hint: "The limit is per location, and a location without one inherits from the server.",
		explain: "`client_max_body_size` is per location: 10 MB on `/uploads`, inherited 1 MB on `/cgi-bin`. Over the limit: 413 before the body is read." },

	{ mode: "basic", type: "single",
		q: "Two `server` blocks both listen on port 8080: one is `server_name a.test`, the other `server_name b.test`. How does the server know which site a request is for?",
		options: [
			"From the request's `Host` header",
			"The first block always wins",
			"From the client's IP address",
			"From the URL path"
		], answer: 0,
		hint: "The browser tells the server which name it typed.",
		explain: "That is virtual hosting. If no name matches, the block without a `server_name` answers (or the first one declared)." },

	{ mode: "basic", type: "multi",
		q: "Which of these can you set in our config file?",
		options: [
			"The addresses and ports to listen on",
			"Default error pages",
			"The maximum size of a request body",
			"Per-route rules: methods, redirect, folder, listing, index, uploads, CGI",
			"The number of worker threads",
			"An HTTPS certificate"
		], answer: [0, 1, 2, 3],
		hint: "The subject's configuration file chapter lists them. There are no threads, and no HTTPS.",
		explain: "Listen pairs, error pages, body size, and route rules. That is exactly the subject's list." },

	{ mode: "basic", type: "single",
		q: "What is a `location` block for?",
		options: [
			"Rules for a group of URLs (a route): which methods, which folder, listing, uploads, CGI...",
			"It declares a second server",
			"It says where the log file goes",
			"It says which IP to listen on"
		], answer: 0,
		hint: "The subject calls them 'rules or configurations on a URL/route'.",
		explain: "A `server` is a site; each `location` sets the rules for the URLs that start with its path." },

	{ mode: "basic", type: "single",
		q: "How do you serve two different sites, one on port 8080 and one on port 8081?",
		options: [
			"Two `server` blocks, each with its own `listen` and `root`",
			"Run two webserv processes",
			"One `location` per port",
			"It is not possible"
		], answer: 0,
		hint: "Subject: 'listen to multiple ports to deliver different content'.",
		explain: "Each `server` block is a site with its own listen addresses, root and rules. One process serves them all." },

	{ mode: "basic", type: "single",
		q: "`index index.html;` and a request for `/docs/`, a folder that contains `index.html`. What is served?",
		options: [
			"`docs/index.html`",
			"A listing of the folder",
			"404: a folder is not a file",
			"403"
		], answer: 0,
		hint: "`index` is the default file for a directory.",
		explain: "A directory request serves its index file when it exists. Only without one does `autoindex` (listing or 403) matter." },

	/* ---------------- advanced ---------------- */

	{ mode: "advanced", type: "single",
		q: "Which location serves `/assetsfoo`? (Our server, not nginx.)",
		code: "location /       { ... }\nlocation /assets { ... }",
		options: ["`/`", "`/assets`", "none: 404", "both, merged"],
		answer: 0,
		hint: "This is one of the places where we deliberately differ from nginx.",
		explain: "Our match must end at a `/` or end-of-string, so `/assets` does not match `/assetsfoo`. nginx (pure string prefix) would pick `/assets`." },

	{ mode: "advanced", type: "single",
		q: "Why must the URL be normalised (decode `%xx`, resolve `.` and `..`) BEFORE choosing the location?",
		options: [
			"Otherwise `/uploads/../../etc/passwd` would match `/uploads` and get its permissions before escaping the root",
			"Because `matchLocation()` is faster on short paths",
			"Because browsers never send `..`",
			"It does not matter, normalising after works the same"
		], answer: 0,
		hint: "Think of an attacker choosing which rules apply to them.",
		explain: "Normalise first, then match. Matching first lets a path borrow a location's rules (like POST on `/uploads`) and then escape. `resolvePath()` re-checks containment anyway." },

	{ mode: "advanced", type: "single",
		q: "Which location serves `/a/bc`?",
		code: "location /    { ... }\nlocation /a   { ... }\nlocation /a/b { ... }",
		options: ["`/a`", "`/a/b`", "`/`", "none: 404"],
		answer: 0,
		hint: "A prefix must end on a `/` or at the end of the path.",
		explain: "`/a/b` is a string prefix of `/a/bc` but not on a segment boundary, so it is rejected. `/a` is the longest valid one." },

	{ mode: "advanced", type: "multi",
		q: "Which directives are allowed only inside a `location` block?",
		options: ["`allow_methods`", "`return`", "`upload_store`", "`cgi_ext`", "`listen`", "`server_name`", "`error_page`"],
		answer: [0, 1, 2, 3],
		hint: "The server-level ones describe the whole site: where it listens, its name, its error pages.",
		explain: "Location only: `allow_methods`, `return`, `upload_store`, `cgi_ext`. Server only: `listen`, `server_name`, `error_page`. Both: `root`, `index`, `autoindex`, `client_max_body_size`." },

	{ mode: "advanced", type: "match",
		q: "What does each `listen` become?",
		left: "IN THE CONFIG", right: "ADDRESS",
		pairs: [
			["`listen 8081;`", "`0.0.0.0:8081`"],
			["`listen localhost;`", "`127.0.0.1:80`"],
			["`listen 127.0.0.1:8080;`", "`127.0.0.1:8080`"],
			["`listen [::1]:9000;`", "IPv6 loopback, port 9000"]
		],
		hint: "A bare number is a port, a bare name is a host. The missing half takes a default.",
		explain: "Bare port -> host `0.0.0.0`. Bare host -> port 80. Names are resolved to numbers at load (`localhost` -> `127.0.0.1`)." },

	{ mode: "advanced", type: "single",
		q: "One server says `listen 8090;`, another `listen 127.0.0.1:8090;`. How many sockets are opened on port 8090?",
		options: [
			"One, on `0.0.0.0:8090`: it already covers 127.0.0.1; the specific listen still matters for routing",
			"Two, one per address",
			"None: the config is rejected",
			"One, on `127.0.0.1:8090`"
		], answer: 0,
		hint: "Linux refuses to bind a specific address on a port whose wildcard is already bound.",
		explain: "Only the wildcard is opened (per port and family). `matchServer` still prefers the block that listens on the exact address the client reached." },

	{ mode: "advanced", type: "order",
		q: "How is the server block chosen for a request? Put the steps in order.",
		items: [
			"Keep the blocks that listen on the address the client reached (or on the wildcard of that port)",
			"Among them, the one whose `server_name` equals the `Host` header",
			"No name matches: the block without a `server_name`",
			"No nameless block either: the first one declared"
		],
		hint: "From the most specific information to the last-resort fallback.",
		explain: "Address -> exact name -> nameless default -> first declared. (nginx would use first declared or `default_server`.)" },

	{ mode: "advanced", type: "single",
		q: "The request says `Host: Second.Test:8081`. What is compared with the `server_name` values?",
		options: ["`second.test`", "`Second.Test:8081`", "`Second.Test`", "`second.test:8081`"],
		answer: 0,
		hint: "Host names ignore case, and the port is not part of the name.",
		explain: "Strip `:port`, lowercase. `server_name` values are lowercased at load, so the compare is a plain `==`." },

	{ mode: "advanced", type: "single",
		q: "Two server blocks listen on the same port and neither has a `server_name`. What happens?",
		options: [
			"The config is rejected at load: the two could never be told apart",
			"The first one gets every request",
			"Requests alternate between the two",
			"The second one overrides the first"
		], answer: 0,
		hint: "Validation guarantees step 3 of server matching is never ambiguous.",
		explain: "Same listener + same name (or both nameless) is refused. A named block plus one nameless default on the same port is fine: that is virtual hosting." },

	{ mode: "advanced", type: "odd",
		q: "Find the FALSE statement about locations.",
		options: [
			"`location /docs/` and `location /docs` behave differently",
			"Order in the file does not change which location matches",
			"A request can match no location at all if there is no `location /`",
			"Each location can have its own `client_max_body_size`"
		], answer: 0,
		hint: "Something is done to location paths when the file is loaded.",
		explain: "Trailing slashes are stripped at load: `/docs/` is stored as `/docs`, so both spellings behave the same." },

	{ mode: "advanced", type: "multi",
		q: "Which of these make `./webserv -t` fail?",
		options: [
			"`autoindeks on;` (typo)",
			"`listen my_host.local:8500;` with no DNS entry for that name",
			"Two server blocks on port 8080, both without `server_name`",
			"A named server and a nameless server on the same port",
			"A `location /uploads` and a `location /uploads/files`"
		], answer: [0, 1, 2],
		hint: "Two of them are ordinary, valid setups.",
		explain: "Unknown directive, unresolvable host (`host not found`), ambiguous servers. Named + nameless is virtual hosting; nested prefixes are normal." },

	{ mode: "advanced", type: "match",
		q: "Match each class to its job.",
		left: "CLASS", right: "JOB",
		pairs: [
			["`ConfigTokenizer`", "Turns the file text into words, `{`, `}` and `;`"],
			["`ConfigParser`", "Builds ServerConfig / LocationConfig objects from the tokens"],
			["`Config`", "Validates, inherits, collects listeners; answers `matchServer()`"],
			["`ServerConfig`", "One `server { }`: `matchLocation()`, `errorPage()`"],
			["`LocationConfig`", "One `location { }`: `resolvePath()`, `isMethodAllowed()`"],
			["`Listener`", "One `host:port`, with `key()` -> `\"0.0.0.0:8081\"`"]
		],
		hint: "Follow the pipeline: text -> tokens -> objects -> checked model.",
		explain: "Tokenizer and parser are temporary; Config, ServerConfig, LocationConfig and Listener make up the model that lives on." },

	{ mode: "advanced", type: "order",
		q: "Put `Config::load()` in order.",
		items: [
			"`ConfigTokenizer`: read the file, scan it into tokens",
			"`ConfigParser`: build the server and location blocks",
			"`normalizeNames()`: lowercase the server names",
			"`resolveListens()`: resolve hosts to numeric addresses",
			"`validate()`: reject ambiguous or invalid configs",
			"`inherit()`: copy server values into locations that did not set them",
			"`collectListeners()`: the unique sockets to open"
		],
		hint: "Text first, then objects; inheritance only after the config is known to be valid; sockets last.",
		explain: "tokenize -> parse -> normalizeNames -> resolveListens -> validate -> inherit -> collectListeners. Any step can fail with `error()`." },

	{ mode: "advanced", type: "single",
		q: "Which object is still alive after `Config::load()` returns?",
		options: [
			"Only the `Config` (with its servers, locations and listeners)",
			"The `Config`, the tokenizer and the parser",
			"The token vector, kept for error messages",
			"The parser, which `matchServer()` uses"
		], answer: 0,
		hint: "Tokenizer and parser are local variables inside `load()`.",
		explain: "Tokenizer and parser are stack temporaries. Only `Config` survives, read-only for the rest of the process." },

	{ mode: "advanced", type: "single",
		q: "What are the four token types?",
		options: [
			"`Word`, `BlockStart`, `BlockEnd`, `Semicolon`",
			"`Directive`, `Argument`, `Comment`, `End`",
			"`Server`, `Location`, `Directive`, `Value`",
			"`String`, `Number`, `Brace`, `Newline`"
		], answer: 0,
		hint: "The grammar only needs words, braces and the end of a directive.",
		explain: "`Word`, `{`, `}`, `;`. Each token also carries its line number for error messages." },

	{ mode: "advanced", type: "single",
		q: "`Config::matchServer(local, hostHeader)`: where does `local` come from?",
		options: [
			"The address the client actually reached (`getsockname` on the accepted socket), not the socket's config address",
			"The first `listen` of the first server block",
			"The `Host` header",
			"The client's own address from `accept()`"
		], answer: 0,
		hint: "One wildcard socket can receive connections for several specific addresses.",
		explain: "`Connection::client().local`, from `getsockname`. A connection on `0.0.0.0:8080` that reached `127.0.0.1` routes as `127.0.0.1:8080`." },

	{ mode: "advanced", type: "single",
		q: "Why does `LocationConfig` have flags like `hasRoot`, `hasIndex`, `hasAutoindex`, `hasClientMaxBodySize`?",
		options: [
			"To tell 'not set, inherit from the server' from 'set to a value' when `inherit()` runs",
			"To count how many times the directive appears",
			"They say whether the file exists on disk",
			"They are used by the parser to detect duplicates only"
		], answer: 0,
		hint: "`autoindex off` and 'autoindex not written' have the same value but mean different things.",
		explain: "A value alone cannot say whether it was written. The flag tells `inherit()` whether to copy the server's value." },

	{ mode: "advanced", type: "odd",
		q: "Find the FALSE statement about `LocationConfig::resolvePath(uri)`.",
		options: [
			"It calls `stat()` to check the file exists and applies `index` for directories",
			"It strips the location prefix and prepends `root`",
			"It collapses `.`, `..` and `//` without touching the disk",
			"It returns `\"\"` when the result escapes `root`"
		], answer: 0,
		hint: "Module A is pure.",
		explain: "No disk I/O in `resolvePath()`: no `stat`, no existence check, no `index`. That belongs to C's static-file handler." },

	{ mode: "advanced", type: "single",
		q: "`matchServer()` and `matchLocation()` return pointers. Into what, and what does `NULL` mean?",
		options: [
			"Into the `Config` (valid while it lives); `NULL` = no match",
			"Into a fresh copy the caller must `delete`",
			"Into a static buffer overwritten by the next call",
			"They never return `NULL`: a default is created"
		], answer: 0,
		hint: "The model is read-only for the life of the process.",
		explain: "Pointers into the `Config`, no ownership. `NULL` when nothing listens there / no location fits (e.g. no `location /`)." },

	{ mode: "advanced", type: "single",
		q: "`Config::load()` reports errors how?",
		options: [
			"Returns `false` and fills `Config::error()`; nothing throws, so a bad config cannot take the process down",
			"Throws `std::runtime_error` caught in `main`",
			"Calls `exit(1)` itself",
			"Prints to stderr and returns an empty Config"
		], answer: 0,
		hint: "Same style as `Socket::open()`.",
		explain: "`bool` + `error()`. `main` prints the message and exits 1; `-t` prints the verdict." },

	{ mode: "advanced", type: "single",
		q: "`LocationConfig::cgiInterpreter(\".py\")` with `cgi_ext .py /usr/bin/python3;` returns...",
		options: [
			"`\"/usr/bin/python3\"` (empty for an extension with no `cgi_ext`)",
			"`true`",
			"the path of the script",
			"a running process"
		], answer: 0,
		hint: "`cgi_ext` fills a map from extension to interpreter.",
		explain: "It looks the extension up in `cgiExt`. The CGI code uses it to decide whether a path segment is a script." },

	{ mode: "advanced", type: "single",
		q: "What does `Listener::wildcard()` give for `127.0.0.1:8090`, and where is it used?",
		options: [
			"`0.0.0.0:8090`: to collapse specific listens onto one socket, and as the fallback in `matchServer` step 1",
			"`*:*`: it matches every port",
			"`127.0.0.1:0`: lets the kernel choose a port",
			"It returns the same listener unchanged"
		], answer: 0,
		hint: "Same port, any address of the same family.",
		explain: "The wildcard of the same port and family (`[::]` for IPv6). `collectListeners()` opens only it; `matchServer` falls back to its servers." },

	{ mode: "advanced", type: "single",
		q: "`resolveListens()` runs at load. What does it do?",
		options: [
			"Replaces each `listen` host by its numeric address (`localhost` -> `127.0.0.1`), rejecting names that do not resolve",
			"Opens the sockets",
			"Checks the ports are free",
			"Sorts the listeners by port"
		], answer: 0,
		hint: "`-t` can fail with `host not found`.",
		explain: "It resolves names once (`getaddrinfo`) so routing compares plain numbers. An unknown host fails the load." },

	{ mode: "advanced", type: "single",
		q: "Who calls `ServerConfig::matchLocation()` and with what path?",
		options: [
			"C, with the already normalised path (decoded, `.`/`..` resolved, no query)",
			"B, with the raw request target",
			"A itself, during `load()`",
			"C, with the raw target including `?query`"
		], answer: 0,
		hint: "Normalising is C's job, step 4 of the request lifecycle.",
		explain: "B never reads a header or path. C normalises first, then asks A which location fits." }
];
