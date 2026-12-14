<?php
header("Content-Type: text/plain");
echo "hello from php cgi\n";
echo "REQUEST_METHOD=" . (isset($_SERVER["REQUEST_METHOD"]) ? $_SERVER["REQUEST_METHOD"] : "") . "\n";
