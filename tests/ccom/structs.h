/*
 * The structures that t_struct.c and support.c pass to each other.
 * Structures of one or two words are returned in registers.  The larger
 * ones are not.
 */
struct s2 {
	int	a;
};
struct s4 {
	int	a, b;
};
struct s6 {
	int	a, b, c;
};
struct s10 {
	char	tag;
	long	l;
	int	v[2];
};
struct s24 {
	int	v[12];
};
