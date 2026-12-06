/* The bundled villager data, zlib-compressed after a 4-byte big-endian raw size (see models.c):
 * data/models.bin.z: the 6180-byte model block of villagers 0..465 (tools/gen_models.py)
 * data/pack.bin.z: the game's Npc/Normal/Setup/pack.bin (tools/gen_pack.py)
 * data/designs.bin.z: the official designs' 0x880-byte pattern records (tools/gen_designs.py)
 * data/dlc_items.bin.z: the official DLC items' 0x2000-byte BITMs (tools/gen_dlc_items.py) */
	.section .rodata
	.balign 32
	.global ac_models_z, ac_models_z_end, ac_pack_z, ac_pack_z_end, ac_designs_z, ac_designs_z_end, ac_dlc_z, ac_dlc_z_end
ac_models_z:
	.incbin "models.bin.z"
ac_models_z_end:
	.balign 4
ac_pack_z:
	.incbin "pack.bin.z"
ac_pack_z_end:
	.balign 4
ac_designs_z:
	.incbin "designs.bin.z"
ac_designs_z_end:
	.balign 4
ac_dlc_z:
	.incbin "dlc_items.bin.z"
ac_dlc_z_end:
