#include "endian_utils.h"

bool EndianUtils::IsBigEndian()
{
#if defined(BONES_ZIG_TOOLS)
	return bz_tools_is_big_endian();
#else
	union {
		uint32_t i;
		char c[4];
	} bint = { 0x01020304 };

	return bint.c[0] == 1;
#endif
}
