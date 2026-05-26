/**
  * Win32 UTF-8 wrapper
  *
  * ----
  *
  * Unicode conversion functions.
  */

size_t StringToUTF16(wchar_t *str_w, const char *str_mb, size_t str_len)
{
	if(!str_mb || !str_len) {
		return 0;
	}
	if(str_len == -1) {
		str_len = strlen(str_mb) + 1;
	}
	size_t str_len_w = str_w ? str_len : 0;
	return MultiByteToWideCharU(0, 0, str_mb, str_len, str_w, str_len_w);
}

wchar_t* StringToUTF16_VLA(wchar_t *str_w, const char *str_mb, size_t str_len)
{
	if(str_mb) {
		StringToUTF16(str_w, str_mb, str_len);
		return str_w;
	}
	return NULL;
}

size_t StringToUTF8(char *str_utf8, const wchar_t *str_w, size_t str_utf8_len)
{
	int ret = WideCharToMultiByte(
		CP_UTF8, 0, str_w, -1, str_utf8, str_utf8_len, NULL, NULL
	);
	return str_w ? ret - 1 : ret;
}

static int Utf8DecodeOne(const unsigned char *str, int len, DWORD *codepoint)
{
	unsigned char b0;
	unsigned char b1;
	unsigned char b2;
	unsigned char b3;

	if(len <= 0) {
		return 0;
	}

	b0 = str[0];
	if(b0 < 0x80) {
		*codepoint = b0;
		return 1;
	}

	if(b0 >= 0xC2 && b0 <= 0xDF && len >= 2) {
		b1 = str[1];
		if((b1 & 0xC0) == 0x80) {
			*codepoint = ((DWORD)(b0 & 0x1F) << 6) | (b1 & 0x3F);
			return 2;
		}
	}

	if(b0 >= 0xE0 && b0 <= 0xEF && len >= 3) {
		b1 = str[1];
		b2 = str[2];
		if((b2 & 0xC0) != 0x80) {
			return 0;
		}
		if(
			(b0 == 0xE0 && b1 >= 0xA0 && b1 <= 0xBF) ||
			(b0 >= 0xE1 && b0 <= 0xEC && (b1 & 0xC0) == 0x80) ||
			(b0 == 0xED && b1 >= 0x80 && b1 <= 0x9F) ||
			(b0 >= 0xEE && b0 <= 0xEF && (b1 & 0xC0) == 0x80)
		) {
			*codepoint =
				((DWORD)(b0 & 0x0F) << 12) |
				((DWORD)(b1 & 0x3F) << 6) |
				(b2 & 0x3F);
			return 3;
		}
	}

	if(b0 >= 0xF0 && b0 <= 0xF4 && len >= 4) {
		b1 = str[1];
		b2 = str[2];
		b3 = str[3];
		if((b2 & 0xC0) != 0x80 || (b3 & 0xC0) != 0x80) {
			return 0;
		}
		if(
			(b0 == 0xF0 && b1 >= 0x90 && b1 <= 0xBF) ||
			(b0 >= 0xF1 && b0 <= 0xF3 && (b1 & 0xC0) == 0x80) ||
			(b0 == 0xF4 && b1 >= 0x80 && b1 <= 0x8F)
		) {
			*codepoint =
				((DWORD)(b0 & 0x07) << 18) |
				((DWORD)(b1 & 0x3F) << 12) |
				((DWORD)(b2 & 0x3F) << 6) |
				(b3 & 0x3F);
			return 4;
		}
	}

	return 0;
}

static int Utf16AppendCodepoint(DWORD codepoint, wchar_t *dst, int dst_len, int *pos)
{
	if(codepoint <= 0xFFFF) {
		if(dst) {
			if(*pos >= dst_len) {
				SetLastError(ERROR_INSUFFICIENT_BUFFER);
				return 0;
			}
			dst[*pos] = (wchar_t)codepoint;
		}
		(*pos)++;
		return 1;
	}

	if(dst) {
		if(*pos + 1 >= dst_len) {
			SetLastError(ERROR_INSUFFICIENT_BUFFER);
			return 0;
		}
		dst[*pos] = (wchar_t)(0xD800 + ((codepoint - 0x10000) >> 10));
		dst[*pos + 1] = (wchar_t)(0xDC00 + ((codepoint - 0x10000) & 0x3FF));
	}
	*pos += 2;
	return 1;
}

static int FallbackCharLen(const unsigned char *str, int remaining)
{
	extern UINT fallback_codepage;

	if(remaining > 1 && IsDBCSLeadByteEx(fallback_codepage, str[0])) {
		return 2;
	}
	return 1;
}

static int Utf16AppendFallbackChar(const char *src, int src_len, wchar_t *dst, int dst_len, int *pos)
{
	extern UINT fallback_codepage;
	wchar_t tmp[2];
	int ret;
	int i;

	ret = MultiByteToWideChar(
		fallback_codepage, MB_PRECOMPOSED, src, src_len,
		dst ? tmp : NULL, dst ? elementsof(tmp) : 0
	);
	if(!ret && src_len > 1) {
		src_len = 1;
		ret = MultiByteToWideChar(
			fallback_codepage, MB_PRECOMPOSED, src, src_len,
			dst ? tmp : NULL, dst ? elementsof(tmp) : 0
		);
	}
	if(!ret) {
		return 0;
	}
	if(dst && *pos + ret > dst_len) {
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return 0;
	}
	for(i = 0; i < ret; i++) {
		if(dst) {
			dst[*pos + i] = tmp[i];
		}
	}
	*pos += ret;
	return src_len;
}

int MultiByteToWideCharMixedFallback(
	const char *str_mb,
	int str_mb_len,
	wchar_t *str_w,
	int str_w_len
)
{
	const unsigned char *src = (const unsigned char*)str_mb;
	int src_len = str_mb_len;
	int null_terminated = (str_mb_len == -1);
	int fallback_tail = 0;
	int pos = 0;
	int i = 0;

	if(!str_mb || (str_w && str_w_len <= 0)) {
		SetLastError(ERROR_INVALID_PARAMETER);
		return 0;
	}

	if(null_terminated) {
		src_len = (int)strlen(str_mb) + 1;
	}

	while(i < src_len) {
		DWORD codepoint = 0;
		int remaining = src_len - i;
		int utf8_len;

		if(src[i] == 0) {
			if(!Utf16AppendCodepoint(0, str_w, str_w_len, &pos)) {
				return 0;
			}
			i++;
			if(null_terminated) {
				break;
			}
			continue;
		}

		utf8_len = fallback_tail ? 0 : Utf8DecodeOne(src + i, remaining, &codepoint);
		if(utf8_len) {
			if(!Utf16AppendCodepoint(codepoint, str_w, str_w_len, &pos)) {
				return 0;
			}
			i += utf8_len;
		} else {
			int consumed;
			fallback_tail = 1;
			consumed = Utf16AppendFallbackChar(
				(const char*)src + i,
				FallbackCharLen(src + i, remaining),
				str_w,
				str_w_len,
				&pos
			);
			if(!consumed) {
				return 0;
			}
			i += consumed;
		}
	}

	return pos;
}

size_t StringToMBFixed(char *str_mb, const wchar_t *str_w, size_t str_mb_len, size_t str_w_len)
{
	BOOL invalid = FALSE;
	extern UINT fallback_codepage;
	int ret = WideCharToMultiByte(
		fallback_codepage, WC_NO_BEST_FIT_CHARS,
		str_w, str_w_len, str_mb, str_mb_len, NULL, &invalid
	);
	if(!ret || invalid) {
		ret = WideCharToMultiByte(
			CP_UTF8, 0, str_w, str_w_len, str_mb, str_mb_len, NULL, NULL
		);
	}
	return ret;
}

UINT CharToUTF16(UINT c_mb)
{
	// Following the scheme used in existing DBCS code and Wine, I *guess*
	// this is how you would be supposed to pass UTF-8 multibyte characters
	// to GetGlyphOutlineA? Not that there's any code out there that actually
	// *does* this (without being forcefully hacked into it, that is, and
	// we'd need some test cases for that).
	// Anyway, this feels cleaner than using IsDBCSLeadByteEx().
	char c_a[sizeof(UINT) + 1] = { 0 };
	wchar_t c_w[sizeof(c_a)];
	UINT codepoint = 0;

	char *p = c_a;
	size_t i;
	for (i = 0; i < sizeof(UINT); i++) {
		size_t shift = (sizeof(UINT) - 1 - i) * 8;
		char byte = (c_mb & (0xFF << shift)) >> shift;
		if (byte) {
			*p++ = byte;
		}
	}
	StringToUTF16(c_w, c_a, sizeof(c_a));

	/**
	* The nondescript "character" parameter of GetGlyphOutlineW() could
	* either be interpreted as an UTF-32 code point or as UTF-16,
	* using... well, *some* kind of byte order for surrogate pairs?
	* As of now, it doesn't actually matter – the function does not
	* support code points above U+FFFF, both interpretations are
	* identical for code points below that, and nobody on the Internet
	* seems to have any idea on how to use the W function for anything
	* outside the Basic Multilingual Plane.
	* Given the fact that this function has existed in this form (and
	* probably hasn't been significantly altered) since Windows 3.1,
	* where UINT was still a 16-bit type, this is hardly surprising.
	*
	* Nevertheless, I'd better do *something* here since the code would
	* otherwise be obviously wrong, and the code point interpretation
	* appears to be the more sensible one.
	* (Which, given Microsoft's track record with Unicode, means
	* that it's exactly the *wrong* thing to do...)
	*/
	if (c_w[0] < 0xD800 || c_w[0] >= 0xE000) {
		codepoint = c_w[0];
	}
	else {
		codepoint = ((c_w[0] - 0xD800) << 10) + (c_w[1] - 0xDC00) + 0x10000;
	}

	return codepoint;
}

char* EnsureUTF8(const char *str, size_t str_len)
{
	char *str_utf8 = NULL;
	if(str) {
		size_t str_w_len = str_len + 1;
		size_t str_utf8_len = str_w_len * UTF8_MUL;
		VLA(wchar_t, str_w, str_w_len);
		str_utf8 = (char*)malloc(str_utf8_len);
		ZeroMemory(str_w, str_w_len * sizeof(wchar_t));
		ZeroMemory(str_utf8, str_utf8_len * sizeof(char));
		WCHAR_T_CONV(str);
		StringToUTF8(str_utf8, str_w, str_utf8_len);
		VLA_FREE(str_w);
	}
	return str_utf8;
}
