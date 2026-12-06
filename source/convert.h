#ifndef CONVERT_H
#define CONVERT_H
#include "save.h"
/* e+ <-> Animal Crossing (GAFE) conversion: a port of eplus_converter.py. dst is a fresh GCI. */
bool ac_convert_eplus_to_gafe(const ac_save_t *src, ac_save_t *dst);
bool ac_convert_gafe_to_eplus(const ac_save_t *src, ac_save_t *dst);
#endif
