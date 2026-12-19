void rtw_phydm_tele_init(struct rtw_phydm_tele *t)
{
	int i;

	seqcount_init(&t->env_seq);
	atomic64_set(&t->tick, 0);
	atomic64_set(&t->tick_ms, 0);
	atomic64_set(&t->fa_cck, 0);
	atomic64_set(&t->fa_ofdm, 0);
	atomic64_set(&t->cca_cck, 0);
	atomic64_set(&t->cca_ofdm, 0);
	atomic64_set(&t->crc_ok_cck, 0);
	atomic64_set(&t->crc_err_cck, 0);
	atomic64_set(&t->crc_ok_ofdm, 0);
	atomic64_set(&t->crc_err_ofdm, 0);
	atomic64_set(&t->crc_ok_ht, 0);
	atomic64_set(&t->crc_err_ht, 0);
	atomic64_set(&t->crc_ok_ht_agg, 0);
	atomic64_set(&t->crc_err_ht_agg, 0);
	atomic64_set(&t->crc_ok_vht, 0);
	atomic64_set(&t->crc_err_vht, 0);
	atomic64_set(&t->crc_ok_all, 0);
	atomic64_set(&t->crc_err_all, 0);
	atomic64_set(&t->edcca, 0);
	atomic64_set(&t->clm_ratio, 0);
	atomic64_set(&t->clm_result, 0);
	atomic64_set(&t->clm_period, 0);
	for (i = 0; i < RTW_TELE_CFO_PATHS; i++)
		atomic64_set(&t->cfo[i], 0);
	atomic64_set(&t->cfo_frames, 0);

	write_seqcount_begin(&t->env_seq);
	memset(t->nhm_bin, 0, sizeof(t->nhm_bin));
	memset(t->nhm_th, 0, sizeof(t->nhm_th));
	t->nhm_period = 0;
	t->nhm_igi = 0;
	t->nhm_ratio = 0;
	t->nhm_sum = 0;
	t->nhm_stamp = 0;
	t->clm_stamp = 0;
	t->nhm_incl_cca = 0;
	t->nhm_incl_txon = 0;
	t->nhm_divider = 0;
	write_seqcount_end(&t->env_seq);
}

void rtw_phydm_tele_fill(struct rtw_phydm_tele *t, struct dm_struct *phydm)
{
	struct phydm_fa_struct *f = &phydm->false_alm_cnt;
	struct phydm_cfo_track_struct *cfo = &phydm->dm_cfo_track;
	struct ccx_info *ccx = &phydm->dm_ccx_info;
	int i;

	BUILD_BUG_ON(RTW_TELE_NHM_BINS != NHM_RPT_NUM);
	BUILD_BUG_ON(RTW_TELE_NHM_THS != NHM_TH_NUM);
	BUILD_BUG_ON(RTW_TELE_CFO_PATHS != PHYDM_MAX_RF_PATH);

	atomic64_inc(&t->tick);
	atomic64_set(&t->tick_ms, (u64)jiffies_to_msecs(jiffies));

	atomic64_set(&t->fa_cck, f->cnt_cck_fail);
	atomic64_set(&t->fa_ofdm, f->cnt_ofdm_fail);
	atomic64_set(&t->cca_cck, f->cnt_cck_cca);
	atomic64_set(&t->cca_ofdm, f->cnt_ofdm_cca);
	atomic64_set(&t->crc_ok_cck, f->cnt_cck_crc32_ok);
	atomic64_set(&t->crc_err_cck, f->cnt_cck_crc32_error);
	atomic64_set(&t->crc_ok_ofdm, f->cnt_ofdm_crc32_ok);
	atomic64_set(&t->crc_err_ofdm, f->cnt_ofdm_crc32_error);
	atomic64_set(&t->crc_ok_ht, f->cnt_ht_crc32_ok);
	atomic64_set(&t->crc_err_ht, f->cnt_ht_crc32_error);
	atomic64_set(&t->crc_ok_ht_agg, f->cnt_ht_crc32_ok_agg);
	atomic64_set(&t->crc_err_ht_agg, f->cnt_ht_crc32_error_agg);
	atomic64_set(&t->crc_ok_vht, f->cnt_vht_crc32_ok);
	atomic64_set(&t->crc_err_vht, f->cnt_vht_crc32_error);
	atomic64_set(&t->crc_ok_all, f->cnt_crc32_ok_all);
	atomic64_set(&t->crc_err_all, f->cnt_crc32_error_all);
	atomic64_set(&t->edcca, f->edcca_flag);

#ifdef CLM_SUPPORT
	atomic64_set(&t->clm_ratio, ccx->clm_ratio);
	atomic64_set(&t->clm_result, ccx->clm_result);
	atomic64_set(&t->clm_period, ccx->clm_period);
#else
	atomic64_set(&t->clm_ratio, 0);
	atomic64_set(&t->clm_result, 0);
	atomic64_set(&t->clm_period, 0);
#endif

	for (i = 0; i < RTW_TELE_CFO_PATHS; i++)
		atomic64_set(&t->cfo[i], (u64)(s64)cfo->CFO_tail[i]);
	atomic64_set(&t->cfo_frames, cfo->packet_count);

	write_seqcount_begin(&t->env_seq);
#ifdef NHM_SUPPORT
	for (i = 0; i < RTW_TELE_NHM_BINS; i++)
		t->nhm_bin[i] = ccx->nhm_result[i];
	for (i = 0; i < RTW_TELE_NHM_THS; i++)
		t->nhm_th[i] = ccx->nhm_th[i];
	t->nhm_period = ccx->nhm_period;
	t->nhm_igi = ccx->nhm_igi;
	t->nhm_ratio = ccx->nhm_ratio;
	t->nhm_sum = ccx->nhm_rpt_sum;
	t->nhm_stamp = ccx->nhm_rpt_stamp;
	t->nhm_incl_cca = ccx->nhm_include_cca;
	t->nhm_incl_txon = ccx->nhm_include_txon;
	t->nhm_divider = ccx->nhm_divider_opt;
#else
	memset(t->nhm_bin, 0, sizeof(t->nhm_bin));
	memset(t->nhm_th, 0, sizeof(t->nhm_th));
	t->nhm_period = 0;
	t->nhm_igi = 0;
	t->nhm_ratio = 0;
	t->nhm_sum = 0;
	t->nhm_stamp = 0;
	t->nhm_incl_cca = 0;
	t->nhm_incl_txon = 0;
	t->nhm_divider = 0;
#endif
#ifdef CLM_SUPPORT
	t->clm_stamp = ccx->clm_rpt_stamp;
#else
	t->clm_stamp = 0;
#endif
	write_seqcount_end(&t->env_seq);
}

void rtw_phydm_tele_copy(const struct rtw_phydm_tele *t, struct rtw_phydm_tele_read *out)
{
	unsigned int seq;
	int i;

	out->tick = (u64)atomic64_read(&t->tick);
	out->tick_ms = (u64)atomic64_read(&t->tick_ms);
	out->fa_cck = (u32)atomic64_read(&t->fa_cck);
	out->fa_ofdm = (u32)atomic64_read(&t->fa_ofdm);
	out->cca_cck = (u32)atomic64_read(&t->cca_cck);
	out->cca_ofdm = (u32)atomic64_read(&t->cca_ofdm);
	out->crc_ok_cck = (u32)atomic64_read(&t->crc_ok_cck);
	out->crc_err_cck = (u32)atomic64_read(&t->crc_err_cck);
	out->crc_ok_ofdm = (u32)atomic64_read(&t->crc_ok_ofdm);
	out->crc_err_ofdm = (u32)atomic64_read(&t->crc_err_ofdm);
	out->crc_ok_ht = (u32)atomic64_read(&t->crc_ok_ht);
	out->crc_err_ht = (u32)atomic64_read(&t->crc_err_ht);
	out->crc_ok_ht_agg = (u32)atomic64_read(&t->crc_ok_ht_agg);
	out->crc_err_ht_agg = (u32)atomic64_read(&t->crc_err_ht_agg);
	out->crc_ok_vht = (u32)atomic64_read(&t->crc_ok_vht);
	out->crc_err_vht = (u32)atomic64_read(&t->crc_err_vht);
	out->crc_ok_all = (u32)atomic64_read(&t->crc_ok_all);
	out->crc_err_all = (u32)atomic64_read(&t->crc_err_all);
	out->edcca = (u8)atomic64_read(&t->edcca);
	out->clm_ratio = (u32)atomic64_read(&t->clm_ratio);
	out->clm_result = (u32)atomic64_read(&t->clm_result);
	out->clm_period = (u32)atomic64_read(&t->clm_period);
	for (i = 0; i < RTW_TELE_CFO_PATHS; i++)
		out->cfo[i] = (s32)(s64)atomic64_read(&t->cfo[i]);
	out->cfo_frames = (u32)atomic64_read(&t->cfo_frames);

	do {
		seq = read_seqcount_begin(&t->env_seq);
		for (i = 0; i < RTW_TELE_NHM_BINS; i++)
			out->nhm_bin[i] = t->nhm_bin[i];
		for (i = 0; i < RTW_TELE_NHM_THS; i++)
			out->nhm_th[i] = t->nhm_th[i];
		out->nhm_period = t->nhm_period;
		out->nhm_igi = t->nhm_igi;
		out->nhm_ratio = t->nhm_ratio;
		out->nhm_sum = t->nhm_sum;
		out->nhm_stamp = t->nhm_stamp;
		out->clm_stamp = t->clm_stamp;
		out->nhm_incl_cca = t->nhm_incl_cca;
		out->nhm_incl_txon = t->nhm_incl_txon;
		out->nhm_divider = t->nhm_divider;
	} while (read_seqcount_retry(&t->env_seq, seq));
}

