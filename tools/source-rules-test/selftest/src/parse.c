/* The tool's own test (selftest.sh, selftest/parse.rules): the corners of the
 * parse, one function each. Not C that builds: text the rules read. */

void parse_quote(void)
{
	s = "a\"; b";
}

void parse_apos(void)
{
	c = '; w = 2;
}

void parse_compound(void)
{
	x = foo((struct s){
		.a = 1 });
}

void parse_stmt_expr(void)
{
	y = ({ int t = 1; t; });
}

void parse_label(void)
{
	stop();
stop:
	return;
}

void parse_kernel(void)
{
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 1, 0)
	since_61();
#endif
#if LINUX_VERSION_CODE < KERNEL_VERSION(6, 12, 1)
	before_6121();
#endif
#if LINUX_VERSION_CODE <= KERNEL_VERSION(6, 12, 0)
	upto_612();
#endif
#ifndef CONFIG_SELFTEST_K
	without_k();
#endif
}

void parse_cond(void)
{
#if defined(CONFIG_SELFTEST)
	lock_c();
#endif
#if defined(CONFIG_SELFTEST) && defined(CONFIG_SELFTEST2)
	unlock_c();
#endif
}
