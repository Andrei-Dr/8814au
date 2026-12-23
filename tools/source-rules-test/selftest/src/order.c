// SPDX-License-Identifier: GPL-2.0
/* The source the tool's own tests read (selftest.sh); never built. */

#ifdef CONFIG_SELFTEST
void order_holds(void)
{
	first();
#if defined(CONFIG_SELFTEST)
	second();
#endif
	third();
}

void order_first_missing(void)
{
	second();
#if defined(CONFIG_SELFTEST)
	third();
	fourth();
#endif
}
#endif
