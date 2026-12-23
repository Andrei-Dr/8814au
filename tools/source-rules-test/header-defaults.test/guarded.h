/* a default under the include guard alone: set */
#ifndef __GUARDED_H_
#define __GUARDED_H_

#ifndef CONFIG_FX_ON
#define CONFIG_FX_ON 1
#endif

/* a default of 0, with or without a comment: not set */
#ifndef CONFIG_FX_ZERO
#define CONFIG_FX_ZERO 0
#endif
#ifndef CONFIG_FX_ZERO_NOTE
#define CONFIG_FX_ZERO_NOTE 0 /* off */
#endif

/* a name defined with no value: not a default */
#ifndef CONFIG_FX_BARE
#define CONFIG_FX_BARE
#endif

/* under another condition: not set */
#ifdef CONFIG_FX_OTHER
#ifndef CONFIG_FX_NESTED
#define CONFIG_FX_NESTED 1
#endif
#endif

/* the #ifndef is not followed by its #define: not a default */
#ifndef CONFIG_FX_LATER
int fx_later;
#define CONFIG_FX_LATER 1
#endif

#endif /* __GUARDED_H_ */
