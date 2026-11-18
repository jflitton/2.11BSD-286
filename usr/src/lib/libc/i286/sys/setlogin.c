/*
 * setlogin(name): getlogin() keeps the name after it first asks for it.
 * After setlogin it must ask again.
 */
extern int _logname_valid;

setlogin(name)
	char *name;
{
	_logname_valid = 0;
	return (_setlogin(name));
}
