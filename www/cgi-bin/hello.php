<?php
// Demo CGI script: a form that posts to itself, and what the server passed in.
$name = "stranger";
if (isset($_POST["name"]))
	$name = $_POST["name"];
else if (isset($_GET["name"]))
	$name = $_GET["name"];
$server = function ($key) {
	return htmlspecialchars(isset($_SERVER[$key]) ? $_SERVER[$key] : "");
};
header("Content-Type: text/html; charset=utf-8");
?>
<!DOCTYPE html><html><head><meta charset="utf-8"><title>hello.php</title>
<link rel="stylesheet" href="/style.css"></head><body>
<h1>Hello, <?= htmlspecialchars($name) ?>, from PHP</h1>
<form method="post"><input name="name" placeholder="your name"> <button>POST</button></form>
<p><a href="?name=query">GET with a query</a> &middot; <a href="/cgi-bin/hello.py">the same in Python</a></p>
<pre>REQUEST_METHOD=<?= $server("REQUEST_METHOD") ?>

QUERY_STRING=<?= $server("QUERY_STRING") ?>

CONTENT_LENGTH=<?= $server("CONTENT_LENGTH") ?></pre>
</body></html>
