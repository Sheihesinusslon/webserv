<?php
// Shows what PHP made of the request: parsed query and form, raw body, paths.
// ?status=404 and ?go=/x test the status and Location headers.
if (isset($_GET["status"]))
	http_response_code((int)$_GET["status"]);
if (isset($_GET["go"]))
	header("Location: " . $_GET["go"]);
header("Content-Type: text/plain");
echo "method=" . $_SERVER["REQUEST_METHOD"] . "\n";
echo "get.name=" . (isset($_GET["name"]) ? $_GET["name"] : "") . "\n";
echo "post.name=" . (isset($_POST["name"]) ? $_POST["name"] : "") . "\n";
echo "path_info=" . (isset($_SERVER["PATH_INFO"]) ? $_SERVER["PATH_INFO"] : "") . "\n";
echo "script=" . $_SERVER["SCRIPT_NAME"] . "\n";
echo "input=" . file_get_contents("php://input") . "\n";
