# Demo content for `config/default.conf`

This tree is what GET / POST / DELETE / CGI open. Requests are routed and the
scripts in `www/cgi-bin/` run (`hello.php` needs `/usr/bin/php-cgi`).
GET serves the files and lists folders where `autoindex on` (try `/assets/gallery/`
and `/uploads/`), POST stores uploads, DELETE removes them.

Paths follow **alias** semantics: the location prefix is stripped, then `root` is
prepended. So `location /assets` with inherited `root www/site` maps
`/assets/logo.svg` to `www/site/logo.svg`, not `www/site/assets/logo.svg`.

| URL (after Host / listen match) | File |
|---|---|
| `GET /` on webserv.test | `www/site/index.html` |
| `GET /style.css` | `www/site/style.css` |
| `GET /assets/logo.svg` | `www/site/logo.svg` |
| `GET /assets/gallery/` | listing of `www/site/gallery/` (autoindex) |
| `GET /` on second.test | `www/second/index.html` |
| `GET /api/status.json` | `www/second/api/status.json` |
| `/cgi-bin/hello.py` | `www/cgi-bin/hello.py`: a form that posts to itself (Python) |
| `/cgi-bin/hello.php` | `www/cgi-bin/hello.php`: the same in PHP |
| `/cgi-bin/session.py` | `www/cgi-bin/session.py`: sessions, a visit counter and a login (needs `./webserv_bonus`) |
| `/upload.html` | `www/site/upload.html`: a form that uploads files |
| `POST /uploads` | stored in `www/uploads/`, served back at `/uploads/<name>` (`root www/uploads`) |
| `DELETE /uploads/<name>` | removes `www/uploads/<name>`: 204, missing 404, a folder 403 |
| `error_page` 403–500 | `www/errors/*.html` |

`location /kapouet` uses `root /tmp/www` on purpose (subject example). That directory
is outside the repo, so create it once on the machine that runs the server:

    sh www/setup_kapouet.sh

Then `GET /kapouet/pouic/toto/pouet` maps to `/tmp/www/pouic/toto/pouet`.

`www/uploads/` is the upload store. Do not commit files dropped there by POST.
