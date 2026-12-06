/* data/models.bin: the 6180-byte model block of villagers 210..465, see tools/gen_models.py */
	.section .rodata
	.balign 32
	.global ac_models_bin
ac_models_bin:
	.incbin "models.bin"
