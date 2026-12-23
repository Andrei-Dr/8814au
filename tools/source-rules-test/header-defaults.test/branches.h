/* the #else and #elif branches are conditions of their own: not set */
#ifndef __BRANCHES_H_
#define __BRANCHES_H_

#ifdef CONFIG_FX_A
int fx_a;
#else
#ifndef CONFIG_FX_IN_ELSE
#define CONFIG_FX_IN_ELSE 1
#endif
#endif

#if defined(CONFIG_FX_B)
int fx_b;
#elif defined(CONFIG_FX_C)
#ifndef CONFIG_FX_IN_ELIF
#define CONFIG_FX_IN_ELIF 1
#endif
#endif

#else /* __BRANCHES_H_ included before */
#ifndef CONFIG_FX_IN_GUARD_ELSE
#define CONFIG_FX_IN_GUARD_ELSE 1
#endif
#endif /* __BRANCHES_H_ */

/* a header without an include guard: its top level is set */
#ifndef CONFIG_FX_UNGUARDED
#define CONFIG_FX_UNGUARDED 2
#endif
