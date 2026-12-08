#ifndef IOSPATCH_H
#define IOSPATCH_H
#include <stdbool.h>
bool iospatch_ahbprot_off(void);   /* true when the loader gave the app full hardware access */
int iospatch_isfs(void);           /* patches the ISFS permission check: patches applied, or -1 without AHBPROT access */
#endif
