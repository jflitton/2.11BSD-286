/*
 * execle(name, arg0, arg1, ..., 0, envp): the arguments already lie on
 * the stack as the list that execve wants.  The environment pointer
 * follows the list's null.
 */
execle(name, arg0)
	char *name, *arg0;
{
	register char **ap = &arg0;

	while (*ap++)
		;
	return (execve(name, &arg0, *(char ***)ap));
}
