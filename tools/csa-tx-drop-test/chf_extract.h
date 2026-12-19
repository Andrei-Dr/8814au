enum {
	RTW_CHF_2G = BIT0,
	RTW_CHF_5G = BIT1,
	RTW_CHF_DFS = BIT2,
	RTW_CHF_LONG_CAC = BIT3,
	RTW_CHF_NON_DFS = BIT4,
	RTW_CHF_NON_LONG_CAC = BIT5,
	RTW_CHF_NON_OCP = BIT6,
	/* a channel we may not transmit on first: passive, or radar detection we do not do (rtw_rfctl_chset_can_beacon()) */
	RTW_CHF_NO_IR = BIT7,
};
