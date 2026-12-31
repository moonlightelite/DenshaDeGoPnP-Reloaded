// weather_extra_words.h - the rain / fog state words of the stop-window / weather / fade census (local/research/stop_weather_fade_census_2026-11-12.md), appended to the nat word set by
// tools/lane/nat_deploy.sh when EXTRA_WORDS=tools/lane/weather_extra_words.h is given (own lane directory, e.g. `EXTRA_WORDS=tools/lane/weather_extra_words.h tools/lane/nat_deploy.sh nat_lane_swf`).
// Addresses: the 0x6d43xx block of src/render/weather.h (InitFallRain 0x1cb1c1 / DispFallRain 0x1cb395 globals, read from the decompile): rainfall lag vector 0x6d43d0 / d4 / d8, rainLive 0x6d43e0,
// fogLive 0x6d43e4, rainOn 0x6d43e8 (the tunnel-driven cab flag), zoneOn 0x6d43ec (the zone-walk flag of the outer views), lineState 0x6d43f0, streakAngle 0x6d4404 (float), intensity 0x6d4418,
// lastRunDist 0x6d441c (float), RainPdbctl 0x6d4420.
    {"w_rlive", 0x6d43e0, 'i'}, {"w_flive", 0x6d43e4, 'i'}, {"w_ron", 0x6d43e8, 'i'}, {"w_zon", 0x6d43ec, 'i'}, {"w_lst", 0x6d43f0, 'i'},
    {"w_streak", 0x6d4404, 'f'}, {"w_int", 0x6d4418, 'i'}, {"w_lrd", 0x6d441c, 'f'}, {"w_pdb", 0x6d4420, 'x'},
    {"w_lag0", 0x6d43d0, 'f'}, {"w_lag1", 0x6d43d4, 'f'}, {"w_lag2", 0x6d43d8, 'f'},
