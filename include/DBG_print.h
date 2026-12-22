

#ifndef DBG_PRINT_INCLUDED_
#define DBG_PRINT_INCLUDED_

#include <stdio.h>	// sscanf, //#include <stdlib.h>

// Redirects printf() to the debug output / the host edit control when this
// header is included.  Variadic on purpose: printf("text") works as well.
#define printf(...) myDBG_print(__VA_ARGS__)

extern long long gl_llSize;
extern unsigned long long hDBG;

int __fastcall myDBG_print(const char* format, ...);

const wchar_t* __fastcall Char2WChar(const char* pStr, long long& llSize = gl_llSize);
const char* __fastcall WChar2Char(const wchar_t* pStrW, long long& llSize = gl_llSize);

	
#endif // !defined(DBG_PRINT_INCLUDED_)