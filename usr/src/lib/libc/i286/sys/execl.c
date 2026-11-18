/*
 * execl(name, arg0, arg1, ..., 0): the arguments already lie on the
 * stack as the list that execve wants.
 */
extern char **environ;

execl(name, arg0)
	char *name, *arg0;
{
	return (execve(name, &arg0, environ));
}
