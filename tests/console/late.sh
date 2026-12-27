# Write a line to the console when the login that started this has ended.
# login: is on the terminal by then, so the line starts with a newline.
sleep 8
(echo; echo "== written after the login") > /dev/console
